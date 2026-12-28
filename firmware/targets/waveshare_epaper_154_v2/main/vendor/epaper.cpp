#include "epaper.hpp"
#include "waveforms.hpp"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
namespace usage_panel::epaper154 {
namespace {
constexpr gpio_num_t kCs = GPIO_NUM_11, kDc = GPIO_NUM_10, kReset = GPIO_NUM_9, kBusy = GPIO_NUM_8;
constexpr int kBytes = 5000;
} // namespace
bool Epaper::begin() {
    gpio_config_t pins{};
    pins.mode = GPIO_MODE_OUTPUT;
    pins.pin_bit_mask = (1ULL << kCs) | (1ULL << kDc) | (1ULL << kReset);
    if (gpio_config(&pins) != ESP_OK)
        return false;
    gpio_set_level(kCs, 1);
    gpio_set_level(kReset, 1);
    pins.mode = GPIO_MODE_INPUT;
    pins.pin_bit_mask = 1ULL << kBusy;
    if (gpio_config(&pins) != ESP_OK)
        return false;
    spi_bus_config_t bus{};
    bus.mosi_io_num = GPIO_NUM_13;
    bus.miso_io_num = -1;
    bus.sclk_io_num = GPIO_NUM_12;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.max_transfer_sz = kBytes;
    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK)
        return false;
    spi_device_interface_config_t dev{};
    dev.clock_speed_hz = 4 * 1000 * 1000;
    dev.spics_io_num = -1;
    dev.queue_size = 1;
    if (spi_bus_add_device(SPI2_HOST, &dev, &spi_) != ESP_OK)
        return false;
    // Refresh BUSY waits allow CPU sleep; panel reset, bus and BUSY must keep their active configuration.
    const gpio_num_t retained_pins[] = {kCs, kDc, kReset, kBusy, GPIO_NUM_12, GPIO_NUM_13};
    for (const auto pin : retained_pins)
        if (gpio_sleep_sel_dis(pin) != ESP_OK) return false;
    return true;
}
bool Epaper::send(bool is_data, const uint8_t *bytes, size_t size) {
    gpio_set_level(kDc, is_data);
    gpio_set_level(kCs, 0);
    spi_transaction_t t{};
    t.length = size * 8;
    t.tx_buffer = bytes;
    const auto result = spi_device_polling_transmit(spi_, &t);
    gpio_set_level(kCs, 1);
    return result == ESP_OK;
}
bool Epaper::command(uint8_t reg) { return send(false, &reg, 1); }
bool Epaper::data(uint8_t value) { return send(true, &value, 1); }
bool Epaper::wait() {
    const int64_t deadline = esp_timer_get_time() + 15000000;
    while (gpio_get_level(kBusy)) {
        if (esp_timer_get_time() >= deadline) {
            ESP_LOGE("ws154v2", "Display BUSY timeout");
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return true;
}
bool Epaper::reset() {
    gpio_set_level(kReset, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_set_level(kReset, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(kReset, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
    return wait();
}
bool Epaper::lut(const uint8_t *w) {
    return command(0x32) && send(true, w, 153) && wait() &&
           command(0x3f) && data(w[153]) && command(0x03) && data(w[154]) &&
           command(0x04) && send(true, w + 155, 3) && command(0x2c) && data(w[158]);
}
bool Epaper::window(DirtyRegion region) {
    // X advances in bytes; controller Y descends while framebuffer rows advance.
    const uint16_t first_y = 199 - region.y0, last_y = 200 - region.y1;
    const uint8_t x[] = {uint8_t(region.x0 / 8), uint8_t(region.x1 / 8 - 1)};
    const uint8_t y[] = {uint8_t(first_y), uint8_t(first_y >> 8), uint8_t(last_y), uint8_t(last_y >> 8)};
    return command(0x44) && send(true, x, sizeof(x)) &&
           command(0x45) && send(true, y, sizeof(y));
}
bool Epaper::cursor(DirtyRegion region) {
    const uint16_t row = 199 - region.y0;
    const uint8_t y[] = {uint8_t(row), uint8_t(row >> 8)};
    return command(0x4e) && data(region.x0 / 8) && command(0x4f) && send(true, y, sizeof(y));
}
bool Epaper::plane(uint8_t reg, const uint8_t *bits, DirtyRegion region) {
    if (!(window(region) && cursor(region) && command(reg))) return false;
    const int width = (region.x1 - region.x0) / 8;
    if (width == 25) return send(true, bits + region.y0 * 25, width * (region.y1 - region.y0));
    for (int y = region.y0; y < region.y1; ++y)
        if (!send(true, bits + y * 25 + region.x0 / 8, width)) return false;
    return true;
}
bool Epaper::initialize(bool full) {
    constexpr DirtyRegion whole{0, 0, 200, 200};
    if (!reset())
        return false;
    if (full) {
        const uint8_t gates[] = {0xc7, 0x00, 0x01};
        if (!(command(0x12) && wait() && command(0x01) && send(true, gates, sizeof(gates)) &&
              command(0x11) && data(0x01) && window(whole) && command(0x3c) && data(0x01) &&
              command(0x18) && data(0x80) && command(0x22) && data(0xb1) && command(0x20)))
            return false;
        vTaskDelay(pdMS_TO_TICKS(10));
        return wait() && cursor(whole) && lut(WF_Full_1IN54);
    }
    const uint8_t settings[] = {0, 0, 0, 0, 0, 0x40, 0, 0, 0, 0};
    if (!(lut(WF_PARTIAL_1IN54_0) && command(0x37) && send(true, settings, sizeof(settings)) &&
          command(0x3c) && data(0x80) && command(0x22) && data(0xc0) && command(0x20)))
        return false;
    vTaskDelay(pdMS_TO_TICKS(10));
    return wait() && command(0x11) && data(0x01) && window(whole) && cursor(whole);
}
bool Epaper::refresh(const uint8_t *bits, bool full, DirtyRegion region) {
    if (!bits || !region.valid()) return false;
    full = full || !baseline_valid_;
    if (full) { partial_ready_ = false; region = {0, 0, 200, 200}; }
    bool ok = full ? initialize(true) : partial_ready_ || initialize(false);
    ok = ok && plane(0x24, bits, region);
    if (full) ok = ok && plane(0x26, bits, region);
    ok = ok && command(0x22) && data(full ? 0xc7 : 0xcf) && command(0x20);
    if (ok) {
        vTaskDelay(pdMS_TO_TICKS(10));
        // Both differential RAM planes must match the displayed image before the next update.
        ok = wait() && plane(0x26, bits, region) && plane(0x24, bits, region);
    }
    partial_ready_ = ok && !full;
    baseline_valid_ = ok;
    return ok;
}
bool Epaper::sleep() {
    partial_ready_ = false;
    baseline_valid_ = false;
    const bool ok = wait() && command(0x10) && data(0x01);
    vTaskDelay(pdMS_TO_TICKS(100));
    return ok;
}
} // namespace usage_panel::epaper154

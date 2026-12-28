#include "vendor/epaper.hpp"
#include "driver/gpio.h"
#include "unity.h"
#include <array>
#include <vector>
using namespace usage_panel::epaper154;
namespace {
struct Transfer { int command; std::vector<uint8_t> bytes; };
std::vector<Transfer> transfers;
int64_t now_us = 0, busy_until = 0;
int dc = 0, resets = 0, reg = 0;
uint64_t retained_pins = 0;
int retention_failure_pin = -1;
bool fail_next = false, stuck_busy = false, previous_written_while_busy = false;
std::array<uint8_t, 5000> image{};
void reset_simulation() {
    transfers.clear(); now_us = busy_until = 0; dc = resets = reg = 0;
    fail_next = stuck_busy = previous_written_while_busy = false;
    retained_pins = 0;
    retention_failure_pin = -1;
}
std::vector<uint8_t> payload(int command) {
    std::vector<uint8_t> result;
    for (const auto &t : transfers)
        if (t.command == command) result.insert(result.end(), t.bytes.begin(), t.bytes.end());
    return result;
}
} // namespace
esp_err_t gpio_config(const gpio_config_t *) { return ESP_OK; }
esp_err_t gpio_sleep_sel_dis(gpio_num_t pin) {
    if (pin == retention_failure_pin) return ESP_FAIL;
    retained_pins |= 1ULL << pin;
    return ESP_OK;
}
int gpio_set_level(gpio_num_t pin, int value) {
    if (pin == 10) dc = value;
    if (pin == 9 && !value) ++resets;
    return ESP_OK;
}
int gpio_get_level(gpio_num_t) { return stuck_busy || now_us < busy_until; }
int64_t esp_timer_get_time() { return now_us; }
void vTaskDelay(unsigned ms) { now_us += ms * 1000; }
esp_err_t spi_bus_initialize(int, const spi_bus_config_t *, int) { return ESP_OK; }
esp_err_t spi_bus_add_device(int, const spi_device_interface_config_t *, spi_device_handle_t *out) {
    *out = reinterpret_cast<void *>(1); return ESP_OK;
}
esp_err_t spi_device_polling_transmit(spi_device_handle_t, spi_transaction_t *t) {
    if (fail_next) { fail_next = false; return ESP_FAIL; }
    const auto *bytes = static_cast<const uint8_t *>(t->tx_buffer);
    if (!dc) {
        reg = bytes[0];
        if (reg == 0x20) busy_until = now_us + 20000;
    } else {
        if (reg == 0x26 && now_us < busy_until) previous_written_while_busy = true;
        transfers.push_back({reg, {bytes, bytes + t->length / 8}});
    }
    return ESP_OK;
}
TEST_CASE("display initialization preserves pins during CPU sleep and rejects retention failures", "[driver]") {
    reset_simulation();
    Epaper panel;
    TEST_ASSERT_TRUE(panel.begin());
    for (int pin = 8; pin <= 13; ++pin)
        TEST_ASSERT_TRUE(retained_pins & (1ULL << pin));
    reset_simulation();
    retention_failure_pin = 9;
    Epaper unsafe_panel;
    TEST_ASSERT_FALSE(unsafe_panel.begin());
    TEST_ASSERT_TRUE(transfers.empty());
}
TEST_CASE("consecutive partial windows reuse initialization and previous RAM follows BUSY", "[driver]") {
    reset_simulation();
    Epaper panel;
    TEST_ASSERT_TRUE(panel.begin());
    TEST_ASSERT_TRUE(panel.refresh(image.data(), true));
    TEST_ASSERT_EQUAL(1, resets);
    TEST_ASSERT_TRUE(panel.refresh(image.data(), false, {24, 12, 40, 14}));
    TEST_ASSERT_EQUAL(2, resets);
    transfers.clear();
    TEST_ASSERT_TRUE(panel.refresh(image.data(), false, {24, 12, 40, 14}));
    TEST_ASSERT_EQUAL(2, resets);
    TEST_ASSERT_TRUE(payload(0x32).empty());
    const auto x = payload(0x44), y = payload(0x45), current = payload(0x24), previous = payload(0x26);
    TEST_ASSERT_EQUAL(3, x[0]); TEST_ASSERT_EQUAL(4, x[1]);
    TEST_ASSERT_EQUAL(187, y[0]); TEST_ASSERT_EQUAL(186, y[2]);
    TEST_ASSERT_EQUAL(8, current.size()); TEST_ASSERT_EQUAL(4, previous.size());
    TEST_ASSERT_EQUAL(0x24, transfers.back().command);
    TEST_ASSERT_FALSE(previous_written_while_busy);
}
TEST_CASE("failed transfers and controller sleep require a fresh full baseline", "[driver]") {
    reset_simulation();
    Epaper panel;
    TEST_ASSERT_TRUE(panel.begin());
    TEST_ASSERT_TRUE(panel.refresh(image.data(), true));
    fail_next = true;
    TEST_ASSERT_FALSE(panel.refresh(image.data(), false));
    transfers.clear();
    TEST_ASSERT_TRUE(panel.refresh(image.data(), false, {0, 0, 8, 1}));
    TEST_ASSERT_EQUAL(10000, payload(0x24).size());
    TEST_ASSERT_EQUAL(0xc7, payload(0x22).back());
    TEST_ASSERT_TRUE(panel.sleep());
    transfers.clear();
    TEST_ASSERT_TRUE(panel.refresh(image.data(), false, {0, 0, 8, 1}));
    TEST_ASSERT_EQUAL(10000, payload(0x24).size());
}
TEST_CASE("invalid windows are rejected before SPI and BUSY waits have a deadline", "[driver]") {
    reset_simulation();
    Epaper panel;
    TEST_ASSERT_TRUE(panel.begin());
    TEST_ASSERT_FALSE(panel.refresh(image.data(), false, {1, 0, 8, 1}));
    TEST_ASSERT_TRUE(transfers.empty());
    stuck_busy = true;
    TEST_ASSERT_FALSE(panel.refresh(image.data(), true));
    TEST_ASSERT_TRUE(now_us >= 15000000 && now_us <= 15200000);
}

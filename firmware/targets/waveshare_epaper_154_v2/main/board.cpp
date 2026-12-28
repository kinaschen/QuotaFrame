#include "board.hpp"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include <algorithm>
namespace usage_panel::epaper154 {
namespace {
constexpr gpio_num_t kLatch = GPIO_NUM_17, kDisplayPower = GPIO_NUM_6, kAudioPower = GPIO_NUM_42;
constexpr gpio_num_t kAmplifier = GPIO_NUM_46;
constexpr gpio_num_t kBoot = GPIO_NUM_0, kPower = GPIO_NUM_18;
constexpr char kNvs[] = "ws154v2";
uint8_t crc8(const uint8_t *p) {
    uint8_t c = 0xff;
    for (int i = 0; i < 2; ++i) {
        c ^= p[i];
        for (int bit = 0; bit < 8; ++bit)
            c = (c & 0x80) ? (c << 1) ^ 0x31 : c << 1;
    }
    return c;
}
} // namespace
bool Board::begin(uint64_t now) {
    // The battery latch is active high; display/audio rail switches are active low.
    gpio_config_t outputs{};
    outputs.mode = GPIO_MODE_OUTPUT;
    outputs.pin_bit_mask = (1ULL << kLatch) | (1ULL << kDisplayPower) |
                          (1ULL << kAudioPower) | (1ULL << kAmplifier);
    gpio_set_level(kLatch, 1);
    // The unpowered codec clamps SDA; keep its rail on and mute the amplifier through PA_CTRL.
    gpio_set_level(kAudioPower, 0);
    gpio_set_level(kAmplifier, 0);
    gpio_set_level(kDisplayPower, 1);
    if (gpio_config(&outputs) != ESP_OK)
        return false;
    // Sleep-time GPIO isolation would release the battery latch and switch off peripheral supplies.
    const gpio_num_t power_pins[] = {kLatch, kDisplayPower, kAudioPower, kAmplifier};
    for (const auto pin : power_pins)
        if (gpio_sleep_sel_dis(pin) != ESP_OK) return false;
    gpio_set_level(kDisplayPower, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_config_t keys{};
    keys.mode = GPIO_MODE_INPUT;
    keys.pull_up_en = GPIO_PULLUP_ENABLE;
    keys.pin_bit_mask = (1ULL << kBoot) | (1ULL << kPower);
    if (gpio_config(&keys) != ESP_OK)
        return false;
    inputs_[0].high = gpio_get_level(kBoot);
    inputs_[1].high = gpio_get_level(kPower);
    boot_.begin(!inputs_[0].high, now);
    power_.begin(!inputs_[1].high, now);

    i2c_master_bus_config_t bus{};
    bus.i2c_port = I2C_NUM_0;
    bus.sda_io_num = GPIO_NUM_47;
    bus.scl_io_num = GPIO_NUM_48;
    bus.clk_source = I2C_CLK_SRC_DEFAULT;
    bus.glitch_ignore_cnt = 7;
    bus.flags.enable_internal_pullup = true;
    if (i2c_new_master_bus(&bus, &bus_) != ESP_OK)
        return false;
    rtc_ready_ = rtc_.begin(bus_);
    i2c_device_config_t dev{};
    dev.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev.device_address = 0x70;
    dev.scl_speed_hz = 100000;
    if (i2c_master_bus_add_device(bus_, &dev, &sht_) != ESP_OK)
        sht_ = nullptr;

    gpio_config_t tp{};
    tp.mode = GPIO_MODE_OUTPUT;
    tp.pin_bit_mask = 1ULL << GPIO_NUM_7;
    ESP_ERROR_CHECK(gpio_config(&tp));
    gpio_set_level(GPIO_NUM_7, 1);
    vTaskDelay(pdMS_TO_TICKS(100));
    gpio_set_level(GPIO_NUM_7, 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    gpio_set_level(GPIO_NUM_7, 1);
    // FT6336G requires 300 ms after reset before reporting touch points.
    vTaskDelay(pdMS_TO_TICKS(300));
    tp.mode = GPIO_MODE_INPUT;
    tp.pin_bit_mask = 1ULL << GPIO_NUM_21;
    tp.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&tp));
    dev.device_address = 0x38;
    dev.scl_speed_hz = 100000;
    if (i2c_master_bus_add_device(bus_, &dev, &touch_) == ESP_OK) {
        const uint8_t reg = 0x02;
        uint8_t report[5]{};
        esp_err_t result = ESP_FAIL;
        // Input-mode selection waits for a readable report after the controller's reset.
        for (int attempt = 0; attempt < 5; ++attempt) {
            result = i2c_master_transmit_receive(touch_, &reg, 1, report, sizeof(report), 200);
            if (result == ESP_OK) break;
            if (result == ESP_ERR_TIMEOUT) i2c_master_bus_reset(bus_);
            vTaskDelay(pdMS_TO_TICKS(200));
        }
        if (result != ESP_OK) {
            ESP_LOGW("ws154v2", "FT6336 report unavailable: %s; SDA=%d SCL=%d",
                     esp_err_to_name(result), gpio_get_level(GPIO_NUM_47), gpio_get_level(GPIO_NUM_48));
            i2c_master_bus_rm_device(touch_);
            touch_ = nullptr;
        }
    } else {
        touch_ = nullptr;
    }
    if (touch_) {
        // FT6336 G_MODE=1 enables trigger reporting; keep fast polling if it cannot be verified.
        const uint8_t mode[] = {0xa4, 0x01}, reg = mode[0];
        uint8_t value = 0;
        const auto write_result = i2c_master_transmit(touch_, mode, sizeof(mode), 20);
        const auto read_result = i2c_master_transmit_receive(touch_, &reg, 1, &value, 1, 20);
        touch_interrupt_ = write_result == ESP_OK && read_result == ESP_OK && value == mode[1];
        if (!touch_interrupt_)
            ESP_LOGW("ws154v2", "FT6336 interrupt mode unavailable (write=%s read=%s mode=0x%02x); using polling",
                     esp_err_to_name(write_result), esp_err_to_name(read_result), unsigned(value));
    }
    ESP_LOGI("ws154v2", "I2C peripherals: RTC=%d FT6336=%d IRQ=%d; buttons enabled",
             rtc_ready_, touch_ != nullptr, touch_interrupt_);

    // Keep touch out of reset and retain the shared bus pull-ups while the CPU sleeps.
    const gpio_num_t peripheral_pins[] = {GPIO_NUM_7, GPIO_NUM_47, GPIO_NUM_48};
    for (const auto pin : peripheral_pins)
        if (gpio_sleep_sel_dis(pin) != ESP_OK) return false;

    adc_oneshot_unit_init_cfg_t unit{};
    unit.unit_id = ADC_UNIT_1;
    if (adc_oneshot_new_unit(&unit, &adc_) == ESP_OK) {
        adc_oneshot_chan_cfg_t channel{};
        channel.atten = ADC_ATTEN_DB_12;
        channel.bitwidth = ADC_BITWIDTH_12;
        if (adc_oneshot_config_channel(adc_, ADC_CHANNEL_3, &channel) == ESP_OK) {
            adc_cali_curve_fitting_config_t cal{};
            cal.unit_id = ADC_UNIT_1;
            cal.chan = ADC_CHANNEL_3;
            cal.atten = ADC_ATTEN_DB_12;
            cal.bitwidth = ADC_BITWIDTH_12;
            if (adc_cali_create_scheme_curve_fitting(&cal, &cali_) != ESP_OK)
                cali_ = nullptr;
        }
    }
    const auto isr_result = gpio_install_isr_service(0);
    if (isr_result != ESP_OK && isr_result != ESP_ERR_INVALID_STATE)
        return false;
    for (unsigned i = 0; i < (has_touch_interrupt() ? 3U : 2U); ++i) {
        inputs_[i].task = xTaskGetCurrentTaskHandle();
        if (gpio_isr_handler_add(inputs_[i].pin, input_isr, &inputs_[i]) != ESP_OK)
            return false;
    }
    return esp_sleep_enable_gpio_wakeup() == ESP_OK;
}
KeyAction Board::boot(uint64_t now) {
    inputs_[0].high = gpio_get_level(kBoot);
    return boot_.update(!inputs_[0].high, now);
}
KeyAction Board::power(uint64_t now) {
    inputs_[1].high = gpio_get_level(kPower);
    return power_.update(!inputs_[1].high, now);
}
void Board::input_isr(void *context) {
    auto &input = *static_cast<InputWake *>(context);
    // Level interrupts must be masked until the task arms the opposite level.
    gpio_intr_disable(input.pin);
    BaseType_t woken = pdFALSE;
    xTaskNotifyFromISR(input.task, 1U << input.pin, eSetBits, &woken);
    if (woken) portYIELD_FROM_ISR();
}
bool Board::wait_inputs(uint32_t wait_ms) {
    for (unsigned i = 0; i < (has_touch_interrupt() ? 3U : 2U); ++i) {
        auto &input = inputs_[i];
        if (i == 2) input.high = gpio_get_level(input.pin);
        // Wake on either transition, including release, without a held input preventing sleep.
        ESP_ERROR_CHECK(gpio_wakeup_enable(input.pin,
                            input.high ? GPIO_INTR_LOW_LEVEL : GPIO_INTR_HIGH_LEVEL));
        ESP_ERROR_CHECK(gpio_intr_enable(input.pin));
    }
    uint32_t signals = 0;
    xTaskNotifyWait(0, UINT32_MAX, &signals, pdMS_TO_TICKS(wait_ms));
    return (signals & (1U << GPIO_NUM_21)) != 0;
}
TouchPoint Board::touch() {
    const uint8_t reg = 0x02;
    uint8_t data[5]{};
    if (!touch_ || i2c_master_transmit_receive(touch_, &reg, 1, data, sizeof(data), 20) != ESP_OK)
        return {};
    return decode_touch(data);
}
bool Board::environment(View &v) {
    if (!sht_)
        return false;
    const uint8_t wake[] = {0x35, 0x17}, measure[] = {0x78, 0x66}, sleep[] = {0xb0, 0x98};
    uint8_t data[6]{};
    bool ok = i2c_master_transmit(sht_, wake, 2, 20) == ESP_OK;
    // SHTC3 wake-up takes up to 240 us; an RTOS tick alone has no minimum duration.
    esp_rom_delay_us(300);
    ok = ok && i2c_master_transmit(sht_, measure, 2, 20) == ESP_OK;
    vTaskDelay(pdMS_TO_TICKS(15));
    ok = ok && i2c_master_receive(sht_, data, 6, 20) == ESP_OK;
    i2c_master_transmit(sht_, sleep, 2, 20);
    ok = ok && crc8(data) == data[2] && crc8(data + 3) == data[5];
    if (ok) {
        v.environment_valid = true;
        v.temperature = -45.f + 175.f * ((data[0] << 8) | data[1]) / 65536.f;
        v.humidity = 100.f * ((data[3] << 8) | data[4]) / 65536.f;
    }
    return ok;
}
bool Board::battery(View &v) {
    int raw = 0, mv = 0;
    if (!cali_ || adc_oneshot_read(adc_, ADC_CHANNEL_3, &raw) != ESP_OK ||
        adc_cali_raw_to_voltage(cali_, raw, &mv) != ESP_OK)
        return false;
    // GPIO4 senses VBAT through a 1:2 divider. This is a voltage proxy, not a fuel gauge.
    const float volts = mv * 0.002f;
    if (volts >= 2.5f)
        v.battery = static_cast<int>(std::clamp((volts - 3.0f) / 1.2f * 100.f, 0.f, 100.f));
    else v.battery = -1;
    return true;
}
void Board::poll(View &v) {
    if (clock_poll_.due(v.now_ms)) {
        if (!rtc_ready_) rtc_ready_ = rtc_.begin(bus_);
        LocalCalendarTime time{};
        const bool ok = rtc_ready_ && rtc_.read(time);
        if (ok) {
            v.clock_valid = true;
            v.year = time.year;
            v.month = time.month;
            v.day = time.day;
            v.hour = time.hour;
            v.minute = time.minute;
        }
        clock_poll_.completed(v.now_ms, ok);
    }
    if (environment_poll_.due(v.now_ms)) environment_poll_.completed(v.now_ms, environment(v));
    if (battery_poll_.due(v.now_ms)) battery_poll_.completed(v.now_ms, battery(v));
}
bool Board::sync(const LocalCalendarTime &time) {
    if (!rtc_ready_) rtc_ready_ = rtc_.begin(bus_);
    const bool ok = rtc_ready_ && rtc_.write(time);
    if (ok) clock_poll_.request();
    return ok;
}
Settings Board::load() {
    Settings s;
    nvs_handle_t n;
    if (nvs_open(kNvs, NVS_READONLY, &n) == ESP_OK) {
        nvs_get_u8(n, "refresh", &s.refresh);
        nvs_get_u8(n, "rotation", &s.rotation);
        nvs_close(n);
    }
    if (s.refresh > 3) s.refresh = 1;
    if (s.rotation > 3) s.rotation = 0;
    return s;
}
bool Board::save(const Settings &s) {
    nvs_handle_t n;
    if (nvs_open(kNvs, NVS_READWRITE, &n) != ESP_OK)
        return false;
    const bool ok = nvs_set_u8(n, "refresh", s.refresh) == ESP_OK &&
                    nvs_set_u8(n, "rotation", s.rotation) == ESP_OK && nvs_commit(n) == ESP_OK;
    nvs_close(n);
    return ok;
}
void Board::power_off() {
    gpio_set_level(kDisplayPower, 1);
    gpio_set_level(kAudioPower, 1);
    gpio_set_level(kLatch, 0);
}
} // namespace usage_panel::epaper154

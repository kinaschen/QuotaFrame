#pragma once
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_oneshot.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "panel_logic.hpp"
#include "touch_logic.hpp"
#include "usage_rtc/rtc_clock.hpp"
namespace usage_panel::epaper154 {
class Board {
  public:
    /** Enables battery/display/codec supplies; the audio amplifier remains muted. */
    bool begin(uint64_t now_ms);
    void poll(View &view);
    bool sync(const LocalCalendarTime &time);
    KeyAction boot(uint64_t now_ms);
    KeyAction power(uint64_t now_ms);
    bool keys_need_polling() const { return boot_.needs_polling() || power_.needs_polling(); }
    /** Waits on GPIO task notifications for at most wait_ms; true means FT6336 INT changed.
     * Call on the task that called begin(), after sampling both keys.
     */
    bool wait_inputs(uint32_t wait_ms);
    bool has_touch() const { return touch_ != nullptr; }
    bool has_touch_interrupt() const { return touch_interrupt_; }
    /** Polls FT6336 on the application task; bus errors return Invalid rather than release. */
    TouchPoint touch();
    Settings load();
    bool save(const Settings &settings);
    /** Call only after the display worker is idle and the controller is asleep. */
    void power_off();
  private:
    struct InputWake {
        gpio_num_t pin;
        bool high = true;
        TaskHandle_t task = nullptr;
    };
    InputWake inputs_[3]{{GPIO_NUM_0}, {GPIO_NUM_18}, {GPIO_NUM_21}};
    static void input_isr(void *context);
    i2c_master_bus_handle_t bus_ = nullptr;
    i2c_master_dev_handle_t sht_ = nullptr;
    i2c_master_dev_handle_t touch_ = nullptr;
    RtcClock rtc_;
    bool rtc_ready_ = false, touch_interrupt_ = false;
    adc_oneshot_unit_handle_t adc_ = nullptr;
    adc_cali_handle_t cali_ = nullptr;
    Button boot_, power_{2500};
    PollSchedule clock_poll_{1000}, environment_poll_{60000}, battery_poll_{10000};
    bool environment(View &view);
    bool battery(View &view);
};
} // namespace usage_panel::epaper154

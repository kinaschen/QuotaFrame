#include "board.hpp"
#include "display.hpp"
#include "screens.hpp"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "usage_ble/ble_service.hpp"
#include "usage_ota/presentation.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
using namespace usage_panel;
using namespace usage_panel::epaper154;
namespace {
constexpr char kPrefix[] = "QF-WS-E154V2-";
AppEventQueue events;
BleService ble;
EspOtaBackend backend("ws_epaper_154_v2");
OtaSession ota(backend);
Board board;
Display display;
Canvas canvas;
Screens screens(canvas);
View view;
std::atomic<Page> location{Page::Home};
std::atomic<DisplayPair> pair{DisplayPair::CodexClaude};
const char *page_name(void *) {
    switch (location.load()) {
    case Page::First: return provider_name(display_provider(pair.load(), 0));
    case Page::Second: return provider_name(display_provider(pair.load(), 1));
    case Page::Clock: return "clock";
    case Page::Settings: return "settings";
    default: return "overview";
    }
}
unsigned scene() {
    return view.ota != OtaStage::Idle ? 10 + static_cast<unsigned>(view.ota) :
           view.has_passkey ? 20 : static_cast<unsigned>(view.page);
}
} // namespace
extern "C" void app_main() {
    static_assert(static_cast<int>(OtaPhase::Rebooting) == static_cast<int>(OtaStage::Rebooting));
    // NVS contains bonds and settings; initialization failures must not silently erase it.
    ESP_ERROR_CHECK(nvs_flash_init());
    view.now_ms = esp_timer_get_time() / 1000;
    ESP_ERROR_CHECK(board.begin(view.now_ms) ? ESP_OK : ESP_FAIL);
    view.settings = board.load();
    view.touch_available = board.has_touch();
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_BT));
    snprintf(view.device_name, sizeof(view.device_name), "%s%02X%02X", kPrefix, mac[4], mac[5]);
    board.poll(view);
    ESP_ERROR_CHECK(display.begin() ? ESP_OK : ESP_FAIL);
    screens.render(view);
    display.submit(canvas, true);
    ESP_ERROR_CHECK(events.begin(32) ? ESP_OK : ESP_ERR_NO_MEM);
    // The ADC cannot distinguish USB power from battery power, so no OTA power gate is applied.
    BleServiceConfig config{kPrefix, "Waveshare ePaper 1.54 V2", "waveshare_epaper_154_v2", true,
                            &ota, page_name, nullptr, true, true, true};
    ESP_ERROR_CHECK(ble.start(events, config));
    esp_pm_config_t power_management{};
    power_management.max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    power_management.min_freq_mhz = 40;
    power_management.light_sleep_enable = true;
    ESP_ERROR_CHECK(esp_pm_configure(&power_management));
    uint64_t next_poll = 0, reboot_deadline = 0, next_touch = 0;
    TouchTracker touch;
    BootGuard boot_guard(esp_timer_get_time() / 1000);
    FrameSchedule frames;
    unsigned last_scene = scene();
    uint8_t last_rotation = view.settings.rotation;
    bool urgent = false, immediate = false, full = false, shutting_down = false;
    bool touch_interrupt = false;
    RetainedOtaFailure failure;
    for (;;) {
        view.now_ms = esp_timer_get_time() / 1000;
        ota.tick(view.now_ms);
        const auto live = ota.snapshot();
        if (retain_ota_failure(live, failure, view.now_ms)) urgent = true;
        const char *error = ota_failure_visible(failure.error, failure.started_ms, view.now_ms)
                                ? ota_error_presentation(failure.error).title : nullptr;
        if (error != view.ota_error) urgent = true;
        view.ota_error = error;
        view.ota = static_cast<OtaStage>(live.phase);
        const uint8_t progress = ota_progress_percent(live.offset, live.size) / 5 * 5;
        if (progress != view.ota_percent) urgent = true;
        view.ota_percent = progress;
        snprintf(view.version, sizeof(view.version), "%s", live.version.c_str());
        AppEvent event{};
        while (events.receive(event)) {
            switch (event.type) {
            case AppEventType::Usage:
                view.model.apply(event.usage, view.now_ms);
                break;
            case AppEventType::Link:
                urgent = true;
                immediate = immediate || event.link.has_passkey != view.has_passkey ||
                       (event.link.has_passkey && event.link.passkey != view.passkey);
                view.connected = event.link.connected;
                view.encrypted = event.link.encrypted;
                view.has_passkey = event.link.has_passkey;
                view.passkey = event.link.passkey;
                break;
            case AppEventType::DisplayPair:
                view.model.set_display_pair(event.display_pair);
                pair.store(event.display_pair);
                urgent = immediate = true;
                break;
            case AppEventType::TimeSync:
                if (!board.sync(event.time_sync.calendar))
                    ESP_LOGW("ws154v2", "RTC sync unavailable");
                next_poll = 0;
                urgent = true;
                break;
            case AppEventType::ScreenToggle:
                if (!ota.busy() && !view.has_passkey) {
                    toggle_clock(view);
                    urgent = true;
                }
                break;
            case AppEventType::ScreenPage:
                if (!ota.busy() && !view.has_passkey && view.page != Page::Settings) {
                    if (view.page == Page::Clock) view.page = view.clock_return;
                    view.page = adjacent_page(view.page, event.previous_page);
                    urgent = true;
                }
                break;
            }
        }
        const KeyAction boot = board.boot(view.now_ms), power = board.power(view.now_ms);
        if (boot != KeyAction::None || power != KeyAction::None) {
            urgent = true;
            if (ota.snapshot().phase == OtaPhase::Confirming) {
                // The slow panel must finish the confirmation frame before accepting a key.
                if (view.ota == OtaStage::Confirming && display.ready() && display.idle() &&
                    last_scene == scene()) {
                    if (boot == KeyAction::Click) ota.confirm(view.now_ms);
                    if (boot == KeyAction::Hold) ota.deny();
                }
            } else if (!ota.busy()) {
                if (view.has_passkey) {
                    if (boot == KeyAction::Click) ble.reset_pairing();
                } else if (power == KeyAction::Hold) {
                    shutting_down = true;
                } else if (navigate(view, boot, power)) {
                    view.save_error = !board.save(view.settings);
                }
            }
        }
        const bool touch_enabled = display.ready() && display.idle() && !immediate &&
                                   last_scene == scene() && last_rotation == view.settings.rotation;
        if (!touch_enabled) {
            touch.cancel();
            next_touch = 0;
        }
        if (view.touch_available && (view.now_ms >= next_touch ||
                                    (touch_interrupt && !touch.needs_polling()))) {
            if (touch_enabled) {
                const auto input = touch.update(board.touch(), view.settings.rotation, view.now_ms);
                // Idle reports are a fallback for missed INT pulses; gestures retain 20 ms sampling.
                next_touch = view.now_ms + (touch.needs_polling() || !board.has_touch_interrupt() ? 20 : 1000);
                if (input.action != TouchAction::None) {
                    urgent = true;
                    // Recheck the live phase so a newly arrived manifest cannot route as navigation.
                    if (ota.snapshot().phase == static_cast<OtaPhase>(view.ota)) {
                        switch (route_touch(view, input)) {
                        case TouchEffect::Save: view.save_error = !board.save(view.settings); break;
                        case TouchEffect::Confirm: ota.confirm(view.now_ms); break;
                        case TouchEffect::Deny: ota.deny(); break;
                        default: break;
                        }
                    }
                }
            }
        }
        if (view.now_ms >= next_poll) {
            next_poll = view.now_ms + 1000;
            board.poll(view);
        }
        if (scene() != last_scene || last_rotation != view.settings.rotation) {
            full = full || last_rotation != view.settings.rotation;
            last_scene = scene();
            last_rotation = view.settings.rotation;
            urgent = immediate = true;
        }
        location.store(view.page);
        if (shutting_down && ota.busy()) shutting_down = false;
        if (shutting_down && display.idle()) {
            if (!display.sleep()) ESP_LOGW("ws154v2", "Display sleep failed");
            board.power_off();
            // USB continues supplying the board after the battery latch is released.
            ESP_ERROR_CHECK(esp_sleep_enable_ext1_wakeup_io(1ULL << GPIO_NUM_0,
                                                          ESP_EXT1_WAKEUP_ANY_LOW));
            esp_deep_sleep_start();
        }
        if (!shutting_down && frames.due(view, urgent, immediate)) {
            screens.render(view);
            display.submit(canvas, full);
            urgent = immediate = full = false;
            frames.submitted(view);
        }
        if (live.phase == OtaPhase::Rebooting) {
            if (!reboot_deadline) reboot_deadline = view.now_ms + 20000;
            else if (display.idle() || view.now_ms >= reboot_deadline) esp_restart();
        }
        switch (boot_guard.observe(view.now_ms, display.ready())) {
        case BootAction::Verify: ble.verify_boot(); break;
        case BootAction::Restart:
            // Restarting an unconfirmed OTA image lets the bootloader restore the previous slot.
            ESP_LOGE("ws154v2", "Initial display refresh timed out; restarting unconfirmed image");
            esp_restart();
            break;
        default: break;
        }
        // Bound BLE/OTA event latency while GPIO notifications wake input immediately.
        uint32_t wait_ms = board.keys_need_polling() ? 10 : 100;
        const uint64_t now_ms = esp_timer_get_time() / 1000;
        if (view.touch_available && touch_enabled)
            wait_ms = static_cast<uint32_t>(std::min<uint64_t>(wait_ms,
                                next_touch > now_ms ? next_touch - now_ms : 0));
        touch_interrupt = board.wait_inputs(wait_ms);
    }
}

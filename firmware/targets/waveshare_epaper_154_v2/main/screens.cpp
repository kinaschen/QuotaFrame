#include "screens.hpp"
#include "panel_logic.hpp"
#include <algorithm>
#include <cstdio>
namespace usage_panel::epaper154 {
void Screens::center(int y, const char *text, int scale) {
    c_.text((200 - Canvas::text_width(text, scale)) / 2, y, text, scale);
}
void Screens::header(const View &v, const char *title) {
    c_.text(8, 8, title, 2);
    char b[8];
    if (v.battery < 0) snprintf(b, sizeof(b), "--");
    else snprintf(b, sizeof(b), "%d%%", std::clamp(v.battery, 0, 100));
    c_.text_right(192, 12, b);
    c_.fill(8, 28, 184, 1);
}
void Screens::bar(int y, int percent) {
    c_.frame(8, y, 184, 9, 1);
    if (percent >= 0)
        c_.fill(10, y + 2, std::clamp(percent, 0, 100) * 180 / 100, 5);
}
void Screens::tabs(const View &v) {
    c_.fill(0, 174, 200, 1);
    const char *labels[] = {"OVERVIEW", provider_label(v.model.display_provider(0)),
                            provider_label(v.model.display_provider(1))};
    for (int i = 0; i < 3; ++i) {
        const int x = i * 200 / 3, right = (i + 1) * 200 / 3;
        const bool selected = static_cast<int>(v.page) == i;
        if (selected) c_.fill(x + 1, 176, right - x - 2, 22);
        c_.text(x + (right - x - Canvas::text_width(labels[i], 1)) / 2, 184, labels[i], 1,
                selected ? Ink::White : Ink::Black);
    }
}
void Screens::home(const View &v) {
    header(v, "QUOTAFRAME");
    for (int i = 0; i < 2; ++i) {
        const Provider p = v.model.display_provider(i);
        const int y = 39 + i * 68;
        c_.text(8, y, provider_label(p), 2);
        c_.text_right(192, y + 4, display_state_name(v.model.display_state(p, v.encrypted)));
        const int value = window_percent(v, p, false);
        const int week = window_percent(v, p, true);
        char b[24];
        if (value >= 0) snprintf(b, sizeof(b), "SHORT %d%%", value);
        else if (week >= 0) snprintf(b, sizeof(b), "WEEK %d%%", week);
        else snprintf(b, sizeof(b), "NO DATA");
        c_.text(8, y + 22, b, 2);
        bar(y + 43, value >= 0 ? value : week);
    }
    if (v.touch_available) tabs(v);
    else {
        c_.fill(8, 174, 184, 1);
        c_.text(8, 183, "BOOT NEXT");
        c_.text_right(192, 183, "PWR CLOCK");
    }
}
void Screens::detail(const View &v, Provider p) {
    header(v, provider_label(p));
    c_.text(8, 37, display_state_name(v.model.display_state(p, v.encrypted)));
    for (int i = 0; i < 2; ++i) {
        const int y = 54 + i * 65;
        const int value = window_percent(v, p, i);
        c_.text(8, y + 5, i ? "WEEK" : "SHORT", 2);
        char b[24];
        if (value < 0) snprintf(b, sizeof(b), "--");
        else snprintf(b, sizeof(b), "%d%%", value);
        c_.text_right(192, y, b, 3);
        bar(y + 26, value);
        reset_label(v, p, i, b, sizeof(b));
        c_.text(8, y + 42, "RESET IN");
        c_.text_right(192, y + 42, b);
    }
    if (v.touch_available) tabs(v);
    else c_.text(8, 185, "BOOT NEXT / PWR CLOCK");
}
void Screens::clock(const View &v) {
    header(v, "CLOCK");
    char b[32];
    if (v.clock_valid) snprintf(b, sizeof(b), "%02u:%02u", v.hour, v.minute);
    else snprintf(b, sizeof(b), "--:--");
    center(49, b, 6);
    if (v.clock_valid) snprintf(b, sizeof(b), "%04u-%02u-%02u", v.year, v.month, v.day);
    else snprintf(b, sizeof(b), "WAITING FOR TIME");
    center(106, b, v.clock_valid ? 2 : 1);
    if (v.environment_valid)
        snprintf(b, sizeof(b), "%.1f C  %.0f%% RH", v.temperature, v.humidity);
    else snprintf(b, sizeof(b), "SENSOR --");
    center(143, b);
    center(183, v.touch_available ? "TAP TO RETURN" : "PWR RETURN / BOOT NEXT");
}
void Screens::settings(const View &v) {
    header(v, "SETTINGS");
    for (int i = 0; i < 2; ++i) {
        const int y = 47 + i * 47;
        char b[20];
        snprintf(b, sizeof(b), "%s %s", v.focus == i ? ">" : " ", i ? "ROTATION" : "REFRESH");
        c_.text(8, y, b, 2);
        const unsigned value = i ? v.settings.rotation * 90 :
                                   refresh_interval_ms(v.settings.refresh) / 1000;
        snprintf(b, sizeof(b), "%u%s", value, i ? " DEG" : " SECONDS");
        c_.text(20, y + 22, b);
    }
    center(150, v.save_error ? "SAVE FAILED / TAP RETRY" :
                v.touch_available ? "TAP ROW TO CHANGE" : "BOOT CHANGE / PWR SELECT");
    if (v.touch_available) {
        c_.frame(66, 168, 68, 26, 1);
        center(178, "DONE");
    } else {
        center(170, "HOLD BOOT EXIT");
        center(185, "HOLD PWR OFF");
    }
}
void Screens::pairing(const View &v) {
    header(v, "PAIRING");
    center(46, "ENTER CODE ON BRIDGE");
    char code[8];
    snprintf(code, sizeof(code), "%06lu", static_cast<unsigned long>(v.passkey % 1000000));
    center(76, code, 5);
    center(132, v.device_name);
    center(169, "BOOT NEW CODE");
}
void Screens::ota(const View &v) {
    header(v, "FIRMWARE");
    char version[24];
    snprintf(version, sizeof(version), "%.22s", v.version);
    center(43, version);
    const char *phase = v.ota == OtaStage::Confirming ? "CONFIRM UPDATE" :
                        v.ota == OtaStage::Verifying ? "VERIFYING" :
                        v.ota == OtaStage::Rebooting ? "RESTARTING" : "RECEIVING";
    center(66, phase, 2);
    char b[8];
    snprintf(b, sizeof(b), "%u%%", v.ota_percent / 5 * 5);
    center(96, b, 4);
    bar(139, v.ota_percent / 5 * 5);
    if (v.ota == OtaStage::Confirming) {
        if (v.touch_available) {
            c_.frame(8, 157, 88, 26, 1);
            c_.frame(104, 157, 88, 26, 1);
            c_.text(31, 167, "CONFIRM");
            c_.text(136, 167, "DENY");
            center(188, "OR BOOT / HOLD BOOT");
        } else {
            center(166, "BOOT CONFIRM");
            center(183, "HOLD BOOT DENY");
        }
    } else center(174, "KEEP POWER CONNECTED");
}
void Screens::render(const View &v) {
    c_.begin(v.settings.rotation);
    if (v.ota != OtaStage::Idle) ota(v);
    else if (v.has_passkey) pairing(v);
    else switch (v.page) {
        case Page::Home: home(v); break;
        case Page::First: detail(v, v.model.display_provider(0)); break;
        case Page::Second: detail(v, v.model.display_provider(1)); break;
        case Page::Clock: clock(v); break;
        case Page::Settings: settings(v); break;
    }
    if (v.ota_error && v.ota == OtaStage::Idle && !v.has_passkey) {
        c_.fill(0, 175, 200, 25);
        c_.text(5, 184, v.ota_error, 1, Ink::White);
    }
}
} // namespace usage_panel::epaper154

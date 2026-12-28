#include "panel_logic.hpp"
#include <cstdio>
#include <algorithm>
namespace usage_panel::epaper154 {
void Button::begin(bool pressed, uint64_t now) {
    raw_ = down_ = pressed;
    armed_ = !pressed;
    held_ = false;
    changed_ = started_ = now;
}
KeyAction Button::update(bool pressed, uint64_t now) {
    if (pressed != raw_) {
        raw_ = pressed;
        changed_ = now;
    }
    if (now - changed_ >= 30 && down_ != raw_) {
        down_ = raw_;
        if (down_) {
            started_ = now;
            held_ = false;
        } else {
            const bool click = armed_ && !held_;
            armed_ = true;
            return click ? KeyAction::Click : KeyAction::None;
        }
    }
    if (armed_ && down_ && raw_ && !held_ && now - started_ >= hold_ms_) {
        held_ = true;
        return KeyAction::Hold;
    }
    return KeyAction::None;
}
Page adjacent_page(Page page, bool previous) {
    const auto index = static_cast<unsigned>(page);
    return index >= 3 ? Page::Home : static_cast<Page>((index + (previous ? 2 : 1)) % 3);
}
void toggle_clock(View &v) {
    if (v.page == Page::Clock) v.page = v.clock_return;
    else {
        v.clock_return = v.page == Page::Settings ? Page::Home : v.page;
        v.page = Page::Clock;
    }
}
bool navigate(View &v, KeyAction boot, KeyAction power) {
    if (boot == KeyAction::Hold) {
        v.page = v.page == Page::Settings ? Page::Home : Page::Settings;
        v.focus = 0;
    } else if (v.page == Page::Settings) {
        if (power == KeyAction::Click)
            v.focus = (v.focus + 1) % 2;
        if (boot == KeyAction::Click) {
            if (v.save_error)
                return true;
            auto &value = v.focus ? v.settings.rotation : v.settings.refresh;
            value = (value + 1) % 4;
            return true;
        }
    } else if (power == KeyAction::Click) {
        toggle_clock(v);
    } else if (boot == KeyAction::Click) {
        if (v.page == Page::Clock) v.page = v.clock_return;
        v.page = adjacent_page(v.page, false);
    }
    return false;
}
int window_percent(const View &v, Provider p, bool week) {
    const auto &s = v.model.snapshot(p);
    const auto &w = week ? s.week_window : s.short_window;
    const bool latest = week ? s.latest_week_present : s.latest_short_present;
    return s.has_valid_data && w.present && (latest || !v.encrypted) ? w.used_percent : -1;
}
void reset_label(const View &v, Provider p, bool week, char *out, size_t size) {
    const auto &s = v.model.snapshot(p);
    const auto &w = week ? s.week_window : s.short_window;
    const uint32_t epoch = v.model.estimated_epoch(p, v.now_ms);
    if (!v.encrypted || window_percent(v, p, week) < 0 || !w.has_reset || !epoch)
        snprintf(out, size, "--");
    else if (w.reset_at <= epoch)
        snprintf(out, size, "WAIT");
    else {
        const uint32_t minutes = (w.reset_at - epoch + 59ULL) / 60;
        if (minutes >= 1440)
            snprintf(out, size, "%luD %02luH", static_cast<unsigned long>(minutes / 1440),
                     static_cast<unsigned long>(minutes / 60 % 24));
        else
            snprintf(out, size, "%luH %02luM", static_cast<unsigned long>(minutes / 60),
                     static_cast<unsigned long>(minutes % 60));
    }
}
DirtyRegion changed_region(const uint8_t *previous, const uint8_t *next) {
    int left = 25, right = 0, top = 200, bottom = 0;
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 25; ++x)
            if (previous[y * 25 + x] != next[y * 25 + x]) {
                left = std::min(left, x); right = std::max(right, x + 1);
                top = std::min(top, y); bottom = std::max(bottom, y + 1);
            }
    if (right == 0) return {};
    return {uint16_t(left * 8), uint16_t(top), uint16_t(right * 8), uint16_t(bottom)};
}
namespace {
uint32_t clock_minute(const View &v) {
    return v.clock_valid ? (((uint32_t(v.year) * 12 + v.month) * 32 + v.day) * 24 + v.hour) * 60 +
                          v.minute + 1 : 0;
}
} // namespace
bool FrameSchedule::due(const View &v, bool urgent, bool immediate) const {
    return immediate || (urgent && v.now_ms >= next_urgent_) || v.now_ms >= next_frame_ ||
           (v.page == Page::Clock && clock_minute(v) != clock_minute_);
}
void FrameSchedule::submitted(const View &v) {
    next_frame_ = v.now_ms + refresh_interval_ms(v.settings.refresh);
    next_urgent_ = v.now_ms + 1000;
    clock_minute_ = clock_minute(v);
}
} // namespace usage_panel::epaper154

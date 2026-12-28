#include "touch_logic.hpp"
#include "panel_logic.hpp"
#include <algorithm>
#include <cstdlib>
namespace usage_panel::epaper154 {
TouchPoint decode_touch(const uint8_t data[5]) {
    const unsigned count = data[0] & 0x0f;
    if (!count) return {TouchState::Released};
    if (count != 1 || (data[1] >> 6) == 3) return {};
    if ((data[1] >> 6) == 1) return {TouchState::Released};
    const int x = ((data[1] & 0x0f) << 8) | data[2];
    const int y = ((data[3] & 0x0f) << 8) | data[4];
    if (x >= 200 || y >= 200) return {};
    return {TouchState::Pressed, x, y};
}
TouchPoint logical_touch(TouchPoint p, uint8_t rotation) {
    if (p.state != TouchState::Pressed) return p;
    if (p.x < 0 || p.y < 0 || p.x >= 200 || p.y >= 200 || rotation > 3) return {};
    switch (rotation) {
    case 1: return {p.state, p.y, 199 - p.x};
    case 2: return {p.state, 199 - p.x, 199 - p.y};
    case 3: return {p.state, 199 - p.y, p.x};
    default: return p;
    }
}
TouchEvent TouchTracker::update(TouchPoint native, uint8_t rotation, uint64_t now) {
    const auto p = logical_touch(native, rotation);
    if (p.state == TouchState::Invalid || (active_ && rotation != rotation_)) {
        cancel();
        return {};
    }
    if (p.state == TouchState::Released) {
        TouchEvent event;
        if (active_ && !held_) {
            const int dx = x_ - start_x_, dy = y_ - start_y_;
            if (std::abs(dx) >= 40 && std::abs(dx) > 2 * std::abs(dy))
                event = {dx < 0 ? TouchAction::Next : TouchAction::Previous, x_, y_};
            else if (max_motion_ <= 12 && now - started_ >= 30 && now - started_ < 800)
                event = {TouchAction::Tap, x_, y_};
        }
        active_ = false;
        armed_ = true;
        return event;
    }
    if (!armed_) return {};
    if (!active_) {
        active_ = true;
        held_ = false;
        started_ = now;
        rotation_ = rotation;
        x_ = start_x_ = p.x;
        y_ = start_y_ = p.y;
        max_motion_ = 0;
    }
    x_ = p.x; y_ = p.y;
    max_motion_ = std::max({max_motion_, std::abs(x_ - start_x_), std::abs(y_ - start_y_)});
    if (!held_ && max_motion_ <= 12 && now - started_ >= 800) {
        held_ = true;
        return {TouchAction::Hold, x_, y_};
    }
    return {};
}
bool navigate_touch(View &v, TouchEvent e) {
    if (e.action == TouchAction::Hold)
        return navigate(v, KeyAction::Hold, KeyAction::None);
    if (v.page == Page::Settings) {
        if (e.action != TouchAction::Tap) return false;
        if (e.y >= 164) {
            v.page = Page::Home;
            return false;
        }
        if (e.y >= 36 && e.y < 140) {
            v.focus = e.y < 90 ? 0 : 1;
            return navigate(v, KeyAction::Click, KeyAction::None);
        }
    } else if (e.action == TouchAction::Next || e.action == TouchAction::Previous) {
        if (v.page == Page::Clock) v.page = v.clock_return;
        v.page = adjacent_page(v.page, e.action == TouchAction::Previous);
    } else if (e.action == TouchAction::Tap) {
        if (v.page == Page::Clock) toggle_clock(v);
        else if (e.y >= 174) v.page = e.x < 67 ? Page::Home : e.x < 133 ? Page::First : Page::Second;
        else if (v.page == Page::Home && e.y >= 35 && e.y < 174)
            v.page = e.y < 104 ? Page::First : Page::Second;
    }
    return false;
}
TouchEffect route_touch(View &v, TouchEvent e) {
    if (v.ota == OtaStage::Confirming) {
        if (e.action == TouchAction::Tap && e.y >= 157 && e.y < 183) {
            if (e.x >= 8 && e.x < 96) return TouchEffect::Confirm;
            if (e.x >= 104 && e.x < 192) return TouchEffect::Deny;
        }
        return TouchEffect::None;
    }
    if (v.ota != OtaStage::Idle || v.has_passkey) return TouchEffect::None;
    return navigate_touch(v, e) ? TouchEffect::Save : TouchEffect::None;
}
} // namespace usage_panel::epaper154

#pragma once
#include "view.hpp"
namespace usage_panel::epaper154 {
enum class TouchState : uint8_t { Released, Pressed, Invalid };
struct TouchPoint {
    TouchState state = TouchState::Invalid;
    int x = 0, y = 0;
};
enum class TouchAction : uint8_t { None, Tap, Hold, Next, Previous };
struct TouchEvent {
    TouchAction action = TouchAction::None;
    int x = 0, y = 0;
};
/** Decodes five consecutive FT6336 bytes beginning at TD_STATUS (0x02). */
TouchPoint decode_touch(const uint8_t data[5]);
/** Inverse of the canvas rotation; coordinates outside 0-199 are rejected. */
TouchPoint logical_touch(TouchPoint native, uint8_t rotation);
/** Single-finger tap/hold/swipe recognition. Errors/multitouch cancel until a clean release. */
class TouchTracker {
  public:
    /** Use across scene changes, display transfers and security prompts. */
    void cancel() { active_ = armed_ = false; }
    TouchEvent update(TouchPoint point, uint8_t rotation, uint64_t now_ms);
    /** Keep sampling a contact or suppressed gesture until a clean release. */
    bool needs_polling() const { return active_ || !armed_; }
  private:
    bool active_ = false, armed_ = false, held_ = false;
    int start_x_ = 0, start_y_ = 0, x_ = 0, y_ = 0, max_motion_ = 0;
    uint8_t rotation_ = 0;
    uint64_t started_ = 0;
};
/** Routes normal-page gestures. Returns true when persistent settings need saving. */
bool navigate_touch(View &view, TouchEvent event);
enum class TouchEffect : uint8_t { None, Save, Confirm, Deny };
/** Mirrors AMOLED input priority: OTA > pairing > normal navigation/settings. */
TouchEffect route_touch(View &view, TouchEvent event);
} // namespace usage_panel::epaper154

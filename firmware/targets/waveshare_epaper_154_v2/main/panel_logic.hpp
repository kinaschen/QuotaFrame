#pragma once
#include "view.hpp"
namespace usage_panel::epaper154 {
enum class KeyAction : uint8_t { None, Click, Hold };
/** Active-low inputs are sampled as pressed=true. A hold never produces a release click. */
class Button {
  public:
    explicit Button(uint32_t hold_ms = 800) : hold_ms_(hold_ms) {}
    /** Suppresses a key already held at boot until its first debounced release. */
    void begin(bool pressed, uint64_t now_ms);
    KeyAction update(bool pressed, uint64_t now_ms);
    /** Continue debounce/hold sampling until a pressed key has been released. */
    bool needs_polling() const { return raw_ || down_; }
  private:
    uint32_t hold_ms_;
    bool raw_ = false, down_ = false, held_ = false, armed_ = false;
    uint64_t changed_ = 0, started_ = 0;
};
constexpr uint32_t refresh_interval_ms(uint8_t index) {
    constexpr uint32_t intervals[] = {15000, 30000, 60000, 120000};
    return intervals[index < 4 ? index : 1];
}
Page adjacent_page(Page page, bool previous);
void toggle_clock(View &view);
/** Returns whether a persistent setting changed. Settings has two editable rows. */
bool navigate(View &view, KeyAction boot, KeyAction power);
/** Latest windows online, cached windows offline. Absent windows return -1. */
int window_percent(const View &view, Provider provider, bool week);
/** Minute-resolution reset label; offline or absent windows return "--". */
void reset_label(const View &view, Provider provider, bool week, char *out, size_t size);
/** Native, byte-aligned display window with exclusive end coordinates. Empty when x0 == x1. */
struct DirtyRegion {
    uint16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool empty() const { return x0 == x1 || y0 == y1; }
    bool valid() const {
        return x0 < x1 && y0 < y1 && x1 <= 200 && y1 <= 200 && x0 % 8 == 0 && x1 % 8 == 0;
    }
};
/** Compares 5000-byte native monochrome frames. */
DirtyRegion changed_region(const uint8_t *previous, const uint8_t *next);

/** Full refresh after initialization, recovery, explicit requests and 20 partial updates. */
class RefreshPolicy {
  public:
    bool full(bool requested) const { return requested || !valid_ || partials_ >= 20; }
    void completed(bool full_refresh, bool success) {
        valid_ = success;
        if (success) partials_ = full_refresh ? 0 : partials_ + 1;
    }
  private:
    bool valid_ = false;
    unsigned partials_ = 0;
};

enum class BootAction { Wait, Verify, Restart };
/** Display readiness is latched; a missing first frame must not suppress OTA rollback forever. */
class BootGuard {
  public:
    explicit BootGuard(uint64_t started_ms) : deadline_(started_ms + 45000) {}
    BootAction observe(uint64_t now_ms, bool display_ready) {
        ready_ = ready_ || display_ready;
        return ready_ ? BootAction::Verify : now_ms >= deadline_ ? BootAction::Restart : BootAction::Wait;
    }
  private:
    uint64_t deadline_;
    bool ready_ = false;
};

/** Schedules bounded peripheral retries independently of the main input loop. */
class PollSchedule {
  public:
    explicit PollSchedule(uint32_t interval_ms) : interval_(interval_ms) {}
    bool due(uint64_t now_ms) const { return now_ms >= next_; }
    void completed(uint64_t now_ms, bool ok) {
        failures_ = ok ? 0 : failures_ < 4 ? failures_ + 1 : 4;
        next_ = now_ms + (ok ? interval_ : 1000U << failures_);
    }
    void request() { next_ = 0; }
  private:
    uint32_t interval_;
    uint64_t next_ = 0;
    unsigned failures_ = 0;
};

/** The clock's visible minute is independent of the selected usage refresh interval. */
class FrameSchedule {
  public:
    bool due(const View &v, bool urgent, bool immediate) const;
    void submitted(const View &v);
  private:
    uint64_t next_frame_ = 0, next_urgent_ = 0;
    uint32_t clock_minute_ = 0;
};
} // namespace usage_panel::epaper154

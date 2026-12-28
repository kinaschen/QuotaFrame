#include "canvas.hpp"
#include "panel_logic.hpp"
#include "screens.hpp"
#include "touch_logic.hpp"
#include "unity.h"
#include <cstring>
#include <initializer_list>
using namespace usage_panel;
using namespace usage_panel::epaper154;
namespace {
Canvas canvas;
UsageUpdate sample(SourceState state = SourceState::Ok) {
    UsageUpdate s;
    s.state = state;
    s.sent_at = s.sampled_at = 1800000000;
    s.short_window = {true, 100, true, 1800003660};
    s.week_window = {true, 50, true, 1800086400};
    return s;
}
bool black(int x, int y) { return canvas.data()[y * 25 + x / 8] & (0x80 >> (x % 8)); }
} // namespace
TEST_CASE("boot-held power key must be released before it can shut down", "[input]") {
    Button key(2500);
    key.begin(true, 0);
    TEST_ASSERT_EQUAL(KeyAction::None, key.update(true, 5000));
    key.update(false, 5001);
    TEST_ASSERT_EQUAL(KeyAction::None, key.update(false, 5031));
    key.update(true, 5100);
    key.update(true, 5130);
    TEST_ASSERT_EQUAL(KeyAction::Hold, key.update(true, 7630));
    key.update(false, 7700);
    TEST_ASSERT_EQUAL(KeyAction::None, key.update(false, 7730));
}
TEST_CASE("button bounce cannot create a click and a hold has no release click", "[input]") {
    Button key;
    key.begin(false, 0);
    key.update(true, 10);
    key.update(false, 20);
    TEST_ASSERT_EQUAL(KeyAction::None, key.update(false, 60));
    key.update(true, 100);
    key.update(true, 130);
    TEST_ASSERT_EQUAL(KeyAction::Hold, key.update(true, 930));
    key.update(false, 940);
    TEST_ASSERT_EQUAL(KeyAction::None, key.update(false, 970));
    key.update(true, 1000);
    key.update(true, 1030);
    key.update(false, 1100);
    TEST_ASSERT_EQUAL(KeyAction::Click, key.update(false, 1130));
}
TEST_CASE("key wakeups keep sampling through debounce and return to idle after release", "[power]") {
    Button key;
    key.begin(false, 0);
    TEST_ASSERT_FALSE(key.needs_polling());
    key.update(true, 1000);
    TEST_ASSERT_TRUE(key.needs_polling());
    key.update(true, 1030);
    key.update(false, 1100);
    TEST_ASSERT_TRUE(key.needs_polling());
    TEST_ASSERT_EQUAL(KeyAction::Click, key.update(false, 1130));
    TEST_ASSERT_FALSE(key.needs_polling());
    key.begin(true, 2000);
    TEST_ASSERT_TRUE(key.needs_polling());
    TEST_ASSERT_EQUAL(KeyAction::None, key.update(true, 5000));
    key.update(false, 5010);
    TEST_ASSERT_TRUE(key.needs_polling());
    TEST_ASSERT_EQUAL(KeyAction::None, key.update(false, 5040));
    TEST_ASSERT_FALSE(key.needs_polling());
}
TEST_CASE("pages cycle in both directions and settings stay outside the ring", "[navigation]") {
    View v;
    for (int i = 0; i < 3; ++i) navigate(v, KeyAction::Click, KeyAction::None);
    TEST_ASSERT_EQUAL(Page::Home, v.page);
    navigate(v, KeyAction::None, KeyAction::Click);
    TEST_ASSERT_EQUAL(Page::Clock, v.page);
    navigate(v, KeyAction::None, KeyAction::Click);
    TEST_ASSERT_EQUAL(Page::Home, v.page);
    navigate(v, KeyAction::Hold, KeyAction::None);
    TEST_ASSERT_EQUAL(Page::Settings, v.page);
    TEST_ASSERT_TRUE(navigate(v, KeyAction::Click, KeyAction::None));
    TEST_ASSERT_EQUAL(2, v.settings.refresh);
    navigate(v, KeyAction::None, KeyAction::Click);
    TEST_ASSERT_TRUE(navigate(v, KeyAction::Click, KeyAction::None));
    TEST_ASSERT_EQUAL(1, v.settings.rotation);
    navigate(v, KeyAction::Hold, KeyAction::None);
    TEST_ASSERT_EQUAL(Page::Home, v.page);
}
TEST_CASE("partial publications hide old windows online and retain them offline", "[usage]") {
    View v;
    v.encrypted = true;
    auto s = sample();
    TEST_ASSERT_TRUE(v.model.apply(s, 0));
    s.state = SourceState::Partial;
    s.short_window = {};
    TEST_ASSERT_TRUE(v.model.apply(s, 0));
    TEST_ASSERT_EQUAL(-1, window_percent(v, Provider::Codex, false));
    TEST_ASSERT_EQUAL(50, window_percent(v, Provider::Codex, true));
    v.encrypted = false;
    TEST_ASSERT_EQUAL(100, window_percent(v, Provider::Codex, false));
    char label[24];
    reset_label(v, Provider::Codex, false, label, sizeof(label));
    TEST_ASSERT_EQUAL_STRING("--", label);
}
TEST_CASE("a failed settings save retries the same values", "[navigation]") {
    View v;
    v.page = Page::Settings;
    v.settings.refresh = 3;
    v.save_error = true;
    TEST_ASSERT_TRUE(navigate(v, KeyAction::Click, KeyAction::None));
    TEST_ASSERT_EQUAL(3, v.settings.refresh);
}
TEST_CASE("reset labels round up minutes and become WAIT at reset", "[usage]") {
    View v;
    v.encrypted = true;
    v.model.apply(sample(), 0);
    char label[24];
    reset_label(v, Provider::Codex, false, label, sizeof(label));
    TEST_ASSERT_EQUAL_STRING("1H 01M", label);
    v.now_ms = 3660000;
    reset_label(v, Provider::Codex, false, label, sizeof(label));
    TEST_ASSERT_EQUAL_STRING("WAIT", label);
}
TEST_CASE("refresh failures and partial limit invalidate the baseline", "[refresh]") {
    RefreshPolicy p;
    TEST_ASSERT_TRUE(p.full(false));
    p.completed(true, true);
    for (int i = 0; i < 20; ++i) {
        TEST_ASSERT_FALSE(p.full(false));
        p.completed(false, true);
    }
    TEST_ASSERT_TRUE(p.full(false));
    p.completed(true, true);
    TEST_ASSERT_TRUE(p.full(true));
    p.completed(false, false);
    TEST_ASSERT_TRUE(p.full(false));
}
TEST_CASE("dirty windows align native bytes and include both extreme corners", "[refresh]") {
    static uint8_t a[5000]{}, b[5000]{};
    TEST_ASSERT_TRUE(changed_region(a, b).empty());
    b[12 * 25 + 3] = 1;
    auto r = changed_region(a, b);
    TEST_ASSERT_TRUE(r.valid());
    TEST_ASSERT_EQUAL(24, r.x0); TEST_ASSERT_EQUAL(32, r.x1);
    TEST_ASSERT_EQUAL(12, r.y0); TEST_ASSERT_EQUAL(13, r.y1);
    b[0] = 1; b[4999] = 1;
    r = changed_region(a, b);
    TEST_ASSERT_EQUAL(0, r.x0); TEST_ASSERT_EQUAL(200, r.x1);
    TEST_ASSERT_EQUAL(0, r.y0); TEST_ASSERT_EQUAL(200, r.y1);
}
TEST_CASE("display startup failure expires and successful first frame stays latched", "[boot]") {
    BootGuard boot(1000);
    TEST_ASSERT_EQUAL(BootAction::Wait, boot.observe(45999, false));
    TEST_ASSERT_EQUAL(BootAction::Restart, boot.observe(46000, false));
    BootGuard recovered(1000);
    TEST_ASSERT_EQUAL(BootAction::Verify, recovered.observe(2000, true));
    TEST_ASSERT_EQUAL(BootAction::Verify, recovered.observe(90000, false));
}
TEST_CASE("peripheral failures back off and a valid sample restores the normal cadence", "[poll]") {
    PollSchedule poll(60000);
    TEST_ASSERT_TRUE(poll.due(0));
    poll.completed(0, false);
    TEST_ASSERT_FALSE(poll.due(1999)); TEST_ASSERT_TRUE(poll.due(2000));
    poll.completed(2000, false);
    TEST_ASSERT_FALSE(poll.due(5999)); TEST_ASSERT_TRUE(poll.due(6000));
    poll.completed(6000, false);
    poll.completed(14000, false);
    poll.completed(30000, false);
    TEST_ASSERT_FALSE(poll.due(45999)); TEST_ASSERT_TRUE(poll.due(46000));
    poll.completed(46000, true);
    TEST_ASSERT_FALSE(poll.due(105999)); TEST_ASSERT_TRUE(poll.due(106000));
    poll.request(); TEST_ASSERT_TRUE(poll.due(46001));
}
TEST_CASE("clock minute and midnight updates bypass a 120 second usage interval", "[schedule]") {
    FrameSchedule frames;
    View v;
    v.settings.refresh = 3;
    v.page = Page::Clock; v.clock_valid = true;
    v.year = 2026; v.month = 12; v.day = 31; v.hour = 23; v.minute = 59;
    v.now_ms = 1000;
    frames.submitted(v);
    v.now_ms = 2000;
    TEST_ASSERT_FALSE(frames.due(v, false, false));
    v.year = 2027; v.month = 1; v.day = 1; v.hour = 0; v.minute = 0;
    TEST_ASSERT_TRUE(frames.due(v, false, false));
    frames.submitted(v);
    TEST_ASSERT_FALSE(frames.due(v, false, false));
    v.page = Page::Home; v.minute = 1; v.now_ms = 62000;
    TEST_ASSERT_FALSE(frames.due(v, false, false));
    TEST_ASSERT_TRUE(frames.due(v, false, true));
}
TEST_CASE("all four orientations preserve corners and clip outside the framebuffer", "[render]") {
    const int corners[][2] = {{0, 0}, {199, 0}, {199, 199}, {0, 199}};
    for (int r = 0; r < 4; ++r) {
        canvas.begin(r);
        canvas.pixel(0, 0, Ink::Black);
        TEST_ASSERT_TRUE(black(corners[r][0], corners[r][1]));
        canvas.fill(-10, -10, 10, 10);
        canvas.pixel(200, 200, Ink::Black);
        unsigned pixels = 0;
        for (int i = 0; i < Canvas::kBytes; ++i) pixels += __builtin_popcount(canvas.data()[i]);
        TEST_ASSERT_EQUAL(1, pixels);
    }
}
TEST_CASE("security prompts take precedence over page navigation and error banners", "[render]") {
    Screens screens(canvas);
    View v;
    v.has_passkey = true;
    v.passkey = 123456;
    v.ota_error = "UPDATE DENIED";
    screens.render(v);
    static uint8_t pairing[Canvas::kBytes];
    memcpy(pairing, canvas.data(), sizeof(pairing));
    v.page = Page::Clock;
    v.ota_error = nullptr;
    screens.render(v);
    TEST_ASSERT_EQUAL_MEMORY(pairing, canvas.data(), sizeof(pairing));
    v.ota = OtaStage::Confirming;
    screens.render(v);
    TEST_ASSERT_NOT_EQUAL(0, memcmp(pairing, canvas.data(), sizeof(pairing)));
}
TEST_CASE("FT6336 reports reject multiple contacts and out of range coordinates", "[touch]") {
    uint8_t data[] = {1, 0x80, 199, 0, 199};
    const auto p = decode_touch(data);
    TEST_ASSERT_EQUAL(TouchState::Pressed, p.state);
    TEST_ASSERT_EQUAL(199, p.x);
    data[2] = 200;
    TEST_ASSERT_EQUAL(TouchState::Invalid, decode_touch(data).state);
    data[0] = 2;
    TEST_ASSERT_EQUAL(TouchState::Invalid, decode_touch(data).state);
    data[0] = 0;
    TEST_ASSERT_EQUAL(TouchState::Released, decode_touch(data).state);
}
TEST_CASE("touch mapping is the inverse of all canvas rotations", "[touch]") {
    const int corners[][2] = {{0, 0}, {199, 0}, {199, 199}, {0, 199}};
    for (int r = 0; r < 4; ++r) {
        const auto p = logical_touch({TouchState::Pressed, corners[r][0], corners[r][1]}, r);
        TEST_ASSERT_EQUAL(0, p.x);
        TEST_ASSERT_EQUAL(0, p.y);
    }
}
TEST_CASE("a contact held through refresh or I2C errors cannot become a tap", "[touch]") {
    TouchTracker t;
    TEST_ASSERT_EQUAL(TouchAction::None, t.update({TouchState::Pressed, 50, 50}, 0, 0).action);
    t.update({TouchState::Released}, 0, 10);
    t.update({TouchState::Pressed, 50, 50}, 0, 100);
    t.update({TouchState::Invalid}, 0, 120);
    TEST_ASSERT_EQUAL(TouchAction::None, t.update({TouchState::Released}, 0, 160).action);
    t.update({TouchState::Pressed, 50, 50}, 0, 200);
    t.cancel();
    TEST_ASSERT_EQUAL(TouchAction::None, t.update({TouchState::Released}, 0, 250).action);
    t.update({TouchState::Pressed, 50, 50}, 0, 300);
    TEST_ASSERT_EQUAL(TouchAction::Tap, t.update({TouchState::Released}, 0, 400).action);
}
TEST_CASE("swipes and long holds produce exactly one action per contact", "[touch]") {
    TouchTracker t;
    t.update({TouchState::Released}, 0, 0);
    t.update({TouchState::Pressed, 150, 70}, 0, 100);
    t.update({TouchState::Pressed, 60, 72}, 0, 200);
    TEST_ASSERT_EQUAL(TouchAction::Next, t.update({TouchState::Released}, 0, 250).action);
    TEST_ASSERT_EQUAL(TouchAction::None, t.update({TouchState::Released}, 0, 300).action);
    t.update({TouchState::Pressed, 70, 80}, 0, 1000);
    TEST_ASSERT_EQUAL(TouchAction::Hold, t.update({TouchState::Pressed, 70, 80}, 0, 1800).action);
    TEST_ASSERT_EQUAL(TouchAction::None, t.update({TouchState::Released}, 0, 1900).action);
}
TEST_CASE("touch wakeups resume gestures and suppressed contacts stay polled until release", "[power]") {
    TouchTracker t;
    TEST_ASSERT_TRUE(t.needs_polling());
    t.update({TouchState::Released}, 0, 0);
    TEST_ASSERT_FALSE(t.needs_polling());
    t.update({TouchState::Pressed, 40, 180}, 0, 10000);
    TEST_ASSERT_TRUE(t.needs_polling());
    TEST_ASSERT_EQUAL(TouchAction::Tap, t.update({TouchState::Released}, 0, 10060).action);
    TEST_ASSERT_FALSE(t.needs_polling());
    t.cancel();
    TEST_ASSERT_TRUE(t.needs_polling());
    t.update({TouchState::Pressed, 40, 180}, 0, 11000);
    TEST_ASSERT_TRUE(t.needs_polling());
    TEST_ASSERT_EQUAL(TouchAction::None, t.update({TouchState::Released}, 0, 11100).action);
    TEST_ASSERT_FALSE(t.needs_polling());
    t.update({TouchState::Invalid}, 0, 12000);
    TEST_ASSERT_TRUE(t.needs_polling());
    t.update({TouchState::Released}, 0, 12020);
    TEST_ASSERT_FALSE(t.needs_polling());
}
TEST_CASE("touch tabs and power key preserve the previous usage page across the clock", "[touch]") {
    View v;
    route_touch(v, {TouchAction::Tap, 160, 185});
    TEST_ASSERT_EQUAL(Page::Second, v.page);
    navigate(v, KeyAction::None, KeyAction::Click);
    TEST_ASSERT_EQUAL(Page::Clock, v.page);
    route_touch(v, {TouchAction::Tap, 100, 100});
    TEST_ASSERT_EQUAL(Page::Second, v.page);
    route_touch(v, {TouchAction::Previous});
    TEST_ASSERT_EQUAL(Page::First, v.page);
    route_touch(v, {TouchAction::Hold, 100, 100});
    TEST_ASSERT_EQUAL(Page::Settings, v.page);
    TEST_ASSERT_EQUAL(TouchEffect::Save, route_touch(v, {TouchAction::Tap, 80, 100}));
    TEST_ASSERT_EQUAL(1, v.settings.rotation);
    route_touch(v, {TouchAction::Tap, 100, 180});
    TEST_ASSERT_EQUAL(Page::Home, v.page);
}
TEST_CASE("touch pairing and OTA phases block navigation and only confirmation buttons act", "[touch]") {
    View v;
    v.has_passkey = true;
    TEST_ASSERT_EQUAL(TouchEffect::None, route_touch(v, {TouchAction::Next}));
    TEST_ASSERT_EQUAL(Page::Home, v.page);
    v.ota = OtaStage::Confirming;
    TEST_ASSERT_EQUAL(TouchEffect::None, route_touch(v, {TouchAction::Hold, 30, 170}));
    TEST_ASSERT_EQUAL(TouchEffect::Confirm, route_touch(v, {TouchAction::Tap, 30, 170}));
    TEST_ASSERT_EQUAL(TouchEffect::Deny, route_touch(v, {TouchAction::Tap, 150, 170}));
    TEST_ASSERT_EQUAL(TouchEffect::None, route_touch(v, {TouchAction::Tap, 100, 170}));
    v.ota = OtaStage::Receiving;
    TEST_ASSERT_EQUAL(TouchEffect::None, route_touch(v, {TouchAction::Tap, 30, 170}));
    TEST_ASSERT_EQUAL(Page::Home, v.page);
}
TEST_CASE("page tabs leave both outside edges white through repeated transitions", "[render]") {
    View v;
    v.touch_available = true;
    Screens screens(canvas);
    for (const Page page : {Page::Home, Page::First, Page::Second, Page::First, Page::Home,
                           Page::Second, Page::Home}) {
        v.page = page;
        screens.render(v);
        for (int y = 175; y < 200; ++y) {
            TEST_ASSERT_FALSE(black(0, y));
            TEST_ASSERT_FALSE(black(199, y));
        }
    }
}

#pragma once
#include "usage_core/usage_state.hpp"
namespace usage_panel::epaper154 {
enum class Page : uint8_t { Home, First, Second, Clock, Settings };
struct Settings {
    uint8_t refresh = 1; // 15, 30, 60 or 120 seconds.
    uint8_t rotation = 0; // Clockwise quarter turns.
};
enum class OtaStage : uint8_t { Idle, Confirming, Receiving, Verifying, Rebooting };
struct View {
    UsageModel model;
    Page page = Page::Home;
    Page clock_return = Page::Home;
    Settings settings;
    int focus = 0;
    bool save_error = false;
    bool connected = false, encrypted = false, has_passkey = false;
    uint32_t passkey = 0;
    bool clock_valid = false, environment_valid = false;
    bool touch_available = false;
    uint16_t year = 0;
    uint8_t month = 0, day = 0, hour = 0, minute = 0;
    float temperature = 0, humidity = 0;
    int battery = -1; // Voltage-derived estimate, or -1 when unavailable.
    OtaStage ota = OtaStage::Idle;
    uint8_t ota_percent = 0;
    char version[24]{};
    const char *ota_error = nullptr;
    uint64_t now_ms = 0;
    char device_name[24]{};
};
} // namespace usage_panel::epaper154

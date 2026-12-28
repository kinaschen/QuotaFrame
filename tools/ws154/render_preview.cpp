#include "canvas.hpp"
#include "screens.hpp"
#include <cstdio>
#include <string>
using namespace usage_panel;
using namespace usage_panel::epaper154;
int main(int argc, char **argv) {
    if (argc != 2) return 1;
    static Canvas canvas;
    Screens screens(canvas);
    View v;
    v.encrypted = v.connected = true;
    v.touch_available = true;
    v.battery = 72;
    v.clock_valid = v.environment_valid = true;
    v.year = 2026; v.month = 12; v.day = 7; v.hour = 14; v.minute = 30;
    v.temperature = 24.6f; v.humidity = 48;
    snprintf(v.device_name, sizeof(v.device_name), "QF-WS-E154V2-1234");
    for (int i = 0; i < 3; ++i) {
        UsageUpdate u;
        u.provider = static_cast<Provider>(i);
        u.state = SourceState::Ok;
        u.sent_at = u.sampled_at = 1800000000;
        u.short_window = {true, static_cast<uint8_t>(42 + i * 27), true, 1800005045};
        u.week_window = {true, static_cast<uint8_t>(18 + i * 20), true, 1800439320};
        v.model.apply(u, 0);
    }
    auto render = [&](const char *name) {
        screens.render(v);
        const auto path = std::string(argv[1]) + "/" + name + ".pbm";
        FILE *f = fopen(path.c_str(), "wb");
        if (!f) return false;
        fprintf(f, "P4\n200 200\n");
        const bool ok = fwrite(canvas.data(), 1, Canvas::kBytes, f) == Canvas::kBytes;
        return fclose(f) == 0 && ok;
    };
    for (int i = 0; i < 5; ++i) {
        v.page = static_cast<Page>(i);
        if (!render(("page_" + std::to_string(i)).c_str())) return 1;
    }
    v.has_passkey = true; v.passkey = 482913;
    if (!render("pairing")) return 1;
    v.ota = OtaStage::Confirming;
    snprintf(v.version, sizeof(v.version), "%.23s", "1.2.3-abcdefghijklmnopqr");
    if (!render("ota_confirm")) return 1;
    v.ota = OtaStage::Receiving; v.ota_percent = 65;
    if (!render("ota_receiving")) return 1;
    v.has_passkey = false; v.ota = OtaStage::Idle; v.page = Page::Home;
    v.encrypted = false;
    if (!render("offline")) return 1;
    v.model = UsageModel{};
    if (!render("no_data")) return 1;
    v.touch_available = false;
    if (!render("buttons_only")) return 1;
    return 0;
}

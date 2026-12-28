#pragma once
#include <cstdint>
namespace usage_panel::epaper154 {
enum class Ink : uint8_t { Black, White };
/** 200 x 200, row-major MSB-first framebuffer; set bits are black. */
class Canvas {
  public:
    static constexpr int kNativeWidth = 200, kNativeHeight = 200;
    static constexpr int kBytes = kNativeWidth * kNativeHeight / 8;
    /** Clears the surface; rotation is clockwise quarter turns, 0-3. */
    void begin(uint8_t rotation, bool black_background = false);
    int width() const { return kNativeWidth; }
    int height() const { return kNativeHeight; }
    const uint8_t *data() const { return bits_; }
    void pixel(int x, int y, Ink ink);
    void fill(int x, int y, int w, int h, Ink ink = Ink::Black);
    void frame(int x, int y, int w, int h, int thickness, Ink ink = Ink::Black);
    void dotted(int x, int y, int w, int t = 1, Ink ink = Ink::Black);
    /** Draws 5 x 7 ASCII glyphs at integer scale; lowercase maps to uppercase. */
    int text(int x, int top, const char *s, int scale = 1, Ink ink = Ink::Black);
    int text_right(int right, int top, const char *s, int scale = 1, Ink ink = Ink::Black);
    static int text_width(const char *s, int scale);
  private:
    uint8_t bits_[kBytes]{};
    uint8_t rotation_ = 0;
    int width_ = kNativeWidth, height_ = kNativeHeight;
};
} // namespace usage_panel::epaper154

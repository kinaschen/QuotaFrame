#pragma once
#include "canvas.hpp"
#include "view.hpp"
namespace usage_panel::epaper154 {
class Screens {
  public:
    explicit Screens(Canvas &canvas) : c_(canvas) {}
    void render(const View &view);
  private:
    Canvas &c_;
    void header(const View &view, const char *title);
    void home(const View &view);
    void detail(const View &view, Provider provider);
    void clock(const View &view);
    void settings(const View &view);
    void pairing(const View &view);
    void ota(const View &view);
    void tabs(const View &view);
    void bar(int y, int percent);
    void center(int y, const char *text, int scale = 1);
};
} // namespace usage_panel::epaper154

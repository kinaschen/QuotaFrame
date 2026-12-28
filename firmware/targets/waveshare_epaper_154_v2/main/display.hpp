#pragma once
#include "canvas.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "panel_logic.hpp"
#include "vendor/epaper.hpp"
#include <atomic>
namespace usage_panel::epaper154 {
/** Owns SPI and refreshes the latest submitted frame on a dedicated worker. */
class Display {
  public:
    bool begin();
    /** Copies the frame. Full-refresh requests survive replacement of a pending frame. */
    void submit(const Canvas &canvas, bool full);
    bool idle() const { return submitted_.load() == completed_.load(); }
    bool ready() const { return completed_.load() != 0 && !failed_.load(); }
    /** Caller must stop submissions and wait for idle() before shutting down. */
    bool sleep() { return idle() && panel_.sleep(); }
  private:
    Epaper panel_;
    SemaphoreHandle_t lock_ = nullptr;
    TaskHandle_t task_ = nullptr;
    uint8_t pending_[Canvas::kBytes]{}, active_[Canvas::kBytes]{}, last_[Canvas::kBytes]{},
            displayed_[Canvas::kBytes]{};
    bool pending_full_ = false, has_last_ = false;
    std::atomic<uint32_t> submitted_{0}, completed_{0};
    std::atomic<bool> failed_{false};
    static void worker(void *context);
    void run();
};
} // namespace usage_panel::epaper154

#include "display.hpp"
#include "esp_log.h"
#include "esp_timer.h"
#include <cstring>
namespace usage_panel::epaper154 {
bool Display::begin() {
    lock_ = xSemaphoreCreateMutex();
    if (!lock_ || !panel_.begin())
        return false;
    return xTaskCreate(worker, "epaper154", 4096, this, 4, &task_) == pdPASS;
}
void Display::submit(const Canvas &canvas, bool full) {
    xSemaphoreTake(lock_, portMAX_DELAY);
    if (!full && !failed_.load() && has_last_ &&
        memcmp(last_, canvas.data(), sizeof(last_)) == 0) {
        xSemaphoreGive(lock_);
        return;
    }
    memcpy(last_, canvas.data(), sizeof(last_));
    memcpy(pending_, canvas.data(), sizeof(pending_));
    has_last_ = true;
    pending_full_ = pending_full_ || full;
    submitted_.fetch_add(1);
    xSemaphoreGive(lock_);
    xTaskNotifyGive(task_);
}
void Display::worker(void *context) { static_cast<Display *>(context)->run(); }
void Display::run() {
    RefreshPolicy policy;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        xSemaphoreTake(lock_, portMAX_DELAY);
        const uint32_t generation = submitted_.load();
        if (generation == completed_.load()) {
            xSemaphoreGive(lock_);
            continue;
        }
        // The drawing surface uses 1=black; the controller expects 1=white.
        for (int i = 0; i < Canvas::kBytes; ++i)
            active_[i] = ~pending_[i];
        const bool full = policy.full(pending_full_);
        pending_full_ = false;
        xSemaphoreGive(lock_);
        const DirtyRegion region = full ? DirtyRegion{0, 0, 200, 200} : changed_region(displayed_, active_);
        if (region.empty()) {
            completed_.store(generation);
            continue;
        }
        const int64_t started = esp_timer_get_time();
        const bool ok = panel_.refresh(active_, full, region);
        if (ok) memcpy(displayed_, active_, sizeof(displayed_));
        policy.completed(full, ok);
        failed_.store(!ok);
        completed_.store(generation);
        if (!ok)
            ESP_LOGE("ws154v2", "Refresh failed; next frame requires full initialization");
        else
            ESP_LOGI("ws154v2", "Refresh %s %ux%u in %lu ms", full ? "full" : "partial",
                     unsigned(region.x1 - region.x0), unsigned(region.y1 - region.y0),
                     static_cast<unsigned long>((esp_timer_get_time() - started) / 1000));
    }
}
} // namespace usage_panel::epaper154

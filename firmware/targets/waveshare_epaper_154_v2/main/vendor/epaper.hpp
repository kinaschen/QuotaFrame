#pragma once
#include "driver/spi_master.h"
#include "panel_logic.hpp"
namespace usage_panel::epaper154 {
/** Board-specific SPI transport and Waveshare 1.54-inch monochrome refresh sequence. */
class Epaper {
  public:
    bool begin();
    /** Receives exactly 5000 bytes, MSB first, 1=white. Returns false on SPI/BUSY failure. */
    bool refresh(const uint8_t *white_bits, bool full, DirtyRegion region = {0, 0, 200, 200});
    /** Requires exclusive access after all refreshes; reset is needed to resume. */
    bool sleep();
  private:
    spi_device_handle_t spi_ = nullptr;
    bool partial_ready_ = false;
    bool baseline_valid_ = false;
    bool send(bool data, const uint8_t *bytes, size_t size);
    bool command(uint8_t reg);
    bool data(uint8_t value);
    bool wait();
    bool reset();
    bool lut(const uint8_t *waveform);
    bool window(DirtyRegion region);
    bool cursor(DirtyRegion region);
    bool plane(uint8_t command, const uint8_t *bits, DirtyRegion region);
    bool initialize(bool full);
};
} // namespace usage_panel::epaper154

# Waveshare 1.54-inch driver sources

The refresh register sequences and 159-byte full/partial waveform tables come from:

- Repository: https://github.com/waveshareteam/e-Paper
- Commit: `d28b3c4cfc78eef1c6cd6e6e3013654e449d2864`
- Path: `RaspberryPi_JetsonNano/c/lib/e-Paper/EPD_1in54_V2.c`
- License: the upstream permission notice is preserved verbatim in `waveforms.hpp`.

The same tables and initialization sequences are used by the integrated board example:

- Repository: https://github.com/waveshareteam/ESP32-S3-ePaper-1.54
- Commit: `16ab0e8d8caece4b5e2dbc108aa8b9512952d422`
- Paths: `02_Example/ESP-IDF/V2/07_BATT_PWR_Test/components/epaper_driver_bsp/`,
  `main/user_config.h`, and `components/board_power_bsp/`.
- Touch reference: `02_Example/ESP-IDF/V2/13_FT6336_Test/main/` and
  `02_Example/ESP-IDF/V2/11_FactoryProgram/components/port_bsp/port_ft6336.cpp`.
  GPIO7 resets FT6336; GPIO21 is the interrupt input. The local reader polls
  TD_STATUS and the first contact registers, with explicit error/range checking.
- Shared touch-capable factory display: `02_Example/ESP-IDF/V2/11_FactoryProgram/components/port_bsp/port_display.cpp`.
- Battery divider: `02_Example/ESP-IDF/V2/01_ADC_Test/components/adc_bsp/adc_bsp.c`.

The board revision V2 and the upstream panel-driver suffix V2 are separate identifiers.
This target covers the integrated ESP32-S3-ePaper-1.54 V2 and Touch-ePaper-1.54
boards (8 MB Flash, 8 MB Octal PSRAM). Their vendor V2 examples use the same
200 x 200 display mapping and waveform tables; actual behavior on both panels
still needs hardware acceptance. FT6336 is an optional input device at 0x38.

## Local integration

`epaper.cpp` supplies an ESP-IDF SPI transport with 4 MHz transfers, explicit RAM
windows/cursors before each plane, and a bounded 15-second BUSY wait. Native image
rows advance while controller gate addresses descend. The worker converts the
canvas black-bit convention into the controller white-bit convention.

Full refresh initializes both image planes. The first partial update after a full
baseline prepares the vendor partial LUT once; later partial updates reuse it
without resetting the controller. Window X bounds are byte aligned and Y addresses
descend from `199 - y0` to `200 - y1`. Only the changed bounding rectangle is
transmitted. After BUSY clears, both current (`0x24`) and previous (`0x26`)
RAM are synchronized with the displayed rectangle. Owner testing on the touch
board reproduced tab-edge black bars with previous-plane-only synchronization
and confirmed their removal after both planes were synchronized. The controller
remains awake between updates to preserve RAM.

ESP-IDF automatic Light-sleep can isolate GPIOs while the controller completes a
refresh. The transport excludes CS, DC, RESET, BUSY, SCK and MOSI from that switch
using `gpio_sleep_sel_dis`, so controller state survives the CPU's BUSY waits.
The board layer applies the same policy to supply enables, the battery latch,
touch reset and shared I2C pins. Failure to retain a required pin prevents startup.

Normal monochrome page changes retain the baseline. Rotation, failed transfers,
first display and every 20 completed partial updates require full refresh.
Deep sleep invalidates the baseline. Host tests compile the actual driver against
SPI/GPIO/time stubs to check window addressing, LUT reuse, plane-write ordering,
BUSY timeout and recovery; optical acceptance remains a separate hardware check.

The vendor example's LVGL, UI, buttons and audio code are not vendored. Shared
QuotaFrame components provide BLE and OTA; board input and 200 x 200 rendering
are target-owned. Optical behavior, supply controls and refresh timing require
hardware verification.

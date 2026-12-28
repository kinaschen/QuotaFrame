# Waveshare ESP32-S3-ePaper-1.54 V2

Target: `waveshare_epaper_154_v2`; application: `ws_epaper_154_v2`.
ESP-IDF: v6.1. ESP32-S3-PICO-1-N8R8: 8 MB Flash, 8 MB Octal PSRAM.
The same image targets ESP32-S3-ePaper-1.54 V2 and ESP32-S3-Touch-ePaper-1.54,
including their EN variants. FT6336 detection enables touch controls when present;
buttons remain available on both. V1 and the four-color 1.54G are not supported.
Compatibility is based on the shared official V2 display example, not hardware acceptance.

## Verification status

Development target: firmware and the target Unity test app compile with ESP-IDF
v6.1. Host tests exercise input, navigation, settings retry, retained usage,
countdowns, refresh policy, boot deadlines, peripheral retry backoff, clock scheduling,
rotation, FT6336 decoding, touch gestures and security-screen priority. There are
22 target logic cases plus 4 host driver-transport cases. Host-rendered
PBM previews cover the five pages, pairing, OTA, offline and no-data states.

One Touch-ePaper-1.54 board has been flashed. Its owner confirmed the interface
and live usage display through the Bridge. Serial logs confirm 8 MB Flash/PSRAM,
encrypted BLE reconnection, and RTC/FT6336 detection. After the codec-supply
fix, the owner also confirmed clock/temperature/humidity display and touch
operation. Rotation, long-term partial-refresh quality, battery endurance and
OTA/rollback remain subject to hardware acceptance. Battery input/BLE checks for
the power-management build are recorded below; endurance is not measured. The
non-touch V2 has not been tested. The target is not exposed in the browser flasher.

## Build and host checks

Run from the repository root:

```text
eim --version
eim list
eim run "idf.py -C firmware/targets/waveshare_epaper_154_v2 build" v6.1
eim run "idf.py -C firmware/targets/waveshare_epaper_154_v2 merge-bin -o ws_epaper_154_v2_full.bin" v6.1
eim run "idf.py -C firmware/targets/waveshare_epaper_154_v2/test_apps/logic build" v6.1
eim run "python tools/ws154/verify_host.py --output-dir firmware/targets/waveshare_epaper_154_v2/build/previews" v6.1
```

Host checks require a native C/C++ compiler; they use the ESP-IDF checkout's Unity
sources. Building the test app does not execute its tests on a device.
Flashing, erasing storage and publishing require separate authorization.

## Waveshare Hub image for ESP32-S3-Touch-ePaper-1.54

The default build uses 8 MB. For the touch board, the Hub profile uses the
first 4 MB of flash. Keep the two build directories separate. From the
repository root, run:

```text
eim run "idf.py -C firmware/targets/waveshare_epaper_154_v2 -B build-hub -D QUOTAFRAME_HUB_4MB=ON build" v6.1
eim run "idf.py -C firmware/targets/waveshare_epaper_154_v2 -B build-hub -D QUOTAFRAME_HUB_4MB=ON merge-bin -o ws_epaper_154_v2_hub_full.bin" v6.1
```

Use the merged image in `build-hub/` for a full flash at offset zero.
The Hub layout places OTA metadata at 0x10000, before two 0x1f0000-byte
application slots at 0x20000 and 0x210000. This avoids padding the image
through both slots. Switching layouts requires a full image, since an
application-only OTA cannot replace the partition table. The Hub web
flasher erases saved settings and Bluetooth bonds.

The 4 MB layout booted on a touch board with existing settings preserved.
Encrypted reconnection, full and partial refresh, and touch operation were
verified. First boot after a full erase and OTA rollback remain unverified.

## Pages and controls

The usage-page ring is Overview -> first provider -> second provider -> Overview.
Like the AMOLED 2.16 target, touch tabs and swipes navigate usage pages, a long
press opens Settings, and PWR toggles the clock while remembering the previous page.
The renderer and FT6336 driver are specific to this 200 x 200 e-paper panel.
The two providers follow the Bridge's display-pair setting (Codex/Claude by default,
with Gemini supported). Missing windows show `--`; offline windows retain their
cached percentages and hide reset countdowns.

- BOOT click: next page. Hold 800 ms: enter/leave Settings.
- PWR click: toggle Clock and return to the previous usage page; in Settings, select the next row.
- Settings: BOOT changes the selected refresh interval or rotation and saves to NVS.
  A failed save keeps the chosen values; BOOT retries the write.
- Touch variant: tap the three bottom tabs or swipe left/right to navigate. Tap
  an Overview provider card to open its detail page. Hold a stationary contact for
  800 ms to enter/leave Settings. Tap a settings row to change it; tap DONE to exit.
  Tap the clock to return to the previous page.
- Pairing: the six-digit passkey is shown on-screen; BOOT requests a new pairing
  ceremony by clearing stored bonds.
- OTA confirmation: BOOT confirms; hold BOOT denies. Touch variants also show
  CONFIRM / DENY buttons. Input is accepted only after
  the confirmation frame finishes refreshing. Navigation and software power-off
  are disabled while an update is active.
- Hold PWR 2.5 seconds outside pairing/OTA: wait for the refresh worker, put the
  panel to sleep and release the battery power latch. USB can keep the MCU supplied;
  it enters deep sleep and BOOT wakes it. Under battery power, use PWR to start it.
  A PWR key held at boot is ignored until release.

The clock shows hours/minutes, date, temperature and humidity. The RTC receives
local calendar time through the shared authenticated time-sync protocol. Battery
percentage is a linear estimate from voltage, not a fuel-gauge measurement; USB
power and charging state cannot be identified from that ADC signal.

Audio playback, SD storage, automatic orientation and scheduled deep-sleep/reconnect
are outside this port. BLE remains available during normal use.

## Power management

The target enables dynamic CPU frequency scaling (40 MHz idle, up to 160 MHz),
Bluetooth Modem-sleep and automatic Light-sleep with FreeRTOS tickless idle.
Bluetooth uses the main crystal, kept on during Light-sleep, without requiring
an external 32 kHz crystal on the ESP32-S3.

BOOT, PWR and the optional FT6336 INT wake the application task through GPIO
notifications. Each wake source is armed for the opposite sampled level so a held
input does not continuously wake the chip. Keys retain 10 ms debounce/hold sampling;
touch contacts and suppressed gestures retain 20 ms sampling until a clean release.
When idle, touch reports are read once per second as a fallback for missed INT
pulses. FT6336 trigger reporting (G_MODE=1) is written and read back at startup;
if that fails, touch retains 20 ms polling. The main loop waits at most 100 ms between
checks of BLE events and OTA state, excluding peripheral transaction time. Display
refresh timing is unchanged.

A USB host connection inhibits automatic Light-sleep through ESP-IDF's USB
Serial/JTAG power lock, preserving the programming/logging connection. Battery
current and endurance must therefore be measured without a USB data connection.
A power-only charger does not provide that USB host handshake and does not inhibit
Light-sleep. Supply enables, the battery latch, touch/display reset, shared I2C
and display SPI/BUSY pads retain their active GPIO configuration during sleep;
they must not follow ESP-IDF's automatic GPIO-isolation policy. Failure to retain
a required pin prevents startup.
The codec supply remains enabled to keep the shared I2C bus usable; the amplifier
stays muted. The display retains its partial-refresh baseline between updates.
On the development Touch board, a USB-connected boot confirmed power-management
initialization, FT6336 trigger-mode readback, encrypted BLE reconnection and display
refreshes. FT6336 configuration waits 300 ms after reset, as specified for FT6336G;
the earlier 100 ms delay did not pass G_MODE readback on that board.
An initial owner check reported normal operation, followed by charger-related gray
display and complete input loss. The affected image allowed sleep-time isolation
of the board's power-control and display pins. Explicit pin-state preservation is
covered by a host display-driver regression test. After flashing the fix and a
charger/battery transition retest request, the owner reported that the issue appeared
resolved. Extended charging cycles, idle/reconnection, battery current and endurance
remain unmeasured; host tests and builds do not establish battery life.

For hardware acceptance, disconnect USB, leave the device idle for at least a minute,
then exercise taps, swipes, long presses and both keys. Repeat while connecting and
disconnecting a power-only charger, including a display refresh. Check live Bridge
updates and reconnection after a longer idle period. Compare current/endurance
with the same battery, refresh interval and Bridge workload.

## Display and refresh

The UI uses a 5000-byte 200 x 200 monochrome framebuffer and the repository's
5 x 7 ASCII pixel font. Rotation is manually selectable at 0/90/180/270 degrees.

A dedicated task coalesces pending frames. Normal page changes reuse the
monochrome baseline and partial waveform. First display, rotation, failed-transfer
recovery and every 20 successful partial refreshes require a full refresh; pending
full-refresh requests survive replacement by newer frames. The worker compares
the next image against the last successfully displayed frame and sends only the
byte-aligned bounding rectangle to both RAM planes. Identical frames are skipped.

The partial LUT is prepared once after each full baseline and reused for subsequent
updates without another controller reset. After BUSY completes, both current and previous RAM planes are rewritten to the
displayed rectangle. Transfer failures and sleep invalidate the driver baseline.
Serial refresh messages report full/partial mode, rectangle dimensions and elapsed
time. On the development touch board, ordinary page changes measured about
0.60 seconds versus 1.94 seconds for a full refresh. An initial version that only
rewrote previous-image RAM left black tab-edge artifacts after repeated navigation;
rewriting both planes removed those artifacts in owner testing. These observations
do not establish long-term ghosting behavior.

Automatic updates default to 30 seconds (15/30/60/120 selectable). Navigation,
pairing, OTA and error changes bypass that interval. OTA progress is quantized to
5% and urgent redraws are limited to once per second; scene changes bypass that
limit. The clock's visible minute is checked after each RTC poll, independently of
the selected usage interval, including the 120-second setting. Refresh completion
still depends on the panel's BUSY signal.

## Hardware mapping

| Function | GPIO / interface |
| --- | --- |
| Display SCK / MOSI / CS / DC | 12 / 13 / 11 / 10 |
| Display RESET / BUSY | 9 / 8; BUSY high is active |
| Display power / codec power | 6 / 42; active low |
| Audio amplifier control | 46; held low |
| Battery power latch | 17; active high |
| BOOT / PWR | 0 / 18; active low |
| I2C SDA / SCL | 47 / 48 |
| RTC / SHTC3 address | 0x51 / 0x70 |
| Optional FT6336 / RESET / INT | I2C 0x38 / GPIO7 / GPIO21 |
| Battery ADC | GPIO4, ADC1 channel 3, 1:2 divider |

Pin mapping and vendor source provenance are recorded in [UPSTREAM.md](main/vendor/UPSTREAM.md).
Optional sensor/touch detection failures do not prevent BLE startup. Detection retries report reads after reset; FT6336 is
polled every 20 ms on the application task; GPIO21 is configured as an input.
I2C errors, multiple contacts and out-of-range coordinates cancel the gesture.
Touch coordinates use the inverse framebuffer rotation. Contacts spanning a
scene change or display transfer must be released before new input is accepted. Display and core initialization
failures prevent OTA boot confirmation; NVS initialization errors do not erase bonds.

The ES8311 shares SDA/SCL with the RTC, SHTC3 and FT6336. On the tested board,
turning its supply off held SDA low and made all three peripherals unavailable.
The codec supply therefore remains on while PA_CTRL is held low; no audio playback
is enabled. Both rails are switched off only during shutdown.

RTC uses the existing shared adapter and its 1000 ms transaction timeout without
a target-specific override. SHTC3 transactions retain their 20 ms bound. A failed
RTC transaction may still wait up to one second before retry backoff applies.
Failed peripheral reads retry after
2/4/8/16 seconds instead of blocking on every input-loop iteration. Successful
samples restore the normal polling interval. Transient failures retain the last
valid clock/environment/battery readings; a retained clock reading remains at
its last sampled time until a later RTC read succeeds. An RTC that was missing
at startup is initialized again when its retry becomes due.

## BLE and image identity

Advertising: `QF-WS-E154V2-` plus the final two Bluetooth MAC bytes.
Status target: `waveshare_epaper_154_v2`; OTA project: `ws_epaper_154_v2`.
The Bridge reuses its existing discovery, secure pairing and `usage.v1` protocol.

The 8 MB layout has two 3 MB OTA slots and rollback enabled. The Folder Push
transfer limit is 3 MB plus 512 bytes for the manifest. OTA reuses the shared
image identity/SHA-256 validation and physical-confirmation flow. No OTA power gate
is registered because the board cannot distinguish USB power from battery power.
The first image is marked valid only after a display refresh succeeds and BLE is ready.
If no first frame succeeds within 45 seconds of starting the application loop, the
firmware restarts; an OTA image still pending validation then rolls back through
the ESP-IDF bootloader. This failure path is covered by host scheduling tests,
not hardware fault injection.

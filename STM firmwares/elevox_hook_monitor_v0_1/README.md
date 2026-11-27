# Elevox SBox MkIV Hook Monitor v0.1 (2026-11-21)

Bench firmware. Not EN362 certified. Not for boxes on workers: the hotspot is open and nothing needs a login.

## Files
- `elevox_stm32_hook_monitor_v0_1/` - STM32F411: hook sensing, ranges, alarm, buzzer, button, battery LED, soft-off.
- `elevox_esp07s_hook_monitor_v0_1/` - ESP-07S: hotspot, web page, Wi-Fi, `/data`, `/trigger`, `/stop`, STM32 OTA, ESP OTA.
- `page.html` - the web page source. After editing it, run `python make_page_h.py` to rebuild `page.h`.

## Status
- Not compiled on the real cores yet. Both sketches pass a host syntax and type check (stand-in headers, -Wall -Wextra, 0 errors),
  and the range rule and capacitance fit pass host unit tests. Not run on hardware.

## Build and flash
1. ESP-07S (once, by cable J5): Arduino IDE, ESP8266 core 3.1.x, Generic ESP8266 Module, Flash 4MB (FS:2MB OTA:~1019KB),
   CPU 80 MHz, Reset method no dtr (aka ck), Erase Flash: All Flash Contents. Hold SW4, tap SW3, upload.
   Later updates: Update tab > ESP-07S.
2. STM32: STM32duino core, Generic STM32F4 series, BlackPill F411CE, U(S)ART support Enabled (generic Serial).
   Sketch > Export Compiled Binary. Flash the .bin by USB DFU (SW5 OFF) the first time, or from the Update tab (SW5 ON).
3. Join Wi-Fi `Elevox-XXXXXX` (open), open http://192.168.4.1.

## Wiring needed
- Button between TP11 (BUCKLE2, PB4) and TP13 (BUCKLE_GND). The board already has the 10k pull-up and 100 nF filter.

## Behaviour
- Button: hold 1 s = battery colour for 3 s (red < 20 %, yellow < 60 %, green >= 60 %). Hold 3 s = soft-off / on.
  Soft-off: STM32 in STOP mode, ESP Wi-Fi off (ESP CPU stays awake, so off-current is the ESP's, roughly 15-20 mA, not measured).
  The box starts ON when the battery is connected, and any reset while off starts it ON.
- Ranges (Alarm tab): Alarm rows win; else a Safe row match is quiet; else, if any Safe row exists, alarm.
  A hook fault (cannot measure) is an alarm (mode SENSOR). Alarm starts at once, clears after 1 s clean.
  Saving ranges erases a flash sector: hooks are not read for about 1-2 s.
- Backend: `/data` default is the legacy JSON the elevox-repo parser accepts. Hooks are pF with one decimal (672.6, 672.0), -1.0 on fault.
  b1-b3 are fixed true (parser requires them). If the STM32 stops talking for 1 s, `/data` reports -1 and SENSOR.
  `/trigger` sounds 10 s (MANUAL), `/stop` clears it; `/stop` cannot silence a HOOK or SENSOR alarm.
  Set this box's backend hook thresholds in pF, or the backend will pulse `/trigger` on its own.

## Must do on the bench
1. Calibrate `LN_K` (and `T_OFS_TICKS`) in the STM32 sketch: with known values the reading should match.
2. Check `hook_a/hook_b` noise and the 20 readings/s rate on the page.
3. Measure soft-off current.
4. Confirm the backend parses `/data` (poll it from the backend and check no "Incomplete device telemetry" errors).

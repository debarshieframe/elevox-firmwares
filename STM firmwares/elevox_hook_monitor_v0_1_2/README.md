# Elevox SBox MkIV Hook Monitor v0.1.3 (2026-11-27)

## v0.1.3 change: hosted website can read /data (ESP-07S only; STM32 stays v0.1.1)
- `/data` replies carry `Access-Control-Allow-Origin: *` and `Access-Control-Allow-Private-Network: true`, and
  `OPTIONS /data` answers Chrome's local-network preflight. A website on https (e.g. cPanel, elevox-repo branch
  `hosting`, HOSTING.md) open in Chrome/Edge on the same Wi-Fi can then read the box directly.
- Any web page open on this Wi-Fi can read `/data`, as anyone on the Wi-Fi already could. Nothing else changed.
- Compiled on ESP8266 core 3.1.2 (Generic ESP8266, 4MB FS:2MB). Not run on hardware yet.
  The folder keeps its v0_1_2 name; the previous sketch is saved next to it as `.ino.bak-v-before-hosting`.


Bench firmware. Not EN362 certified. Not for boxes on workers: the hotspot is open and nothing needs a login.

## v0.1.2 change: radio settings (ESP-07S only; STM32 stays v0.1.1, no need to reflash it)
- Connectivity tab > Radio: hotspot channel Auto (default) or any fixed channel 1 to 13 (dropdown), and 802.11b on/off
  (default on). Only 1, 6 and 11 do not overlap each other; Auto picks among those three.
- Auto: at power-up the ESP scans (about 2 s before the hotspot appears) and picks the least crowded of channels 1, 6, 11.
- While joined to a site Wi-Fi the radio must use the router's channel; the hotspot follows it. To improve that link,
  set the router's channel.
- 802.11b gives better receive sensitivity (range) at lower speed, which this box does not need. Some routers have
  802.11b switched off: if the box will not join a router, turn 802.11b off.
- Scan results now show each network's channel.

## v0.1.1 change: debug mode (nothing else changed from v0.1)
- Hooks tab > Debug switch (off at power-up). Shows the 5 per-circuit values under each hook reading (3.3k, 20k, 100k, 200k, 680k).
- Values are raw TIM2 ticks (1 tick = 10.4 ns at 96 MHz). Only processing: median of that circuit's 16 shots per reading.
  No offset correction, no unit conversion, no fit, no checks. 0 = that circuit timed out (no edge within 1 ms).
- CSV adds a_3k3..a_680k, b_3k3..b_680k when any recorded row had debug on (blank for rows recorded before it was on).
- The pF reading, alarm, /data and everything else are unchanged. Flash both sketches (link frame $W and command $D are new).

## Files
- `elevox_stm32_hook_monitor_v0_1_1/` - STM32F411: hook sensing, ranges, alarm, buzzer, button, battery LED, soft-off.
- `elevox_esp07s_hook_monitor_v0_1_2/` - ESP-07S: hotspot, web page, Wi-Fi, `/data`, `/trigger`, `/stop`, STM32 OTA, ESP OTA.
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
- Backend: `/data` default is the legacy JSON the elevox-repo parser accepts. Hooks are integers in 0.1 pF, -1 on fault.
  b1-b3 are fixed true (parser requires them). If the STM32 stops talking for 1 s, `/data` reports -1 and SENSOR.
  `/trigger` sounds 10 s (MANUAL), `/stop` clears it; `/stop` cannot silence a HOOK or SENSOR alarm.
  Set this box's backend hook thresholds in 0.1 pF units, or the backend will pulse `/trigger` on its own.

## Must do on the bench
1. Calibrate `LN_K` (and `T_OFS_TICKS`) in the STM32 sketch: with known values the reading should match.
2. Check `hook_a/hook_b` noise and the 20 readings/s rate on the page.
3. Measure soft-off current.
4. Confirm the backend parses `/data` (poll it from the backend and check no "Incomplete device telemetry" errors).

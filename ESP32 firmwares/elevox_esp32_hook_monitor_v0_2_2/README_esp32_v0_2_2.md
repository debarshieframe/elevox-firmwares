# Elevox ESP32 Harness Node A19, Hook Monitor v0.2.3-esp32 (2026-11-27)

## v0.2.3 change: hosted website can read /data
- `/data` replies carry `Access-Control-Allow-Origin: *` and `Access-Control-Allow-Private-Network: true`, and
  `OPTIONS /data` answers Chrome's local-network preflight. A website on https (e.g. cPanel, elevox-repo branch
  `hosting`, HOSTING.md) open in Chrome/Edge on the same Wi-Fi can then read the box directly.
- Any web page open on this Wi-Fi can read `/data`, as anyone on the Wi-Fi already could. Nothing else changed.
- Compiled on esp32 core 3.3.12 (ESP32 Dev Module): 79% of program space. Not run on hardware yet.
  The folder keeps its v0_2_2 name; the previous sketch is saved next to it as `.ino.bak-v-before-hosting`.


Bench firmware. Not EN362 certified. Not for boxes on workers: the hotspot is open and nothing needs a login.
Port of Hook Monitor v0.1.2 (STM32F411 + ESP-07S) to one ESP32-WROOM-32UE on the A19 board.

## Files
- `elevox_esp32_hook_monitor_v0_2_2/` - the sketch and `page_esp32_v0_2_2.h`.
- `page_esp32_v0_2_2.html` - web page source. After editing it, run `python make_page_h_esp32_v0_2_2.py` to rebuild the .h.

## v0.2.2 change (Ankit, 26 Nov): button
- OFF by default: connecting the cell, the RESET button (SW2) and a brownout all start OFF (deep sleep).
  Hold 3 s to switch ON. A software reset, OTA reboot, crash or watchdog can only happen while ON, so the box comes back ON.
- Battery colour on a single tap (30 ms to under 1 s, shown on release) instead of a 1 s hold. A 1-3 s press does nothing.

## v0.2.1 change (checked against the real v0.1.2 / v0.1.1 sources)
- `/data` raw1/raw2 are integers again, as in v0.1.2: touch counts x10 (264 = 26.4 counts), -1 before the first frame.
  v0.2 had sent decimals (26.4), which the backend parser (int required) would reject.
- A radio change keeps the site Wi-Fi link (v0.2 restarted the whole radio). Auto scan runs once per power-up and when Auto is saved.
- `/s` sends 25 samples per reply in debug, 40 otherwise, as v0.1.2.
- Kept on purpose, not in v0.1.2: the `ms` timestamp per sample and the `ms` CSV column (it came from the v0.1 sketch you uploaded).

## Status
- Not compiled on the real ESP32 core. Passes a host syntax and type check against stand-in headers (-Wall -Wextra, 0 warnings).
- Touch frame maths and the alarm rule pass host unit tests (incl. millis() wrap). Page tested in headless Chrome
  against a fake backend at 390 px width: values, debug stats, split graphs, CSV, ranges, update tab, no script errors.
- Not run on hardware.

## Build and flash
1. Arduino IDE, esp32 by Espressif 3.0.x, board "ESP32 Dev Module", CPU 240 MHz,
   Partition Scheme "Default 4MB with spiffs (1.2MB APP/1.5MB SPIFFS)".
2. **Once per board, before a hook is connected:** `espefuse.py --port COMx set_flash_voltage 3.3V`.
   GPIO12 (Hook A) is a strapping pin; without the eFuse a touched hook at reset selects 1.8 V flash and the board will not boot. The burn is permanent.
3. First flash over J2: hold BOOT (SW3), tap RESET (SW2), release BOOT, upload. Power from VO, leave J2.1 unconnected.
   Later: Update tab, sketch `.bin` (not the merged one).
4. Join `Elevox-XXXXXX` (open), open http://192.168.4.1.

## What changed from v0.1.2
- Removed: STM32, UART link, STM32 OTA flasher, RC sensing and its fit (LN_K, T_OFS_TICKS), STM32 serial print.
- Hooks: ESP32 touch, A = GPIO12 (T5), B = GPIO14 (T6). Frame = 40 reads per hook, random 4-7 ms gaps
  (about 220 ms, about 4.5 frames/s). Value = mean of sorted samples 10..25, so upward mains spikes drop out.
- **Units are raw touch counts, one decimal. Lower = more contact.** 15 Oct bench box: free 26-27, partner touched about 16,
  body 10-14, hand 7-9, grounded metal 0. Ranges saved in pF are meaningless: re-enter them in counts.
- **Touch cannot detect a cut wire; it reads like a free hook.** Give Safe rows only to contact states so a free hook or cut wire alarms.
  SENSOR mode now only means "no hook frame yet" (first ~220 ms after power-on, silent).
- Debug switch: per frame, min / p25 / median / p75 / max of the 40 raw reads for each hook (no other processing).
  CSV: `ms,hook_a,hook_b` plus `a_min..a_max,b_min..b_max` when any row had debug on. `ms` = ESP32 millis() at frame start.
- Ranges and alarm settings in NVS: saving takes milliseconds, hooks keep running (was a 1-2 s blackout).
- Loop watchdog 8 s. OTA handler feeds it per chunk; hooks and buzzer stop during an upload.

## Power button (SW1, GPIO35, LOW = pressed)
- Cell connected: OFF (deep sleep). Hold 3 s = ON: two beeps, battery colour 2 s (real hold about 3.3 s including wake-up).
  A shorter press goes straight back to sleep.
- While ON: single tap = battery colour 3 s (red < 20 %, yellow < 60 %, green >= 60 %). Hold 3 s = OFF.
- OFF is always allowed, also while alarming (Ankit, 26 Nov): red LED + long beep, Wi-Fi off, outputs latched off, deep sleep.
- Resets: power-on, RESET button, brownout -> OFF. Software, OTA, panic, watchdog -> ON (the box was running).
- OFF current estimate from the A19 notes: about 90 uA (not measured). Backend sees an OFF box as offline.

## Not used on A19 in this version
- Buckles GPIO13/16/27: not read, b1-b3 fixed true. ADXL345: untouched (powers up in standby).
- MQ-2: GAS_EN (GPIO17) held LOW, heater off.

## Backend (/data)
- Same fields, names and integer format as v0.1.2. raw1/raw2 = touch counts x10 (264 = 26.4 counts), -1 only before the first frame.
- Polarity is free = high, like the old RC v7 cycles, so the legacy rule "both >= threshold -> /trigger" points the right way.
  Set this box's backend threshold in counts x10, between free (about 260) and contact. Not checked against the backend.

## Must do on the bench
1. Burn the GPIO12 eFuse (above) before connecting hooks.
2. Compile on the real core and report any errors.
3. Record free / hand / body / gnd metal / non-gnd with debug on, with the ESD clamps fitted, then set ranges.
4. Measure OFF current. Check that a 3 s hold wakes the box and a short press does not.
5. Low cell: a brownout now drops the box to OFF (no restart loop). A worker must switch it back ON.
6. Saving Auto channel on the Radio card rescans: about 2 s with no hook reading.

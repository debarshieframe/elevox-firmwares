# Elevox ESP32 Harness Node A19, Hook Monitor v0.2-esp32 (2026-11-26)

Bench firmware. Not EN362 certified. Not for boxes on workers: the hotspot is open and nothing needs a login.
Port of Hook Monitor v0.1.2 (STM32F411 + ESP-07S) to one ESP32-WROOM-32UE on the A19 board.

## Files
- `elevox_esp32_hook_monitor_v0_2/` - the sketch and `page_esp32_v0_2.h`.
- `page_esp32_v0_2.html` - web page source. After editing it, run `python make_page_h_esp32_v0_2.py` to rebuild the .h.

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
- Cell connected: starts ON, two beeps, battery colour 2 s. Any reset except a deep-sleep wake starts ON.
- While ON: hold 1 s = battery colour 3 s (red < 20 %, yellow < 60 %, green >= 60 %). Hold 3 s = OFF.
- OFF is always allowed, also while alarming (Ankit, 26 Nov): red LED + long beep, Wi-Fi off, outputs latched off, deep sleep.
- While OFF: hold 3 s = ON (real hold about 3.3 s including wake-up). A shorter press goes straight back to sleep.
- OFF current estimate from the A19 notes: about 90 uA (not measured). Backend sees an OFF box as offline.

## Not used on A19 in this version
- Buckles GPIO13/16/27: not read, b1-b3 fixed true. ADXL345: untouched (powers up in standby).
- MQ-2: GAS_EN (GPIO17) held LOW, heater off.

## Backend (/data)
- Same fields and names as v0.1.2. raw1/raw2 = touch counts with one decimal (26.4), -1.0 only before the first frame.
- Polarity is free = high, like the old RC v7 cycles, so the legacy rule "both >= threshold -> /trigger" points the right way.
  Set this box's backend threshold in counts, between free (about 26) and contact. Not checked against the backend.

## Must do on the bench
1. Burn the GPIO12 eFuse (above) before connecting hooks.
2. Compile on the real core and report any errors.
3. Record free / hand / body / gnd metal / non-gnd with debug on, with the ESD clamps fitted, then set ranges.
4. Measure OFF current. Check that a 3 s hold wakes the box and a short press does not.
5. Low cell: a brownout reset restarts ON; at a very low cell this can loop. Watch for it.
6. Selecting Auto channel on the Radio card rescans: about 2 s with no hook reading.

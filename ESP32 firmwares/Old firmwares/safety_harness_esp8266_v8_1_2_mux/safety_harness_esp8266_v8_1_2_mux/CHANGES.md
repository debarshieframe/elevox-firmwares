# v8.1.2-mux changes (from v8.1.1-mux)

Build: ESP8266 core 3.1.2, esp8266:esp8266:nodemcuv2:xtal=80,eesz=4M2M. Compiles clean with -Wall for SBOX_BENCH_MODE 0 and 1.
Not yet flashed on hardware. Expected values are calculated until TESTING.md is run.

## Hardware (bench NodeMCU)
Lanyard circuit is the earlier "resistor parallel to capacitor to board GND" form, with new values.
1. Input 1: 10 kOhm || 200 pF to GND. Input 2: 22 kOhm || 200 pF. Input 3: 47 kOhm || 200 pF. Input 4: 220 kOhm || 200 pF.
2. No 1 kOhm series resistors, no 100k / 22k supervised loop parts (v8.1.1).
3. No pull-up on COM (pin 3). No wire to A0.
4. 4051: 3 COM -> D1, 11 A -> D2, 10 B -> D3, 6 / 7 / 8 / 9 -> GND, 16 -> 3V3, 22 nF pin 16 to pin 8. X pins 13 / 14 / 15 / 12 -> inputs 1..4.
5. 74HC4051 recommended. CD4051 works at 3.3 V only marginally; per-input baselines absorb its switch resistance.

## Firmware
- mux_lanyard.h (rewritten)
  - Fixed limits {shortMax, hookedMax, openMin} removed. Each input now has its own free baseline; HOOKED = value at least SBOX_LANYARD_DROP_PCT (30) percent below it, held for 20 scans (1 s). Anything else is shown on the first scan.
  - Expected value per input calculated from its resistor: 0.93 x R x (cap + stray) x 80 MHz -> 174 / 384 / 821 / 3846 cycles.
  - Timeout 100 us -> 150 us (12000 cycles), so the 220 kOhm input (about 48 us) has 3x margin. Timeout = FAULT_OPEN.
  - New state NO_BASELINE (never counts as hooked). FAULT_SHORT only when SBOX_LANYARD_SHORT_IS_FAULT is 1 (default 0: input tied to GND reads HOOKED).
  - Baseline capture: mean of the last 8 scans; skipped if open, spread over 10 %, or outside 0.5x - 1.6x of the calculated value.
  - Baselines stored in EEPROM at offset 1792 (magic + 4 values + checksum, 24 bytes). No existing record is moved.
  - Bench mode only: the calculated value stands in for a missing baseline, so the states can be watched before capture.
  - Unchanged: sampling sequence, median of 5, select read-back (FAULT_SELECT), 80 MHz guard, pins.
- lanyard_page.h (new): live page at /mux with value, fall time, baseline, change, "reads as" resistance, state, capture / clear buttons.
- .ino
  - version v8.1.2-mux.
  - GET /lanyard: per input adds r_ohm, expected, baseline, baseline_source, delta_pct, hooked_max, reads_as_ohm. Top level adds cap_pf, stray_pf, drop_pct, timeout_cycles, required_hooked. all_hooked now always means all four inputs. "supervised" and "short_max" removed.
  - POST /lanyard-baseline?action=capture|clear. GET /mux.
  - Serial line prints value, baseline and change per input.
- config.h / config.local.h.example: SBOX_LANYARD_SUPERVISED removed. New: SBOX_LANYARD_R0_OHM..R3_OHM, SBOX_LANYARD_CAP_PF, SBOX_LANYARD_STRAY_PF, SBOX_LANYARD_DROP_PCT, SBOX_LANYARD_SHORT_IS_FAULT.
- TESTING.md: rewritten.

## Verified here
- Classifier, tracker, baseline capture and EEPROM record: host unit tests.
- Whole firmware in the ESP8266 host emulator with injected values: NO_BASELINE before capture, capture, HOOKED after 1 s on a 49 % drop, immediate UNHOOKED, FAULT_OPEN on timeout, a rise stays UNHOOKED, baselines survive restart, clear, bench estimates, /mux, /, /data.
- Not verified: real pin timing and every expected value (needs the board).

## Open (Ankit's decision)
- HOOKED rule (30 % drop) and LANYARD_REQUIRED_MASK (0x0F = all four).
- A drop appears only when the hook gets a resistive path to board GND. On a floating board, contact with unearthed metal adds capacitance and raises the value (seen in the v7 captures), which reads UNHOOKED.

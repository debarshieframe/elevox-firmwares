# Testing the lanyard inputs (v8.1.2-mux)

Circuit: one resistor in parallel with one 200 pF capacitor from each lanyard input to board GND, read through the 4051 on D1.
Tools: multimeter, 2-3 jumper wires, one spare 22 kOhm resistor, USB serial (115200 baud) or a phone/PC on the open "SBox-xxxxxx" hotspot.
Live page: http://192.168.4.1/mux   Raw JSON: http://192.168.4.1/lanyard

## 0. Power-off checks
1. 4051 pins: 3 COM -> D1 (GPIO5), 11 A -> D2 (GPIO4), 10 B -> D3 (GPIO0), 9 / 6 / 7 / 8 -> GND, 16 -> 3V3. 22 nF ("223") from pin 16 to pin 8 at the chip.
2. Inputs: pin 13 -> input 1, pin 14 -> input 2, pin 15 -> input 3, pin 12 -> input 4.
3. From each input to board GND: resistor and 200 pF side by side. Input 1 = 10 kOhm, input 2 = 22 kOhm, input 3 = 47 kOhm, input 4 = 220 kOhm.
4. REMOVE the parts used by the mux-test firmware: the 22 kOhm pull-up from 3V3 to pin 3, and the wire from pin 3 to A0. With the pull-up fitted the values are wrong (10k and 22k inputs never fall). A0 is the battery input in this firmware.
5. Multimeter, power off, each input to GND: 10k / 22k / 47k / 220k. Pin 3 to each X pin: open circuit (the switch is off without power).
6. Recommended, not required: 1 kOhm in series between D1 and pin 3. It limits the pin current when an input is tied straight to GND (tests C and F). It lowers the 10 kOhm value by about 10 %; capture the baseline with it fitted.
7. A different resistor order is fine: set SBOX_LANYARD_R0_OHM .. R3_OHM in config.h to match.

## 1. Flash in bench mode
Set `#define SBOX_BENCH_MODE 1` in config.h (or config.local.h). Build: ESP8266 core 3.1.2, NodeMCU 1.0, CPU 80 MHz (the build stops with an error at 160 MHz).
Serial at 115200, one line every 250 ms:
`[LANYARD] seq=.. frame=..ms ch0=STATE(value,base B,+D%) ch1=.. ch2=.. ch3=..`
Buzzer stays quiet for hooks in bench mode. value = CPU cycles at 80 MHz (80 cycles = 1 us). Values move in steps of about 20 cycles.

## 2. Expected values (CALCULATED, not measured)
value = 0.93 x R x (200 pF + 35 pF stray) x 80 MHz

| Input | Channel | Resistor | Expected value | Fall time | Accept on first power-up |
|-------|---------|----------|----------------|-----------|--------------------------|
| 1 | ch0 | 10 kOhm  | 174  | 2.2 us | 90 - 280 |
| 2 | ch1 | 22 kOhm  | 384  | 4.8 us | 190 - 610 |
| 3 | ch2 | 47 kOhm  | 821  | 10 us  | 410 - 1310 |
| 4 | ch3 | 220 kOhm | 3846 | 48 us  | 1920 - 6150 |

No fall within 150 us = 12000 = TIMEOUT = FAULT_OPEN.
With a CD4051 at 3.3 V the 10 kOhm input can read low (the switch resistance takes part of the charge). That is fine: the baseline is per input.

## 3. Tests (write value min/max over ~20 lines for each)

| # | Setup | Expect |
|---|-------|--------|
| A | Everything fitted, nothing touching the inputs | four different steady values near the table, all UNHOOKED |
| B | Pull the resistor of input 1 out. Repeat for 2, 3, 4 | only that channel shows TIMEOUT / FAULT_OPEN (proves channel order and select lines) |
| C | Jumper input 1 to board GND. Repeat for each | value at the floor (about 20-40), HOOKED after ~1 s; back to UNHOOKED at once when removed |
| D | Hold the spare 22 kOhm across the 47 kOhm of input 3 | "reads as" about 15 kOhm, value about 260, HOOKED after ~1 s (checks the value follows resistance) |
| E | Touch an input wire / hook with a finger, board NOT earthed | note the change. Earlier captures on this board showed touch RAISING the value. A rise never reads HOOKED |
| F | Hook on metal that has a wire back to board GND | value drops, HOOKED after ~1 s. Note the value |
| G | Hook on metal with NO wire back to board GND | note the change. If the value does not drop 30 %, this circuit cannot see that anchorage |
| H | Hold the GPIO0 (FLASH) button for 2 s while running | ch2/ch3 show FAULT_SELECT, never another channel's value |
| I | Repeat A and F on battery and on USB | small shift only |

All four inputs TIMEOUT in test A = the mux is not connecting D1 to the inputs. Check pin 6 (INH), 7, 8, 9 to GND, pin 16 to 3V3, chip orientation, both breadboard GND rails joined. Then jumper D1 straight to input 2 (bypassing the chip): ch1's slot should show about 384 on every scan that selects it; if it does, the chip or its wiring is the fault.

## 4. Capture the baseline
1. All four hooks hanging free and still, in the position they hang on the harness.
2. Open http://192.168.4.1/mux, press CAPTURE BASELINE. Or: `curl -X POST "http://192.168.4.1/lanyard-baseline?action=capture"`.
3. The page lists which inputs were captured. An input is skipped when it is open, when its last 8 scans differ by more than 10 %, or when it is outside 0.5x - 1.6x of the calculated value (wrong resistor, wrong order).
4. Baselines are stored in EEPROM and survive power-off. CLEAR BASELINE removes them.
5. HOOKED limit for each input = baseline x 0.70 (SBOX_LANYARD_DROP_PCT 30). Shown as hooked_max in /lanyard.

Pass criteria per input, over 100+ samples: free value spread within 10 %; hooked value (test F) at least 30 % below the lowest free value, with margin. If test F gives a smaller drop, do not lower SBOX_LANYARD_DROP_PCT below the free spread; change the circuit.

## 5. Before real use
1. Set SBOX_BENCH_MODE back to 0 and flash.
2. With it 0: LANYARD_REQUIRED_MASK 0x0F means all four inputs must be HOOKED or the hook alarm sounds. An input with no captured baseline shows NO_BASELINE and counts as not hooked. The calculated value is never used in place of a baseline.
3. Repeat test C and F with the buzzer on: remove the hook -> HOOK alarm on the next scan; pull a resistor -> SENSOR alarm.
4. Not yet tested on hardware: every number in section 2 and the 30 % rule. This is life-safety equipment; do not rely on HOOKED until tests F and G are done on the real hooks and anchor points. No part of this circuit may be attached to the hook body in a way that affects its EN362 certification.

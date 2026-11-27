# v8.0.1-esp32 (14 Oct 2026)

Port of safety_harness_esp8266_v8_0_1 to ESP32-WROOM-32U. Sensing logic, classifier, alarms, dashboard, endpoints and EEPROM layout are unchanged.

Build: Arduino IDE, board "ESP32 Dev Module", arduino-esp32 core 3.0.x, CPU 240 MHz.
Compiled against core 3.0.7 with all warnings on: 0 sketch warnings, 1,120,009 bytes (85 % of the default 1.3 MB app partition), 54 KB RAM. Not flashed or bench tested.

## Pin map (config.h, override in config.local.h)
| Function | ESP8266 v8.0.1 | ESP32 v8.0.1-esp32 |
|---|---|---|
| Hook A (lanyard 1) | GPIO5 | GPIO12 |
| Hook B (lanyard 2) | GPIO4 | GPIO14 |
| Buckle 1 / 2 / 3 | 13 / 16 / 14 | 13 / 16 / 27 |
| LED | 12 | 2 |
| Buzzer | 15 | 25 |
| Battery | A0 (x7.276) | GPIO34, divider ratio BATT_DIVIDER (default 2.0) |

## Code changes
- hook_sensing.h: GPIO via direct registers (GPIO_IN / OUT_W1TS / ENABLE_W1TS). pinMode() on ESP32 takes microseconds, longer than a shorted-hook reading. Cycle counts are divided by CPU MHz / 80, so every reading stays in the ESP8266 80 MHz units the ranges, classifier and dashboard use. Mutual read uses a portENTER_CRITICAL section (about 150 us max) instead of noInterrupts().
- Buzzer: LEDC PWM (10-bit) instead of analogWriteRange/Freq; full volume uses plain GPIO.
- Battery: analogReadMilliVolts x16 on an ADC1 pin.
- Chip ID: last 3 bytes of the station MAC (same scheme as ESP8266 getChipId), so hotspot SBox-xxxxxx and sbox-xxxxxx.local keep their format.
- WebServer / HTTPUpdateServer / ESPmDNS; MDNS.update() removed (not needed on ESP32); setSleep(false).
- /diagnostics: max_free_block = getMaxAllocHeap, fragmentation computed, reset reason from esp_reset_reason().
- All buckles INPUT_PULLUP (ESP32 GPIO16 has an internal pull-up).
- Firmware string v8.0.1-esp32 in /data, /diagnostics and the page title.

## Hardware checks before power-up
1. GPIO12 is a strapping pin. It must be LOW at reset or the WROOM-32U picks 1.8 V flash and will not boot. A pull-down (the 100k bleed) is fine; any pull-up or charged hook node at boot is not.
2. Battery divider: the old A0 divider was sized for the ESP8266. On GPIO34 keep the pin under about 3.1 V (100k/100k for a 1-cell Li-ion) and set BATT_DIVIDER.
3. Recalibrate: readings are in the same units but ESP32 pad capacitance, leakage and input thresholds differ. Re-capture baseline, relearn free baseline and re-check hook ranges before trusting any state.

# Mux test firmware: handoff context (as of 2026-10-03)

## Goal
Lightweight ESP8266 (NodeMCU 1.0) bench firmware to test a 4051 multiplexer used for harness lanyard sensing.
Four lanyard inputs; the firmware must show each channel's value live, independently, and detect when an input
touches EARTH (earthing, not the board's GND). Only OTA is kept from the main Elevox firmware.

## Files
- Sketch folder: `mux_test_esp8266/` — `mux_test_esp8266.ino`, `api.cpp`, `index.html`, `index_html.cpp`/`.h`, `mux_app.h`, `tools/embed_html.py`
- After editing `index.html`: `python tools/embed_html.py` then compile
- **v1.16 pins:** A=D2/GPIO4 (4051.11), B=D3/GPIO0 (4051.10), COM=D1/GPIO5 (4051.3); **no A0**. 22 nF 3V3–GND. RISE default. Inputs: X0 10k, X1 22k, X2 47k, X3 220k (each ‖ 200 pF).

### Page not loading (v1.14 — simplified SoftAP)
v1.14 removed captive DNS, mDNS and boot-time ArduinoOTA (they fight SoftAP). Flow:

1. Flash **mux-test-v1.14**, open Serial **115200**.
2. Confirm banner `mux-test-v1.14` and `[NET] softAP OK ... ip=192.168.4.1`.
3. Join `SBox-MuxTest-…`, **turn off mobile data**.
4. Open **`http://192.168.4.1/`** — expect a small **“SoftAP web server is alive”** proof page.
5. Then **`http://192.168.4.1/app`** — full live mux UI.
6. Serial should show `[HTTP] GET / ...` when you load the page. If `clients=0` in `[NET]`, you are not on the ESP Wi‑Fi.
7. After editing `index.html`: `python tools/embed_html.py` then upload.
- Sketch (legacy path): `C:\Users\LENOVO\Desktop\Elevox\mux_test_esp8266\mux_test_esp8266.ino`
- Binary: `C:\Users\LENOVO\Desktop\Elevox\mux_test_esp8266\build\mux_test_esp8266.ino.bin`
- Original main firmware (reference only):
  `C:\Users\LENOVO\Downloads\files (1)\safety_harness_esp8266_v8_1_0_mux\safety_harness_esp8266_v8_1_0_mux\`
- Session logs the user recorded: `C:\Users\LENOVO\Downloads\mux_session_*.csv`
- Build command (ESP8266 core 3.1.2, arduino-cli bundled with Arduino IDE):
  `"/c/Program Files/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe" compile --fqbn esp8266:esp8266:nodemcuv2:xtal=80,eesz=4M2M --warnings default . --output-dir build`

## Current firmware: mux-test-v1.10 (compiles clean with -Wall; web server, redirects and DNS tested in the ESP8266 host emulator; v1.9 ran on hardware, v1.10 not yet)
- v1.10 changes (2026-10-03): select line B moved from D3/GPIO0 (boot pin) to D5/GPIO14; captive portal (wildcard DNS +
  302 redirect, so any address opens the page and phones/Windows offer to open it); boot banner and a `[NET]` status
  line every 5 s on serial (115200); on-board LED heartbeat (slow = running, fast = client joined); fixed AP address
  192.168.4.1, channel 1, 3 start attempts; ADC gap 2 ms -> 4 ms; no sampling in the first 1.5 s after boot.
- Reported before v1.10: page would not open and serial was silent on two boards after the mux circuit was rebuilt;
  v1.9 had run on the first board earlier the same day. Cause not confirmed. GPIO0 held LOW at power-up by the mux
  wiring would produce exactly this, which is why B was moved.
- Hotspot `SBox-MuxTest-<chipid>` (open), page at http://192.168.4.1/, OTA via `/update` and Arduino OTA.
- Endpoints: `GET /data?ev=N`, `POST /settings`, `POST /baseline?action=capture|clear`.
- Default mode is now **ADC** (8 samples, 40 ms frame, pull-up 22000, mux switch 470). RISE and FALL are unchanged
  but are not usable while the v1.9 resistors are fitted.
- ADC maths (in the page script): `V = counts / 1023 x 3.2 V`, `Rg = pull x V / (3.3 - V)`,
  `R = 1 / (1/Rg - 1/320k) - mux switch`. 320k = NodeMCU A0 divider (220k + 100k), which also loads COM.
  Constants in the sketch: `A0_LOAD_OHM`, `ADC_FULL_SCALE_MV`, `SUPPLY_MV`, `ADC_SETTLE_US` (200 us after a switch).
- ADC tags: `ID 220 kOhm / 47.0 kOhm / 22.0 kOhm / 10.0 kOhm` (nearest ID on a ratio scale, within 2.3x),
  `OPEN - NO RESISTOR` (> 500k), `EARTHED / SHORT TO GND` (< 3k), `UNKNOWN R` otherwise.
- `/data` cfg now also carries `load`, `fs`, `vcc`. CSV settings line adds `a0_load_ohm`, `adc_full_scale_mv`.
- D1 is a floating input in ADC mode, so the D1-COM wire may stay connected.
- Other page features unchanged: 4 cards, 20 s chart, channel lock, D2/D3 read-back, session log with CSV.

## Hardware (v1.9 bench circuit, 2026-10-03)
- 4051 pin 16 -> 3V3; pins 6 (INH), 7 (VEE), 8 (GND), 9 (C) -> board GND; pin 3 (COM) -> A0 (and D1, optional);
  pin 11 (A) -> D2/GPIO4; pin 10 (B) -> D5/GPIO14 (was D3 before v1.10); inputs 1-4 -> pins 13 (X0), 14 (X1), 15 (X2), 12 (X3).
- 22 kOhm pull-up 3V3 -> COM. 22 nF (223) across pins 16 and 8.
- Each input: resistor || 200 pF to board GND. ch0 220k, ch1 47k, ch2 22k, ch3 10k.
- User's chip is a CD4051 (switch resistance ~470 ohm est., drifts at 3.3 V); 74HC4051 recommended.
- Expected (calculated, not measured): ch0 2.82 V / 903, ch1 2.15 V / 689, ch2 1.61 V / 515, ch3 1.04 V / 333;
  input tied to board GND 0.07 V / 22; no resistor 3.09 V / 987. Slowest settle ~20 us (ch0).

## Measured results (RISE mode, before the R||C parts were added)
- Free value ~198-238 cycles; readings move in 20-cycle steps (GPIO read time; cannot be made finer).
- Earth on one input: that channel +90-100% (about 410-580 cycles); every other channel +~37% (shared board
  shift). A 60% contact limit separates them; replay on recordings never flagged an untouched channel.

## Where things stand
- Decision path so far: the 470/330/220/120 ohm set could not be told apart through a CD4051 (switch resistance is
  the same size), and RISE mode cannot work with low resistors to GND. Values were raised to 22k pull-up with
  220k/47k/22k/10k so each channel has its own ADC level (>= 174 counts apart, calculated).
- Still true: board GND floats, so a hook touching earth does NOT change the ADC reading. With board GND strapped
  to earth, a touched input reads ~22 counts (EARTHED / SHORT). The resistors identify the port, not the contact.
- Untested idea: time how long the reading takes to settle after a channel switch; an earth touch adds stray
  capacitance and should slow it by roughly 40-50%. Needs a bench test; the 200 pF caps dilute the effect.
- A0 is the battery-voltage input in the main Elevox firmware, and a bare ESP-12F ADC pin takes 1.0 V max, so this
  circuit cannot move to the Sbox PCB as it is.
- Next: flash v1.9, confirm the four counts, calibrate "Mux switch" (set 0, jumper an input to GND, enter the
  resistance shown), then test TOUCH with and without a GND-to-earth strap.

## User preferences seen in this chat
- Keep the firmware lightweight; no alarm-threshold feature, no guided-test page (both were removed on request).
- Wants real-time feedback, stable (non-fluctuating) values, all 4 channels visible at once, EMA as a toggle,
  float values, and a whole-session diagnostic log.

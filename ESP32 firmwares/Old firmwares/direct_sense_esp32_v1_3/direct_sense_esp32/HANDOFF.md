# Elevox direct-sense bench firmware for ESP32, v1.3 (no multiplexer, MPU6050 motion added)

Date: 2026-10-09 (v1.3 adds the MPU6050; v1.1/v1.2 2026-10-08; v1.0 2026-10-07). Replaces `mux_test_esp8266` v1.9. Sketch: `direct_sense_esp32/direct_sense_esp32.ino` (single file, page embedded).

## Status

| Item | State |
|---|---|
| v1.3 (v1.2 + MPU6050) compiles and links | Confirmed. arduino-esp32 core 3.0.7, `-Wall -Wextra`, no warnings, same hand-run build recipe as v1.0. App about 1.07 MB of the 1.31 MB default partition. This also covers the v1.1/v1.2 code. |
| v1.3 motion detection logic | Confirmed on simulated data only: the sketch's own `imuSample()` code run on a PC against 8 scenarios (still, walking, rash movement, knock, hop down a step, fall with 5 g arrest, long free fall with soft arrest, dropped device). Results in section 9. Not run with a real MPU6050. |
| v1.3 page | Confirmed in a headless browser against a simulated device: motion states, fall latch and clear, settings, CSV columns. |
| v1.1 channel equalising and v1.2 combined display | Written and syntax-checked on a PC only (C++ against stub headers, page script with node --check). NOT compiled against the arduino-esp32 core, NOT run on hardware. Compile it first. |
| Sketch compiles and links for "ESP32 Dev Module" | v1.0 only (not re-run for v1.1). Confirmed for v1.0. arduino-esp32 core 3.0.7, `-Wall -Wextra`, no warnings. Built with a hand-run copy of the core's build recipe because arduino-cli could not be installed in the build sandbox. App size about 1.03 MB of the 1.31 MB default partition. |
| Timing loops located in RAM | Confirmed from the linked ELF. |
| Dashboard page | Confirmed in a headless browser against a simulated device, 4 and 8 inputs, all three modes. |
| Runs on real hardware | Not tested. |
| Every circuit value and expected reading below | Calculated, not bench-measured. |
| Build on arduino-esp32 core 2.0.x | Written to be compatible, not checked. |

No prebuilt .bin is included: the first flash of a new ESP32 has to go over USB from the Arduino IDE anyway.

## 1. Flash

1. Arduino IDE, Boards Manager: install "esp32 by Espressif Systems" (3.0.x).
2. Board: **ESP32 Dev Module**. CPU Frequency: **240 MHz**. Partition Scheme: **Default 4MB with spiffs**. Leave the rest.
3. Open `direct_sense_esp32.ino`, upload over USB. Later updates: `/update` on the page, or the Arduino OTA network port.
4. Join Wi-Fi `SBox-Direct-<id>` (open network, bench use only), open `http://192.168.4.1/`.

The ESP32-WROOM-32U has no PCB antenna. Fit the U.FL antenna before powering it.

## 2. Wiring

| Input | GPIO | ID resistor (series, pin to hook wire) |
|---|---|---|
| CH0 | 32 | 4.7 k |
| CH1 | 33 | 10 k |
| CH2 | 25 | 22 k |
| CH3 | 26 | 47 k |

```
           3V3
            |
         [470k]                      same on all four inputs, 1 %
            |
  GPIO -----+-----[ ID resistor ]----- hook wire
            |
         [200 pF]                    C0G / NP0
            |
       board GND
```

Pins are set in one line of the sketch (`LANYARD_PINS`). Usable sense pins: 4, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33.
Not usable: 34, 35, 36, 39 (input only), 6 to 11 (flash), 0, 2, 5, 12, 15 (boot straps), 1, 3 (USB serial).
Up to 8 inputs: append pins to the list (for example 27, 14, 13, 4). The page follows the count.

## 3. Resistor values and why

Recommendation: **470 k pull-up on every input, ID resistors 4.7 k / 10 k / 22 k / 47 k, all 1 %, with the 200 pF C0G.**

- 470 k pull-up: rise time about 85 us, about 20,000 counts at 240 MHz. The timing loop advances about 15 counts per pass, so one step is under 0.1 % of the reading. The rise is slow enough that even the 47 k ID resistor does not hide a touch (it did with the short internal pull-up rise on the ESP8266, which is why 100 k and above showed nothing).
- ID resistors no lower than 4.7 k: limits current from a static discharge or a short on the hook wire into the pin.
- ID resistors no higher than 47 k: when a hook has a metal path back to board GND, the pin must drop clearly below the LOW level. With 47 k it sits at 0.30 V; two inputs in series (47 k + 22 k) at 0.42 V. With 220 k it would sit at 1.05 V, which is ambiguous. So drop the 220 k.
- Steps of about 2.1x between ID values give clearly separate FALL readings.

Trade-off to know: with the same 470 k on every input, the idle RISE values of the four channels will be nearly equal (the differences come only from part tolerance). The pin already tells which input it is, and the ID resistor shows in FALL mode. If stepped idle values are wanted as an ML feature, step the pull-ups instead (330 k / 470 k / 680 k / 1 M gives about 14,000 / 20,000 / 29,000 / 43,000) and keep the ID resistors as above. That is an option, not a decision.

Expected readings (CPU cycles, 240 per us). Assumes 225 pF on the pin, HIGH read at 55 % of 3.3 V, LOW read at 45 %. Real pins differ; expect about +/-15 %.

| Mode | Hook free | Hook touching |
|---|---|---|
| RISE external 470 k | about 20,300 (84 us) on every input | +41 pF: about +3,700 (+18 %) on every ID value. +5 pF: about +450 (+2.2 %). Metal return path: HELD LOW (stops at the timeout). |
| RISE internal (about 45 k) | about 1,940 (8 us) | +41 pF: about +350 at 4.7 k down to +320 at 47 k |
| FALL | never falls (stops at the timeout) | Return path through the ID resistor: 4.7 k about 200, 10 k about 440, 22 k about 970, 47 k about 2,140 |

FALL with two hooks on the same metal (idle inputs held LOW) reads the sum of the two ID resistors: 14.7 k about 640, 26.7 k about 1,190, 32 k about 1,430, 51.7 k about 2,370, 57 k about 2,630, 69 k about 3,240.

## 4. Modes

- **RISE external (default).** Pin driven LOW, released, timed until HIGH. Measures capacitance on the hook.
- **RISE internal.** Same with the ESP32's own pull-up. For use before the 470 k parts are fitted.
- **FALL.** Pin driven HIGH 50 us, released, timed until LOW. A free hook never falls. A hook with a metal path to board GND falls through its ID resistor, and the card shows the estimated resistance (R = time / (225 pF x 0.80)).
- **Idle inputs: held LOW or released.** Held LOW (default) keeps the inputs that are not being sampled at 0 V. It is also what lets two hooks on the same metal see each other.

Calibrating the FALL resistance figure: select FALL, tie the CH1 hook wire to board GND. The card should show about 10 k. If it shows X, set `FALL_K_PCT` in the sketch to 80 x X / 10 and reflash.

## 5. First bench run

1. All hooks free. Press RUN WIRING CHECK. The session log should show `OK, pull-up rise about 85 us` for each input.
2. CAPTURE BASELINE. All four cards should read FREE and STEADY.
3. Touch one hook to earth. Record the change on that card and on the other three.
4. Switch to FALL, repeat. Then clip two hooks to the same piece of metal.
5. DOWNLOAD CSV after each run.

Power the board from a power bank for these runs. From a PC or a mains charger, board GND is usually earthed, so a hook on earth becomes a direct return path (HELD LOW in RISE, a resistance in FALL). On a battery the same touch only adds capacitance. The product floats on a battery, so the power-bank result is the one that counts.

## 6. Open points and flags

- **Floating ground.** The project estimate for the battery-powered device is about 5 pF of return capacitance. On this circuit that is about +2 % (about 450 counts). The firmware can resolve that, but whether it is stable on a worn harness is unproven. The 200 pF capacitor steadies the reading and also dilutes the touch.
- **Bench firmware, not a safety function.** The tags on the page (FREE, CONTACT, HELD LOW, RETURN PATH) describe the electrical reading. They are not attached / detached decisions. Any production classifier must default to unsafe on NO READING, out-of-range values and disagreement between RISE and FALL, and be slow to declare safe.
- **EN362.** The hook wire must reach the hook without drilling, soldering or otherwise altering the certified connector.
- **Contact limit default (10 %) and free band (3 %)** are calculated starting points. Set them from the first CSVs.
- **Production parts (recommendation):** 1 % resistors, C0G capacitors, and a low-capacitance ESD diode at the lanyard connector. The diode adds a few pF to the idle value.
- **MCU choice.** This sketch targets the ESP32-WROOM-32U for the bench. It does not by itself settle the production MCU or the firmware-protection architecture.

## 7. Channel equalising (v1.1)

Request: every input channel should read the same value, whatever its resistor.

- **How.** CAPTURE BASELINE (all hooks free) now also sets one gain per channel. Each gain is ref / free reading, where ref is the mean free reading of the usable channels. After the capture every channel reads ref on a free hook, and the baseline equals ref. The card shows the gain next to the baseline; the CSV has a new last column `gain`.
- **Why a gain and not a hardware change.** In the two RISE modes the ID resistor is not what makes channels differ (it sits on the hook side and is tiny against the 470 k). The differences are part tolerance, pin and wiring capacitance, and in RISE internal the pin-to-pin pull-up spread. A gain removes all of them. The percent change from baseline is unchanged by a gain, so contact limits and the free band still mean the same.
- **Not applied in FALL.** There the channels differ because of the ID resistor, which is what FALL measures. Scaling would hide the resistance. A free hook in FALL already reads the same on every input (timeout). The capture in FALL stores baselines as before and sets all gains to 1.
- **Raw view.** CLEAR BASELINE, or changing mode, timeout, idle option, samples, frame time or filter, sets all gains back to 1.
- **Before the first capture** the channels read raw values and will differ by tolerance. The gains are not stored across a reboot: capture again after power-up, with all hooks free. A capture with a hook touching bakes that touch into the gain.
- **Timeout values stay recognisable.** A reading at the timeout is never scaled, and a scaled reading is held just below the timeout, so HELD LOW still shows correctly.
- **Log.** The session log gets `channels equalised to <ref> cycles, gains: ...` after each capture. The page drops its 2 s stability history at that moment, and the chart shows one step.
- To check on the bench: capture with all hooks free, then all four cards should show the same value to the digit. Then touch one hook and confirm the Δ is as before.

### 7a. Combined display (v1.2)

Request: all channels show the same value and fluctuate around it together, also when one input is earthed.

- **What it does.** In the two RISE modes every card shows one common value: the mean of the equalised readings of all channels that are not held LOW. All four big numbers, the µs figure, the chart and the `combined_cycles` CSV column use it. Earthing (or touching) one hook moves the common value a little (a +18 % touch on one of four inputs moves the mean about +4.5 %), and all four cards move together.
- **Nothing is lost per channel.** Each card keeps its own reading ("own reading"), tag (FREE, CONTACT, HELD LOW), Δ from baseline and stability, all computed from the channel's own value. The CSV `value_cycles` column is still the channel's own value.
- **Held-LOW channels** are left out of the mean, otherwise one earthed input at the timeout would drag all four to the ceiling. If every channel is held LOW the cards show HELD LOW.
- **Switch.** COMBINE ON / OFF button next to CLEAR BASELINE (page only, default ON, not stored in the device). Off shows each channel's own value.
- **Not applied in FALL**, for the same reason as the gains.
- **Trade-off.** With COMBINE on, the big number can no longer tell you which hook was touched: read the tag and the own reading for that. The firmware is unchanged apart from the version string; the combining is done in the page.

## 8. What changed from mux-test v1.9

Removed: 4051 select lines and read-back, channel lock, ADC mode on A0, pull-up and mux-switch settings.
Added: one GPIO per input, RISE external / RISE internal / FALL modes, idle-input option, wiring check, return-path resistance estimate, GPIO number on each card and in the CSV.
Kept: hotspot + page at 192.168.4.1, baseline and delta, stability, 20 s chart, median/mean, EMA toggle, session log with CSV, OTA.
Endpoints: `GET /data?ev=N`, `POST /settings`, `POST /baseline?action=capture|clear`, `POST /check`.

## 9. Motion sensing, MPU6050 (v1.3)

Request: add an MPU6050, accelerometer only, to detect a worker moving too fast or working rashly on the scaffolding, and a fall. Everything else unchanged.

### Wiring (GY-521 breakout)

| MPU6050 pin | ESP32 | Notes |
|---|---|---|
| VCC | 3V3 | The GY-521 accepts 3.3 V (its own regulator then passes about 3.2 V, inside the chip's range). Do not use 5 V/VIN unless your breakout is rated for it. |
| GND | GND | Same ground as the lanyard capacitors. |
| SCL | GPIO22 | I2C clock, 400 kHz. |
| SDA | GPIO21 | I2C data. |
| AD0 | GND | Address 0x68. (AD0 to 3V3 gives 0x69; then change `IMU_ADDR`.) |
| INT | not connected | The firmware polls the sensor FIFO. |
| XDA, XCL | not connected | Auxiliary I2C, unused. |

- The GY-521 already has 4.7 k pull-ups on SDA and SCL. A bare MPU6050 chip needs 4.7 k from SDA and from SCL to 3V3.
- Keep the I2C wires short (under about 20 cm) and away from the hook wires: the clock edges can couple into the lanyard inputs.
- GPIO21 and GPIO22 are now taken. Do not use them for lanyard inputs (the firmware logs a warning if a lanyard pin is 21 or 22).
- Mount the sensor rigidly to the box. A loose board rattles and reads as rapid change.

### How it reads

- Accelerometer only, +/-16 g range, 200 samples/s, 94 Hz low-pass. The gyro runs (it clocks the chip) but its data is not read.
- Samples go through the sensor's 1 KB FIFO and are read every 10 ms, at most 20 per read (about 0.7 ms of I2C time). So no sample is lost while the lanyard timing or the web page is busy. A FIFO overflow (more than 0.85 s without a read) is detected, logged and cleared.
- Everything is computed from |a| (the length of the acceleration vector), so the mounting direction does not matter. At rest |a| = 1.00 g.
- If the sensor stops answering the page shows NO SENSOR, the log says why, and the firmware retries every 2 s.

### What it detects (all limits set on the page, defaults below)

| State | Rule | Default |
|---|---|---|
| FREE FALL | |a| below the limit for the set time. Reported as soon as the time is reached. | below 0.40 g for 300 ms (about 44 cm of drop) |
| IMPACT | |a| above the limit. | above 3.0 g |
| FALL | An impact within 1.5 s after a free fall, or a free fall lasting twice the set time on its own (catches a soft arrest that stays under the impact limit). **Latched**: stays on, also across page reloads, until CLEAR FALL ALERT is pressed. | free fall 300 ms + impact 3 g, or free fall 600 ms |
| RAPID CHANGE | The acceleration vector changes faster than the limit (abrupt, jerky movement). Shown for 1 s; one count per burst. | above 50 g/s |
| RASH MOVEMENT | The movement (acceleration with gravity removed, averaged over about 1 s) stays above the limit for the set time. Ends below 80 % of the limit. | above 0.50 g rms for 2 s |
| ACTIVE / STILL | Movement above / below 0.10 g rms. | fixed |

Priority shown on the page: FALL, NO SENSOR, FREE FALL, IMPACT, RASH, RAPID, ACTIVE, STILL.

Simulated check (calculated input, real firmware code):

| Scenario | Result |
|---|---|
| Still | STILL |
| Walking (0.25 g at 2 Hz) | ACTIVE, about 0.18 g rms, no events |
| Hurried movement (0.9 g at 3 Hz) | RASH MOVEMENT after 2 s (0.72 g rms) |
| Knock (0.6 g step) | RAPID CHANGE (119 g/s) |
| Hop down a step (0.20 s free fall, 3.5 g landing) | IMPACT only, not FALL (free fall shorter than 300 ms) |
| Fall (0.60 s free fall, 5 g arrest, then swinging) | FREE FALL, then FALL latched |
| Long free fall 0.70 s, soft arrest 2.2 g | FALL latched from the free-fall length alone |
| Device dropped, tumbling (0.4 s, 8 g hit) | FALL latched |

### Page and CSV

- New MOTION box under the lanyard cards: state, |a| now / min / max, movement rms, largest change rate, x y z, event counts, sample rate, FIFO overflows, WHO_AM_I, a 20 s chart, the limits, APPLY MOTION and CLEAR FALL ALERT.
- Events go to the session log: FREE FALL, IMPACT, FALL DETECTED, RAPID CHANGE (at most one line per 2 s), RASH MOVEMENT start and end, sensor found / lost, FIFO overflow.
- CSV: seven columns appended at the end of every row (existing columns unchanged): `motion_state, accel_min_g, accel_max_g, movement_rms_g, change_max_gps, fall_alert, accel_samples`. The min, max and change are over the samples since the previous page update. A `# motion_rev` line records every limit change.
- New endpoint: `POST /motion` with `ff` (milli-g), `ffms`, `imp` (tenths of g), `jerk` (g/s), `rash` (hundredths of g), `rashms`, or `clear=1`. `/data` carries a new `imu` object.

### Flags

- **Not a certified fall detector.** The limits are starting points from typical figures, not from Elevox fall tests. Record real activity (walking, climbing, kneeling, hopping down) and drop tests with a dummy load on the bench, then set the limits from the CSV.
- **Fail-safe choices made:** free fall is reported the moment it reaches the limit; a long free fall alone latches FALL; a FALL is never cleared automatically; a lost sensor shows NO SENSOR rather than STILL; a FALL already latched stays on even if the sensor is lost afterwards.
- **Known trade-off:** a free fall shorter than the set time (300 ms, about 44 cm) followed by an impact counts as IMPACT, not FALL. This keeps hopping down a step from raising a fall alarm. Lower `ffms` if short falls must count.
- **Clone chips.** Many GY-521 boards carry a clone (WHO_AM_I not 0x68). The firmware runs with them but logs it; check the rest reading is 1.00 g.
- **Not added (possible next step):** "no movement after a fall" (suspension), which is a separate rescue-time alarm.

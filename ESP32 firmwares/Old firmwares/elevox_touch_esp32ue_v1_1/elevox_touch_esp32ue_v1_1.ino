// elevox_touch_esp32ue_v1.1
// v1.1 (from v1.0, after bench data: A free 1095 / grounded 715, B free 1110 / grounded 551):
//   - Each touch measurement lasts 20 ms instead of 5 ms (touchSetConfig, core 3.3 / IDF 5.5 driver):
//     exactly one 50 Hz mains cycle, so mains hum cancels inside the measurement. Counts are about 4x
//     larger; a calibration saved at another duration is rescaled on load and flagged for redoing.
//     For 60 Hz mains set TOUCH_DURATION_MS to 16.667.
//   - Each hook is read every 5 ms; a 100 ms frame (5 mains cycles) is a trimmed mean (middle half),
//     then a 3-frame median removes single spikes, then an EMA smooths (low / medium / high, page).
//   - The wire test (GROUNDED / LINKED) runs every 5 s instead of every 250 ms: it restarts the touch
//     hardware, which was a big part of the jitter. The disturbed reads are thrown away.
//   - Calibration captures and the baseline use the frame values, contact decisions use the smoothed value.
//   - Page: smoothed line bold, raw frames faint, per-hook panels that zoom in and out automatically.
//   - If this box has no saved calibration, it starts with the bench values above (recalibrate per box).
// ---- v1.0 notes ----
// Fresh, standalone firmware for the Elevox ESP32 Harness Node (schematic A19, ESP32-WROOM-32UE-N4).
// Board: "ESP32 Dev Module", arduino-esp32 core 3.x, CPU 240 MHz, flash 4 MB, partition "Default 4MB with spiffs".
//
// What it does
//   Power      Connecting the cell leaves the box OFF (deep sleep, about 90 uA).
//              Hold the power key 3 s -> ON: the LED blinks blue for 3 s, then goes dark.
//              Hold the power key 3 s while ON -> three quick red flashes, then OFF (deep sleep).
//              A software restart (OTA update, crash, watchdog) keeps it ON; power loss, a brownout
//              or the RESET key (EN) leave it OFF.
//   Battery    Short press (under 1 s) while ON lights the LED for 3 s:
//                below 20%  red          20-49%  yellow (red + green)          50% and up  green
//              Below 15% the LED blinks red by itself, without a press.
//              Percent from a generic NMC curve (DMEGC INR18650-26E), ~10 s smoothing, 2% hysteresis.
//   Touch      Hook electrodes on GPIO12 (T5) and GPIO14 (T6). touchRead() drops when a hook touches
//              ground, a hand or metal (v1.1: see the filter chain above). A hook is in CONTACT when its value falls more than the
//              threshold (default 20%) below its baseline. The baseline is taken in the first 3 s after ON
//              with the hooks free, and can be taken again from the page.
//   Calibrate  On the page: capture FREE (both hooks free), then GROUNDED for hook A and for hook B
//              (connect the hook to ground the way it will be in use). Each capture averages 2 s.
//              A calibrated hook shows a level: 0% = like FREE, 100% = like GROUNDED, and is in CONTACT
//              above CAL_ON_PCT (off again below CAL_OFF_PCT). Works whichever way the reading moves.
//              Saved in flash. A hook without calibration falls back to the baseline + threshold rule.
//              Calibrate with the same power source you will use (battery vs USB shifts every reading).
//   Crosstalk  The two hook wires are coupled (a cable with both cores, or hooks close together), so
//              grounding one hook also moves the other hook's reading. The GROUNDED A capture also
//              records what hook B read at that moment, and GROUNDED B records hook A. From the four
//              captures the box solves a 2x2 mixing matrix and turns the two readings back into
//              separate levels for A and B. "sep" is how separable the hooks are: 100% = no coupling,
//              0% = the hooks are effectively one electrode (they cannot be told apart).
//   DC test    Every 5 s (v1.1) each hook is checked with the internal pull-up: a hook wired to GND shows
//              GROUNDED, and hooks wired to each other show LINKED, independent of the touch counts.
//   Web        Open hotspot "Elevox-XXXXXX" (no password), page at http://192.168.4.1/ or
//              http://elevox-xxxxxx.local/ : live graph of both hooks, battery, Wi-Fi setup.
//              GET /data returns the readings as JSON.
//   OTA        Arduino IDE network port "elevox-xxxxxx", or upload a .bin at http://<box>/update.
//              No passwords anywhere: anyone in Wi-Fi range of the hotspot can open the page and flash it.
//   Serial     115200 baud: "bat", "cal <mV>" (meter reading at J1.1), "cal reset".
//
// Pins (A19): TOUCH 12/14, PWR_BTN 35 (R17 pull-up, LOW = pressed), LED_R/G/B 18/19/23 (common anode,
// LOW = lit), VBAT_SNS 34 (100k/100k), BUZ 25 and GAS_EN 17 held LOW (not used).
// GPIO12 is the flash-voltage strap: burn it once per board with  espefuse.py set_flash_voltage 3.3V
// so a hook held HIGH at reset can never stop the board booting.

#include <WiFi.h>
#include <WebServer.h>
#include <HTTPUpdateServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <Preferences.h>
#include "esp_sleep.h"
#include "esp_system.h"
#include "page.h"

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "Select board: ESP32 Dev Module (classic ESP32)."
#endif
#if ESP_ARDUINO_VERSION_MAJOR < 3
#error "This sketch needs arduino-esp32 core 3.x."
#endif

const char* FW_VERSION = "elevox-touch-esp32ue-v1.1";

// ---------- pins (schematic A19) ----------
const int TOUCH_A_PIN = 12, TOUCH_B_PIN = 14;
const int PWR_BTN_PIN = 35;
const int LED_R_PIN = 18, LED_G_PIN = 19, LED_B_PIN = 23;
const int BUZZER_PIN = 25, GAS_EN_PIN = 17;
const int BATT_PIN = 34;
const float BATT_DIVIDER = 2.0f;

// ---------- timing ----------
const uint32_t POWER_HOLD_MS = 3000;     // hold to switch ON or OFF
const uint32_t SHORT_PRESS_MS = 1000;    // shorter than this shows the battery
const uint32_t DEBOUNCE_MS = 30;
const uint32_t LED_SHOW_MS = 3000;       // battery colour after a press
const uint32_t ON_BLINK_MS = 3000;       // blue blink after switching ON
const uint32_t TOUCH_READ_MS = 5;        // one read of each hook every 5 ms
const uint32_t TOUCH_FRAME_MS = 100;     // one frame = 5 mains cycles at 50 Hz (6 at 60 Hz)
const uint8_t TOUCH_MAX_READS = 24;      // per hook per frame
const uint8_t TOUCH_MIN_READS = 8;       // a frame with fewer reads (after the wire test) is dropped
const float TOUCH_DURATION_MS = 20.0f;   // one 50 Hz cycle per measurement (core default 5 ms)
const float TOUCH_DURATION_V10 = 5.0f;   // what v1.0 and the bench calibration used
const float SMOOTH_ALPHA[4] = {1.0f, 0.5f, 0.25f, 0.12f};   // off, low, medium, high
const char* SMOOTH_NAME[4] = {"off", "low", "medium", "high"};
const uint8_t BASELINE_FRAMES = 30;      // 3 s

// ---------- battery LED ----------
const uint8_t BATT_BLINK_BELOW = 15;     // red blinks by itself below this
const uint8_t BATT_RED_BELOW = 20;
const uint8_t BATT_YELLOW_BELOW = 50;    // 50% and up is green
const float BATT_HYST = 2.0f;
// Trim each colour 0-255 for even brightness and a clean yellow (R20 is 330R, R21/R22 are 68R,
// so green is usually much brighter than red: lower LED_TRIM_G if yellow looks green).
const uint8_t LED_TRIM_R = 255, LED_TRIM_G = 110, LED_TRIM_B = 255;

// ---------- state ----------
RTC_NOINIT_ATTR uint32_t rtcPowerOn;     // survives software restarts, not power loss
const uint32_t POWER_ON_MAGIC = 0xE1E70A01;

WebServer server(80);
HTTPUpdateServer httpUpdater;
Preferences prefs;
char hostName[24], apSsid[24];

bool keyPressed = false, keyLastRaw = false, keyLongDone = false, keyIgnoreUntilRelease = false;
uint32_t keyRawAt = 0, keyPressAt = 0;
uint32_t onBlinkStart = 0, showStart = 0;
bool onBlinking = false, showing = false;
bool ledReady = false;
int16_t ledLast[3] = {-1, -1, -1};

float battV = 0, battPct = 0, battCal = 1.0f, battRawV = 0;
bool battOk = false;
int8_t battBand = -1;   // 0 blink (<15), 1 red (<20), 2 yellow (<50), 3 green

const float CAL_MIN_SPAN = 3.0f;     // free and grounded must differ by at least this many counts
const float CAL_ON_PCT = 60.0f, CAL_OFF_PCT = 40.0f;
const uint8_t CAL_FRAMES = 20;       // 2 s per capture
const uint8_t CAL_SETTLE_FRAMES = 3; // ignored at the start of a capture
enum CalStep : uint8_t { CAL_IDLE, CAL_FREE, CAL_GND_A, CAL_GND_B };
CalStep calStep = CAL_IDLE;
float bAtGndA = 0, aAtGndB = 0;      // cross readings: B while A was grounded, A while B was grounded
bool xtalkOk = false;                // 2x2 correction in use
float xtalkSep = 0;                  // separability, 0-100%
const float XTALK_MIN_SEP = 15.0f;   // below this the correction is too noisy to trust
uint8_t calFramesSeen = 0, calN = 0;
float calSumA = 0, calSumB = 0;
const char* calMsg = "";
struct Hook {
  int pin;
  uint16_t reads[TOUCH_MAX_READS];
  uint8_t n = 0;
  float raw = 0;         // last frame: trimmed mean of the reads
  float hist[3] = {0, 0, 0};
  uint8_t histN = 0;
  float value = 0;       // smoothed: median of 3 frames, then EMA
  float base = 0;        // baseline (free hook)
  uint32_t baseSum = 0;
  uint8_t baseN = 0;
  bool contact = false;
  bool grounded = false;   // DC test: pin pulled LOW against the internal pull-up
  float calFree = 0, calGnd = 0;   // calibration captures (touch counts), 0 = not captured
  float level = 0;                 // 0% = free, 100% = grounded (calibrated hooks only)
  bool calOk() const { return calFree > 0 && calGnd > 0 && fabsf(calGnd - calFree) >= CAL_MIN_SPAN; }
};
Hook hookA, hookB;
uint32_t lastTouchRead = 0, frameSeq = 0;
uint8_t thresholdPct = 20;
bool baselineRunning = true;
uint32_t contactCount = 0;
bool hooksLinked = false;           // DC test: A and B joined to each other
uint32_t lastDcCheck = 0;
const uint32_t DC_CHECK_MS = 5000;
const uint32_t DC_SETTLE_MS = 300;  // reads ignored after the wire test while the touch driver restarts
uint32_t touchSkipUntil = 0;
uint8_t smoothLevel = 2;            // medium
uint32_t frameStart = 0;
// Bench calibration from the first board (used only when this box has none saved).
const float DEF_A_FREE = 1095.1f, DEF_A_GND = 714.9f, DEF_B_FREE = 1109.6f, DEF_B_GND = 551.4f;

bool otaBusy = false;

// =====================================================================================
// LEDs: common anode on 3V3, a pin driven LOW lights its colour -> LEDC with inverted output.
void ledInit() {
  const int pins[3] = {LED_R_PIN, LED_G_PIN, LED_B_PIN};
  ledReady = true;
  for (int i = 0; i < 3; i++) {
    pinMode(pins[i], OUTPUT);
    digitalWrite(pins[i], HIGH);  // dark
    if (!ledcAttach(pins[i], 5000, 8)) { ledReady = false; continue; }
    ledcOutputInvert(pins[i], true);
    ledcWrite(pins[i], 0);
    ledLast[i] = 0;
  }
}
void ledSet(uint8_t r, uint8_t g, uint8_t b) {
  if (!ledReady) return;
  const int pins[3] = {LED_R_PIN, LED_G_PIN, LED_B_PIN};
  const int v[3] = {r * LED_TRIM_R / 255, g * LED_TRIM_G / 255, b * LED_TRIM_B / 255};
  for (int i = 0; i < 3; i++) if (ledLast[i] != v[i]) { ledcWrite(pins[i], v[i]); ledLast[i] = v[i]; }
}
void ledShutdown() {
  const int pins[3] = {LED_R_PIN, LED_G_PIN, LED_B_PIN};
  for (int i = 0; i < 3; i++) {
    if (ledReady) { ledcWrite(pins[i], 0); ledcDetach(pins[i]); }
    pinMode(pins[i], INPUT);  // high impedance: nothing sinks current, also in deep sleep
  }
  ledReady = false;
}

// =====================================================================================
// Battery
struct CurvePoint { uint16_t mv; uint8_t pct; };
const CurvePoint CURVE[] = {
  {3270, 0}, {3610, 5}, {3690, 10}, {3710, 15}, {3730, 20}, {3750, 25}, {3770, 30},
  {3790, 35}, {3800, 40}, {3820, 45}, {3840, 50}, {3850, 55}, {3870, 60}, {3910, 65},
  {3950, 70}, {3980, 75}, {4020, 80}, {4080, 85}, {4110, 90}, {4150, 95}, {4200, 100},
};
const int CURVE_N = sizeof(CURVE) / sizeof(CURVE[0]);

float pctFromVolts(float v) {
  float mv = v * 1000.0f;
  if (mv <= CURVE[0].mv) return 0;
  if (mv >= CURVE[CURVE_N - 1].mv) return 100;
  for (int i = 1; i < CURVE_N; i++)
    if (mv <= CURVE[i].mv)
      return CURVE[i - 1].pct + (mv - CURVE[i - 1].mv) * (CURVE[i].pct - CURVE[i - 1].pct) / (float)(CURVE[i].mv - CURVE[i - 1].mv);
  return 100;
}
int8_t bandFor(float pct) {
  if (pct < BATT_BLINK_BELOW) return 0;
  if (pct < BATT_RED_BELOW) return 1;
  if (pct < BATT_YELLOW_BELOW) return 2;
  return 3;
}
const char* bandName() {
  if (!battOk) return "no reading";
  static const char* names[] = {"red blink", "red", "yellow", "green"};
  return battBand >= 0 ? names[battBand] : "-";
}
float battReadRaw(int n) {
  uint32_t mv = 0;
  for (int k = 0; k < n; k++) mv += analogReadMilliVolts(BATT_PIN);
  return mv / (float)n / 1000.0f * BATT_DIVIDER;
}
void battService(bool force) {
  static uint32_t last = 0;
  if (!force && millis() - last < 1000) return;
  last = millis();
  battRawV = battReadRaw(16);
  float v = battRawV * battCal;
  if (v < 1.0f) { battOk = false; battBand = -1; return; }
  battV = battOk ? battV + 0.1f * (v - battV) : v;   // ~10 s smoothing
  battOk = true;
  battPct = pctFromVolts(battV);
  // 2% hysteresis: keep the band unless the percent is clearly past its edge
  if (battBand < 0) battBand = bandFor(battPct);
  else {
    int8_t lo = bandFor(battPct - BATT_HYST), hi = bandFor(battPct + BATT_HYST);
    if (battBand < lo || battBand > hi) battBand = bandFor(battPct);
  }
}

// LED priority: blue blink after ON > battery colour after a press > low-battery blink > dark.
void ledService(uint32_t now) {
  if (onBlinking && now - onBlinkStart >= ON_BLINK_MS) onBlinking = false;
  if (showing && now - showStart >= LED_SHOW_MS) showing = false;
  if (onBlinking) {
    bool lit = ((now - onBlinkStart) / 250) % 2 == 0;
    ledSet(0, 0, lit ? 255 : 0);
  } else if (showing) {
    if (!battOk) ledSet(255, 0, 255);               // magenta: no battery reading
    else if (battBand <= 1) ledSet(255, 0, 0);       // below 20%: red
    else if (battBand == 2) ledSet(255, 255, 0);     // below 50%: yellow
    else ledSet(0, 255, 0);                          // 50% and up: green
  } else if (battOk && battBand == 0) {
    ledSet((now / 500) % 2 == 0 ? 255 : 0, 0, 0);    // below 15%: red blinks by itself
  } else {
    ledSet(0, 0, 0);
  }
}

// =====================================================================================
// Power key and deep sleep
bool keyDown() { return digitalRead(PWR_BTN_PIN) == LOW; }

void sleepNow() {   // never returns
  rtcPowerOn = 0;
  ledShutdown();
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(GAS_EN_PIN, LOW);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  // ext0 is level-triggered: wait for the key to be released, or the chip wakes at once.
  uint32_t t0 = millis(), upAt = 0;
  while (millis() - t0 < 10000) {
    if (keyDown()) upAt = 0;
    else if (!upAt) upAt = millis();
    else if (millis() - upAt >= 50) break;
    delay(5);
  }
  Serial.println("OFF: deep sleep. Hold the power key 3 s to switch ON.");
  Serial.flush();
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PWR_BTN_PIN, 0);
  esp_deep_sleep_start();
}

// True if the key stays down until 3 s after boot (the wake-up time counts toward the 3 s).
bool keyHeldSinceBoot() {
  uint32_t upAt = 0;
  while (millis() < POWER_HOLD_MS) {
    if (keyDown()) upAt = 0;
    else if (!upAt) upAt = millis();
    else if (millis() - upAt >= 50) return false;
    delay(5);
  }
  return true;
}

// First thing in setup(). Returns only when the box is ON.
void powerGate() {
  pinMode(BUZZER_PIN, OUTPUT); digitalWrite(BUZZER_PIN, LOW);
  pinMode(GAS_EN_PIN, OUTPUT); digitalWrite(GAS_EN_PIN, LOW);
  pinMode(PWR_BTN_PIN, INPUT);   // GPIO35 has no internal pull-up; R17 is fitted
  esp_reset_reason_t rr = esp_reset_reason();
  bool wokeByKey = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0;
  if (rr == ESP_RST_POWERON || rr == ESP_RST_BROWNOUT || wokeByKey) rtcPowerOn = 0;
  if (rtcPowerOn == POWER_ON_MAGIC) {          // OTA / crash / watchdog restart while ON
    keyIgnoreUntilRelease = keyDown();
    Serial.println("ON (restarted while ON)");
    return;
  }
  if (!keyHeldSinceBoot()) sleepNow();         // cell connected, or a short press while OFF
  rtcPowerOn = POWER_ON_MAGIC;
  keyIgnoreUntilRelease = true;                // this press is spent
  onBlinking = true;
  onBlinkStart = millis();
  Serial.println("ON (power key held 3 s)");
}

void turnOff() {
  Serial.println("power key held 3 s: switching OFF");
  for (int i = 0; i < 3; i++) { ledSet(255, 0, 0); delay(120); ledSet(0, 0, 0); delay(120); }
  sleepNow();
}

void keyService(uint32_t now) {
  bool raw = keyDown();
  if (raw != keyLastRaw) { keyLastRaw = raw; keyRawAt = now; }
  if (now - keyRawAt >= DEBOUNCE_MS && raw != keyPressed) {
    keyPressed = raw;
    if (keyPressed) { keyPressAt = now; keyLongDone = false; }
    else if (keyIgnoreUntilRelease) keyIgnoreUntilRelease = false;
    else if (!keyLongDone && now - keyPressAt < SHORT_PRESS_MS) {
      showing = true;
      showStart = now;
      onBlinking = false;
      Serial.printf("battery %.2f V, %.0f%% -> %s\n", battV, battPct, bandName());
    }
  }
  if (keyPressed && !keyIgnoreUntilRelease && !keyLongDone && now - keyPressAt >= POWER_HOLD_MS) {
    keyLongDone = true;
    turnOff();
  }
}

// =====================================================================================
// Touch sensing
void startBaseline() {
  hookA.baseSum = hookB.baseSum = 0;
  hookA.baseN = hookB.baseN = 0;
  baselineRunning = true;
}
// Trimmed mean: sort the frame's reads and average the middle half (drops hum peaks and spikes).
float trimmedMean(uint16_t* v, uint8_t n) {
  for (uint8_t i = 1; i < n; i++) { uint16_t t = v[i]; int8_t j = i - 1; while (j >= 0 && v[j] > t) { v[j + 1] = v[j]; j--; } v[j + 1] = t; }
  uint8_t cut = n / 4;
  uint32_t sum = 0;
  for (uint8_t i = cut; i < n - cut; i++) sum += v[i];
  return sum / (float)(n - 2 * cut);
}
float median3(float a, float b, float c) { return a > b ? (b > c ? b : (a > c ? c : a)) : (a > c ? a : (b > c ? c : b)); }
void frameDone(Hook& h) {
  h.raw = trimmedMean(h.reads, h.n);
  h.n = 0;
  h.hist[h.histN % 3] = h.raw;
  h.histN++;
  float m = h.histN >= 3 ? median3(h.hist[0], h.hist[1], h.hist[2]) : h.raw;
  float a = SMOOTH_ALPHA[smoothLevel];
  h.value = h.histN <= 1 ? m : h.value + a * (m - h.value);
  if (baselineRunning) {
    h.baseSum += (uint32_t)h.raw;
    h.baseN++;
    if (h.baseN >= BASELINE_FRAMES) h.base = h.baseSum / (float)h.baseN;
  }
}
void applyLevel(Hook& h) {
  if (!h.contact && h.level >= CAL_ON_PCT) { h.contact = true; contactCount++; }
  else if (h.contact && h.level < CAL_OFF_PCT) h.contact = false;
}
void applyBaseline(Hook& h) {
  if (baselineRunning || h.base <= 0) { h.contact = false; return; }
  float drop = (h.base - h.value) * 100.0f / h.base;   // % below baseline
  if (!h.contact && drop >= thresholdPct) { h.contact = true; contactCount++; }
  else if (h.contact && drop < thresholdPct * 0.5f) h.contact = false;   // hysteresis
}
// Readings minus FREE = M * (gA, gB), where gA/gB are 0 (free) to 1 (grounded) and
//   M = | aGnd-aFree    aAtGndB-aFree |
//       | bAtGndA-bFree bGnd-bFree    |
void updateXtalk() {
  xtalkOk = false; xtalkSep = 0;
  if (!hookA.calOk() || !hookB.calOk() || bAtGndA <= 0 || aAtGndB <= 0) return;
  float m00 = hookA.calGnd - hookA.calFree, m01 = aAtGndB - hookA.calFree;
  float m10 = bAtGndA - hookB.calFree, m11 = hookB.calGnd - hookB.calFree;
  float det = m00 * m11 - m01 * m10, diag = fabsf(m00 * m11);
  if (diag <= 0) return;
  xtalkSep = fabsf(det) / diag * 100.0f;
  if (xtalkSep > 100) xtalkSep = 100;
  xtalkOk = xtalkSep >= XTALK_MIN_SEP;
}
// Called once per frame, after both hooks have a new value.
void classifyFrame() {
  if (xtalkOk) {
    float m00 = hookA.calGnd - hookA.calFree, m01 = aAtGndB - hookA.calFree;
    float m10 = bAtGndA - hookB.calFree, m11 = hookB.calGnd - hookB.calFree;
    float det = m00 * m11 - m01 * m10;
    float dA = hookA.value - hookA.calFree, dB = hookB.value - hookB.calFree;
    hookA.level = (dA * m11 - m01 * dB) / det * 100.0f;
    hookB.level = (m00 * dB - m10 * dA) / det * 100.0f;
    applyLevel(hookA); applyLevel(hookB);
    return;
  }
  Hook* hs[2] = {&hookA, &hookB};
  for (Hook* h : hs) {
    if (h->calOk()) { h->level = (h->value - h->calFree) * 100.0f / (h->calGnd - h->calFree); applyLevel(*h); }
    else applyBaseline(*h);
  }
}
// Touch counts shift together for both hooks whenever the box's ground reference changes (USB vs
// battery, a hand on the case), so they cannot say on their own WHICH hook is grounded. This DC test
// can: each hook gets the internal pull-up (~45k) for 100 us. A hook wired to GND reads LOW; a hook
// on earth through a person or a building (megohms, capacitive) still reads HIGH. Then hook A is
// driven LOW: if B follows, the two hooks are joined. touchRead() re-attaches the pads afterwards;
// the first reads after the test are thrown away.
void dcCheck(uint32_t now) {
  if (now - lastDcCheck < DC_CHECK_MS) return;
  lastDcCheck = now;
  pinMode(hookA.pin, INPUT_PULLUP);
  pinMode(hookB.pin, INPUT_PULLUP);
  delayMicroseconds(100);
  bool gA = digitalRead(hookA.pin) == LOW, gB = digitalRead(hookB.pin) == LOW;
  bool link = false;
  if (!gA && !gB) {
    pinMode(hookA.pin, OUTPUT);
    digitalWrite(hookA.pin, LOW);
    delayMicroseconds(100);
    link = digitalRead(hookB.pin) == LOW;
  }
  pinMode(hookA.pin, INPUT);
  pinMode(hookB.pin, INPUT);
  if (gA != hookA.grounded) Serial.printf("hook A %s\n", gA ? "GROUNDED (wire to GND)" : "no longer grounded");
  if (gB != hookB.grounded) Serial.printf("hook B %s\n", gB ? "GROUNDED (wire to GND)" : "no longer grounded");
  if (link != hooksLinked) Serial.println(link ? "hooks A and B are joined" : "hooks A and B no longer joined");
  hookA.grounded = gA; hookB.grounded = gB; hooksLinked = link;
  // drop the partial frame: the touch hardware restarts after the test
  hookA.n = hookB.n = 0;
  touchSkipUntil = millis() + DC_SETTLE_MS;
  frameStart = touchSkipUntil;
}
void saveCal() {
  prefs.putFloat("aF", hookA.calFree); prefs.putFloat("aG", hookA.calGnd);
  prefs.putFloat("bF", hookB.calFree); prefs.putFloat("bG", hookB.calGnd);
  prefs.putFloat("bGa", bAtGndA); prefs.putFloat("aGb", aAtGndB);
  prefs.putFloat("dur", TOUCH_DURATION_MS);
}
void loadCal() {
  hookA.calFree = prefs.getFloat("aF", 0); hookA.calGnd = prefs.getFloat("aG", 0);
  hookB.calFree = prefs.getFloat("bF", 0); hookB.calGnd = prefs.getFloat("bG", 0);
  bAtGndA = prefs.getFloat("bGa", 0); aAtGndB = prefs.getFloat("aGb", 0);
  // Counts grow with the measurement time, so a calibration taken at another duration is rescaled.
  // It is only an estimate: recalibrate.
  float k = 1.0f;
  if (!prefs.isKey("aF") && !prefs.isKey("bF")) {   // nothing saved: bench values, recalibrate this box
    k = TOUCH_DURATION_MS / TOUCH_DURATION_V10;
    hookA.calFree = DEF_A_FREE * k; hookA.calGnd = DEF_A_GND * k;
    hookB.calFree = DEF_B_FREE * k; hookB.calGnd = DEF_B_GND * k;
    calMsg = "using bench calibration from the first board (rescaled): recalibrate this box";
  } else {
    float dur = prefs.getFloat("dur", TOUCH_DURATION_V10);   // v1.0 did not store it: 5 ms
    if (fabsf(dur - TOUCH_DURATION_MS) > 0.01f && dur > 0) {
      k = TOUCH_DURATION_MS / dur;
      hookA.calFree *= k; hookA.calGnd *= k; hookB.calFree *= k; hookB.calGnd *= k;
      bAtGndA *= k; aAtGndB *= k;
      calMsg = "saved calibration was taken with a different measurement time and was rescaled: recalibrate";
    }
  }
  updateXtalk();
}
const char* calStepName() {
  return calStep == CAL_FREE ? "free" : calStep == CAL_GND_A ? "gnd_a" : calStep == CAL_GND_B ? "gnd_b" : "";
}
void calStart(CalStep step) {
  calStep = step; calFramesSeen = 0; calN = 0; calSumA = calSumB = 0;
  calMsg = step == CAL_FREE ? "capturing FREE: keep both hooks free"
         : step == CAL_GND_A ? "capturing GROUNDED for hook A: keep A grounded, B free"
         : "capturing GROUNDED for hook B: keep B grounded, A free";
}
// Called once per 100 ms frame while a capture runs.
void calFrame() {
  if (calStep == CAL_IDLE) return;
  if (++calFramesSeen <= CAL_SETTLE_FRAMES) return;
  calSumA += hookA.raw; calSumB += hookB.raw; calN++;
  if (calN < CAL_FRAMES) return;
  float a = calSumA / calN, b = calSumB / calN;
  if (calStep == CAL_FREE) { hookA.calFree = a; hookB.calFree = b; }   // redo both GROUNDED captures after a new FREE
  else if (calStep == CAL_GND_A) { hookA.calGnd = a; bAtGndA = b; }
  else { hookB.calGnd = b; aAtGndB = a; }
  saveCal();
  updateXtalk();
  static char msg[120];
  if (calStep == CAL_FREE) snprintf(msg, sizeof(msg), "FREE saved: A %.1f, B %.1f", a, b);
  else {
    Hook& h = calStep == CAL_GND_A ? hookA : hookB;
    char name = calStep == CAL_GND_A ? 'A' : 'B';
    if (h.calFree <= 0) snprintf(msg, sizeof(msg), "GROUNDED %c saved (%.1f). Capture FREE too", name, h.calGnd);
    else if (!h.calOk()) snprintf(msg, sizeof(msg), "GROUNDED %c (%.1f) is too close to FREE (%.1f): hook %c is not separable", name, h.calGnd, h.calFree, name);
    else if (hookA.calOk() && hookB.calOk() && bAtGndA > 0 && aAtGndB > 0)
      snprintf(msg, sizeof(msg), "GROUNDED %c saved. Crosstalk correction %s: separation %.0f%%", name,
               xtalkOk ? "ON" : "OFF (hooks too coupled)", xtalkSep);
    else snprintf(msg, sizeof(msg), "GROUNDED %c saved: %.1f (FREE %.1f, span %.1f)", name, h.calGnd, h.calFree, fabsf(h.calGnd - h.calFree));
  }
  calMsg = msg;
  Serial.println(msg);
  hookA.contact = hookB.contact = false;
  calStep = CAL_IDLE;
}
void touchService(uint32_t now) {
  if (now - lastTouchRead < TOUCH_READ_MS) return;
  lastTouchRead = now;
  if ((int32_t)(now - touchSkipUntil) < 0) { touchRead(hookA.pin); touchRead(hookB.pin); return; }
  uint32_t ra = touchRead(hookA.pin), rb = touchRead(hookB.pin);
  if (ra > 65535) ra = 65535;
  if (rb > 65535) rb = 65535;
  if (hookA.n < TOUCH_MAX_READS) { hookA.reads[hookA.n++] = ra; hookB.reads[hookB.n++] = rb; }
  if (now - frameStart < TOUCH_FRAME_MS) return;
  frameStart = now;
  if (hookA.n < TOUCH_MIN_READS) { hookA.n = hookB.n = 0; return; }
  frameDone(hookA);
  frameDone(hookB);
  classifyFrame();
  calFrame();
  if (baselineRunning && hookA.baseN >= BASELINE_FRAMES) {
    baselineRunning = false;
    Serial.printf("baseline: A %.1f  B %.1f\n", hookA.base, hookB.base);
  }
  frameSeq++;
}

// =====================================================================================
// Web
void handleData() {
  char j[1400];
  auto hookJson = [](char* out, size_t len, const Hook& h) {
    float drop = h.base > 0 ? (h.base - h.value) * 100.0f / h.base : 0;
    snprintf(out, len, "{\"v\":%.1f,\"raw\":%.1f,\"base\":%.1f,\"drop\":%.1f,\"contact\":%s,\"gnd\":%s,"
             "\"cal\":{\"ok\":%s,\"free\":%.1f,\"gnd\":%.1f,\"level\":%.0f}}", h.value, h.raw, h.base, drop,
             h.contact ? "true" : "false", h.grounded ? "true" : "false",
             h.calOk() ? "true" : "false", h.calFree, h.calGnd, h.calOk() ? h.level : 0.0f);
  };
  char a[200], b[200];
  hookJson(a, sizeof(a), hookA);
  hookJson(b, sizeof(b), hookB);
  bool sta = WiFi.status() == WL_CONNECTED;
  snprintf(j, sizeof(j),
    "{\"fw\":\"%s\",\"up\":%lu,\"seq\":%lu,\"a\":%s,\"b\":%s,\"thr\":%u,\"baseline_running\":%s,\"contacts\":%lu,\"linked\":%s,\"smooth\":%u,\"cal_step\":\"%s\",\"xtalk\":{\"ok\":%s,\"sep\":%.0f},\"cal_msg\":\"%s\","
    "\"bat\":{\"ok\":%s,\"v\":%.2f,\"pct\":%.0f,\"led\":\"%s\",\"cal\":%.4f},"
    "\"wifi\":{\"sta\":%s,\"ssid\":\"%s\",\"ip\":\"%s\",\"rssi\":%d,\"ap\":\"%s\",\"host\":\"%s.local\"}}",
    FW_VERSION, (unsigned long)millis(), (unsigned long)frameSeq, a, b, thresholdPct, baselineRunning ? "true" : "false",
    (unsigned long)contactCount, hooksLinked ? "true" : "false", smoothLevel, calStepName(), xtalkOk ? "true" : "false", xtalkSep, calMsg, battOk ? "true" : "false", battV, battPct, bandName(), battCal,
    sta ? "true" : "false", sta ? WiFi.SSID().c_str() : "", sta ? WiFi.localIP().toString().c_str() : "",
    sta ? WiFi.RSSI() : 0, apSsid, hostName);
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", j);
}
void handleBaseline() {
  startBaseline();
  server.send(200, "application/json", "{\"ok\":true}");
}
// POST /cal step=free|gnd_a|gnd_b|clear
void handleCal() {
  String st = server.arg("step");
  if (calStep != CAL_IDLE && st != "clear") { server.send(409, "text/plain", "a capture is already running"); return; }
  if (st == "free") calStart(CAL_FREE);
  else if (st == "gnd_a") calStart(CAL_GND_A);
  else if (st == "gnd_b") calStart(CAL_GND_B);
  else if (st == "clear") {
    calStep = CAL_IDLE;
    hookA.calFree = hookA.calGnd = hookB.calFree = hookB.calGnd = 0;
    bAtGndA = aAtGndB = 0;
    updateXtalk();
    hookA.contact = hookB.contact = false;
    saveCal();
    calMsg = "calibration cleared: using baseline + threshold";
  } else { server.send(400, "text/plain", "step must be free, gnd_a, gnd_b or clear"); return; }
  server.send(200, "application/json", "{\"ok\":true}");
}
// POST /smooth level=0..3 (off, low, medium, high)
void handleSmooth() {
  long v = server.arg("level").toInt();
  if (!server.hasArg("level") || v < 0 || v > 3) { server.send(400, "text/plain", "level must be 0-3"); return; }
  smoothLevel = (uint8_t)v;
  prefs.putUChar("sm", smoothLevel);
  Serial.printf("smoothing %s\n", SMOOTH_NAME[smoothLevel]);
  server.send(200, "application/json", "{\"ok\":true}");
}
void handleThreshold() {
  long v = server.arg("pct").toInt();
  if (v < 2 || v > 90) { server.send(400, "text/plain", "pct must be 2-90"); return; }
  thresholdPct = (uint8_t)v;
  prefs.putUChar("thr", thresholdPct);
  server.send(200, "application/json", "{\"ok\":true}");
}
void handleWifi() {
  String ssid = server.arg("ssid"), pass = server.arg("pass");
  if (ssid.length() > 32 || pass.length() > 64) { server.send(400, "text/plain", "SSID max 32, password max 64 characters"); return; }
  prefs.putString("ssid", ssid);
  if (pass.length() || !ssid.length()) prefs.putString("pass", pass);   // blank password keeps the saved one
  server.send(200, "application/json", "{\"ok\":true}");
  delay(200);
  WiFi.disconnect();
  if (ssid.length()) WiFi.begin(ssid.c_str(), prefs.getString("pass", "").c_str());
}

void setupWifi() {
  uint32_t chip = (uint32_t)(ESP.getEfuseMac() >> 24) & 0xFFFFFF;
  snprintf(hostName, sizeof(hostName), "elevox-%06x", (unsigned)chip);
  snprintf(apSsid, sizeof(apSsid), "Elevox-%06X", (unsigned)chip);
  WiFi.persistent(false);
  WiFi.setHostname(hostName);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apSsid);   // open hotspot, no password
  WiFi.setAutoReconnect(true);
  String ssid = prefs.getString("ssid", "");
  if (ssid.length()) WiFi.begin(ssid.c_str(), prefs.getString("pass", "").c_str());

  server.on("/", []() { server.sendHeader("Cache-Control", "no-store"); server.send_P(200, "text/html", PAGE_HTML); });
  server.on("/data", HTTP_GET, handleData);
  server.on("/baseline", HTTP_POST, handleBaseline);
  server.on("/threshold", HTTP_POST, handleThreshold);
  server.on("/cal", HTTP_POST, handleCal);
  server.on("/smooth", HTTP_POST, handleSmooth);
  server.on("/wifi", HTTP_POST, handleWifi);
  server.onNotFound([]() { server.send(404, "text/plain", "Not found. Open / for the Elevox page"); });
  httpUpdater.setup(&server, "/update");   // no login
  server.begin();

  MDNS.begin(hostName);
  MDNS.addService("http", "tcp", 80);
  ArduinoOTA.setHostname(hostName);
  ArduinoOTA.onStart([]() { otaBusy = true; ledSet(0, 0, 0); Serial.println("OTA update started"); });
  ArduinoOTA.onEnd([]() { otaBusy = false; });   // the box restarts and stays ON (rtcPowerOn)
  ArduinoOTA.onError([](ota_error_t e) { otaBusy = false; Serial.printf("OTA error %u\n", (unsigned)e); });
  ArduinoOTA.begin();
}

// =====================================================================================
// Serial: "bat", "cal <mV>", "cal reset"
void serialCommands() {
  static char line[32];
  static uint8_t n = 0;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c != '\n' && c != '\r') { if (n < sizeof(line) - 1) line[n++] = c; continue; }
    if (!n) continue;
    line[n] = 0; n = 0;
    if (!strcmp(line, "bat")) {
      Serial.printf("battery %s: %.3f V (raw %.3f x cal %.4f), %.1f%%, LED %s\n", battOk ? "ok" : "no reading", battV, battRawV, battCal, battPct, bandName());
    } else if (!strcmp(line, "cal reset")) {
      battCal = 1.0f; prefs.putFloat("bcal", battCal); battOk = false; battService(true);
      Serial.println("calibration reset to 1.0000");
    } else if (!strncmp(line, "cal ", 4)) {
      long mv = atol(line + 4);
      float raw = battReadRaw(64);
      float c = raw > 1.0f ? mv / 1000.0f / raw : 0;
      if (mv < 2500 || mv > 4500 || c < 0.85f || c > 1.15f) Serial.println("cal: give the meter reading in mV (2500-4500); gain must land in 0.85-1.15");
      else { battCal = c; prefs.putFloat("bcal", c); battOk = false; battService(true); Serial.printf("calibrated: gain %.4f\n", c); }
    } else {
      Serial.println("commands: bat | cal <mV> | cal reset");
    }
  }
}

// =====================================================================================
void setup() {
  Serial.begin(115200);
  powerGate();                       // stays in deep sleep unless the key is held 3 s
  prefs.begin("etouch", false);
  thresholdPct = prefs.getUChar("thr", 20);
  smoothLevel = prefs.getUChar("sm", 2);
  if (smoothLevel > 3) smoothLevel = 2;
  loadCal();
  float c = prefs.getFloat("bcal", 1.0f);
  if (c >= 0.85f && c <= 1.15f) battCal = c;

  ledInit();
  analogReadResolution(12);
  pinMode(BATT_PIN, INPUT);
  battService(true);

  // Must run before the first touchRead(); the driver keeps it across the wire test's restarts.
  touchSetConfig(TOUCH_DURATION_MS, TOUCH_VOLT_LIM_L_0V5, TOUCH_VOLT_LIM_H_1V7);
  hookA.pin = TOUCH_A_PIN;
  hookB.pin = TOUCH_B_PIN;
  startBaseline();                   // keep the hooks free for the first 3 s

  setupWifi();
  Serial.printf("%s ON. Hotspot %s, http://192.168.4.1/ or http://%s.local/\n", FW_VERSION, apSsid, hostName);
  Serial.printf("battery %.2f V, %.0f%%. Commands: bat | cal <mV> | cal reset\n", battV, battPct);
}

void loop() {
  ArduinoOTA.handle();
  if (otaBusy) { delay(1); return; }
  server.handleClient();
  uint32_t now = millis();
  keyService(now);                   // hold 3 s: OFF (does not return)
  dcCheck(now);
  touchService(now);
  battService(false);
  ledService(now);
  serialCommands();
  delay(1);
}

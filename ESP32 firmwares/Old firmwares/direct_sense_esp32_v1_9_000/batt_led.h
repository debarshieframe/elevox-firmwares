#pragma once
// Battery level and the D7 battery LED (schematic A19, BATT LED region).
//
// D7 is one common-anode RGB LED on +3V3: LED_R GPIO18 (R20 330R), LED_G GPIO19 (R21 68R),
// LED_B GPIO23 (R22 68R). A pin driven LOW lights its colour, so LEDC runs with the output inverted
// and duty = brightness. LED_TRIM_* trims each colour for equal brightness.
//
// Colours (percent from the cell curve below, smoothed over about 10 s, 2% hysteresis):
//   above 50%      green
//   20% to 50%     blue
//   below 20%      red   (blinking at 1 Hz at 10% and below, when BATT_BLINK_CRITICAL is set)
//   no reading     red + blue (magenta): VBAT_SNS reads nothing, check R3/R4
// The LED is normally dark to save the cell. It lights for 10 s after power-on and after a short
// press (under 1 s) of the power key. Battery sampling keeps running while it is dark.
#include <Arduino.h>
#include "pins.h"

const uint8_t BATT_RED_BELOW = 20;       // red below this percent
const uint8_t BATT_GREEN_ABOVE = 50;     // green above this percent, blue in between
const uint8_t BATT_BLINK_AT_OR_BELOW = 10;
const bool BATT_BLINK_CRITICAL = true;   // schematic: red blinking at 1 Hz at 10% and below
const float BATT_HYST_PCT = 2.0f;
const uint32_t BATT_LED_SHOW_MS = 10000;
const uint8_t LED_TRIM_R = 255, LED_TRIM_G = 255, LED_TRIM_B = 255;   // 0-255, set for even brightness
const uint32_t LED_PWM_HZ = 5000;

// Generic NMC open-circuit curve for the DMEGC INR18650-26E (2600 mAh, 4.20 V full).
// Refit from a logged discharge of the real cell.
struct BattCurvePoint { uint16_t mv; uint8_t pct; };
static const BattCurvePoint BATT_CURVE[] = {
  {3270, 0}, {3610, 5}, {3690, 10}, {3710, 15}, {3730, 20}, {3750, 25}, {3770, 30},
  {3790, 35}, {3800, 40}, {3820, 45}, {3840, 50}, {3850, 55}, {3870, 60}, {3910, 65},
  {3950, 70}, {3980, 75}, {4020, 80}, {4080, 85}, {4110, 90}, {4150, 95}, {4200, 100},
};
static const uint8_t BATT_CURVE_N = sizeof(BATT_CURVE) / sizeof(BATT_CURVE[0]);

inline float battPercentFromV(float v) {
  float mv = v * 1000.0f;
  if (mv <= BATT_CURVE[0].mv) return 0.0f;
  if (mv >= BATT_CURVE[BATT_CURVE_N - 1].mv) return 100.0f;
  for (uint8_t i = 1; i < BATT_CURVE_N; i++) {
    if (mv <= BATT_CURVE[i].mv) {
      const BattCurvePoint& a = BATT_CURVE[i - 1];
      const BattCurvePoint& b = BATT_CURVE[i];
      return a.pct + (mv - a.mv) * (float)(b.pct - a.pct) / (float)(b.mv - a.mv);
    }
  }
  return 100.0f;
}

enum BattBand : uint8_t { BAND_CRIT = 0, BAND_RED, BAND_BLUE, BAND_GREEN, BAND_UNKNOWN = 0xFF };
inline uint8_t battBandFor(float pct) {
  if (pct <= BATT_BLINK_AT_OR_BELOW) return BAND_CRIT;
  if (pct < BATT_RED_BELOW) return BAND_RED;
  if (pct <= BATT_GREEN_ABOVE) return BAND_BLUE;
  return BAND_GREEN;
}

static uint8_t battBand = BAND_UNKNOWN;
// Keep the current band unless the percent has moved at least BATT_HYST_PCT past its edge.
inline void battBandUpdate(float pct) {
  if (battBand == BAND_UNKNOWN) { battBand = battBandFor(pct); return; }
  uint8_t lo = battBandFor(pct - BATT_HYST_PCT), hi = battBandFor(pct + BATT_HYST_PCT);
  if (battBand < lo || battBand > hi) battBand = battBandFor(pct);
}

static bool ledReady = false;
static bool ledShowing = false;
static uint32_t ledShowAt = 0, ledShowFor = 0;
static int16_t ledLast[3] = {-1, -1, -1};

inline void ledWrite(uint8_t r, uint8_t g, uint8_t b) {
  if (!ledReady) return;
  const int pins[3] = {LED_R_PIN, LED_G_PIN, LED_B_PIN};
  const uint16_t v[3] = {(uint16_t)(r * LED_TRIM_R / 255), (uint16_t)(g * LED_TRIM_G / 255), (uint16_t)(b * LED_TRIM_B / 255)};
  for (uint8_t i = 0; i < 3; i++) {
    if (pins[i] < 0 || ledLast[i] == (int16_t)v[i]) continue;
    ledcWrite((uint8_t)pins[i], v[i]);
    ledLast[i] = (int16_t)v[i];
  }
}
inline void ledInit() {
  const int pins[3] = {LED_R_PIN, LED_G_PIN, LED_B_PIN};
  bool ok = true;
  for (uint8_t i = 0; i < 3; i++) {
    if (pins[i] < 0) continue;
    pinMode(pins[i], OUTPUT);
    digitalWrite(pins[i], HIGH);   // HIGH = dark (common anode)
    if (!ledcAttach((uint8_t)pins[i], LED_PWM_HZ, 8)) { ok = false; continue; }
    ledcOutputInvert((uint8_t)pins[i], true);
    ledcWrite((uint8_t)pins[i], 0);
  }
  ledReady = ok;
  ledLast[0] = ledLast[1] = ledLast[2] = 0;
}
// Dark and high-impedance: nothing sinks current from the anode, also in deep sleep.
inline void ledShutdown() {
  const int pins[3] = {LED_R_PIN, LED_G_PIN, LED_B_PIN};
  for (uint8_t i = 0; i < 3; i++) {
    if (pins[i] < 0) continue;
    if (ledReady) { ledcWrite((uint8_t)pins[i], 0); ledcDetach((uint8_t)pins[i]); }
    pinMode(pins[i], INPUT);
  }
  ledReady = false;
  ledShowing = false;
}
inline void battLedShow(uint32_t ms = BATT_LED_SHOW_MS) {
  ledShowing = true;
  ledShowAt = millis();
  ledShowFor = ms;
}
inline bool battLedOn() { return ledShowing; }

extern bool battOk;
inline const char* battLedColorName() {
  if (!battOk) return "no_reading";
  switch (battBand) {
    case BAND_CRIT: return BATT_BLINK_CRITICAL ? "red_blink" : "red";
    case BAND_RED: return "red";
    case BAND_BLUE: return "blue";
    case BAND_GREEN: return "green";
    default: return "unknown";
  }
}
inline void battLedService(uint32_t now) {
  if (ledShowing && (uint32_t)(now - ledShowAt) >= ledShowFor) ledShowing = false;
  if (!ledShowing) { ledWrite(0, 0, 0); return; }
  if (!battOk || battBand == BAND_UNKNOWN) { ledWrite(255, 0, 255); return; }
  switch (battBand) {
    case BAND_CRIT:
      if (BATT_BLINK_CRITICAL && ((now - ledShowAt) / 500) % 2) ledWrite(0, 0, 0);
      else ledWrite(255, 0, 0);
      break;
    case BAND_RED: ledWrite(255, 0, 0); break;
    case BAND_BLUE: ledWrite(0, 0, 255); break;
    default: ledWrite(0, 255, 0); break;
  }
}

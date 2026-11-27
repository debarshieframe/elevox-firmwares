#pragma once
#include "alarm_logic.h"
#include "pins.h"

// LEDC buzzer. Active buzzer: full on at 100% volume, 20 kHz PWM below that.
// Passive piezo: the pattern frequency, with duty following the volume.
extern bool buzzEnabled;
extern uint8_t buzzVol;
extern uint8_t patBuckle, patHook, patManual;
extern uint16_t freqBuckle, freqHook, freqManual;

static const uint16_t P_DOUBLE[] = {120, 120, 120, 600};
static const uint16_t P_LONG[] = {700, 300};
static const uint16_t P_CHIRP[] = {60, 60};
static const uint16_t P_TRIPLE[] = {90, 90, 90, 90, 90, 550};
static const uint16_t P_SLOW[] = {200, 900};
static const uint16_t P_SOS[] = {120, 120, 120, 120, 120, 300, 350, 120, 350, 120, 350, 300, 120, 120, 120, 120, 120, 800};
static const uint16_t P_URGENT[] = {70, 70, 70, 70, 70, 400};
struct BuzzerPat { const uint16_t* d; uint8_t n; };
static const BuzzerPat BUZZ_PATS[] = {
  {NULL, 0}, {P_DOUBLE, 4}, {P_LONG, 2}, {P_CHIRP, 2}, {P_TRIPLE, 6}, {P_SLOW, 2}, {P_SOS, 18}, {P_URGENT, 6}
};
static const uint8_t BUZZ_NPATS = 8;

static bool buzzAttached = false;
static bool buzzState = false;
static uint8_t buzzPatIdx = 0;
static uint32_t buzzPatStamp = 0, buzzToggleStamp = 0, buzzAlarmStart = 0;

inline void buzzOff() {
  buzzState = false;
  if (BUZZER_PIN < 0) return;
  if (buzzAttached) ledcWrite((uint8_t)BUZZER_PIN, 0);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
}
inline void buzzOn(uint16_t freq) {
  if (BUZZER_PIN < 0 || !buzzEnabled || buzzVol == 0) { buzzOff(); return; }
  uint32_t duty = (uint32_t)buzzVol * 1023u / 100u;
  if (!duty) duty = 1;
  uint32_t tone = PASSIVE_PIEZO ? freq : 20000;
  if (!buzzAttached) {
    ledcAttach((uint8_t)BUZZER_PIN, tone, 10);
    buzzAttached = true;
  } else ledcChangeFrequency((uint8_t)BUZZER_PIN, tone, 10);
  ledcWrite((uint8_t)BUZZER_PIN, PASSIVE_PIEZO || buzzVol < 100 ? duty : 1023);
  buzzState = true;
}
inline uint8_t patternFor(AlarmMode mode) {
  return mode == ALARM_BUCKLE ? patBuckle : mode == ALARM_HOOK ? patHook : patManual;
}
inline uint16_t freqFor(AlarmMode mode) {
  return mode == ALARM_BUCKLE ? freqBuckle : mode == ALARM_HOOK ? freqHook : freqManual;
}
inline void patternReset(uint32_t now) {
  buzzPatIdx = 0;
  buzzPatStamp = buzzToggleStamp = buzzAlarmStart = now;
}
inline void serviceBuzzer(AlarmMode mode, uint32_t now) {
  if (mode == ALARM_NONE) { if (buzzState) buzzOff(); return; }
  uint8_t pi = patternFor(mode);
  if (pi >= BUZZ_NPATS) pi = 0;
  if (pi == 0) {
    uint32_t el = now - buzzAlarmStart;
    int32_t iv = el >= 10000 ? 40 : (int32_t)(600 - (el * 560) / 10000);
    if (iv < 40) iv = 40;
    if (now - buzzToggleStamp >= (uint32_t)iv) {
      buzzToggleStamp = now;
      if (buzzState) buzzOff(); else buzzOn(freqFor(mode));
    }
  } else {
    const BuzzerPat& p = BUZZ_PATS[pi];
    if (now - buzzPatStamp >= p.d[buzzPatIdx]) {
      buzzPatStamp = now;
      buzzPatIdx = (buzzPatIdx + 1) % p.n;
      if (buzzPatIdx % 2 == 0) buzzOn(freqFor(mode)); else buzzOff();
    }
  }
}
inline void setAlarmLed(AlarmMode mode) {
  if (LED_PIN < 0) return;
  bool on = mode != ALARM_NONE;
  if (!LED_ACTIVE_HIGH) on = !on;
  digitalWrite(LED_PIN, on ? HIGH : LOW);
}

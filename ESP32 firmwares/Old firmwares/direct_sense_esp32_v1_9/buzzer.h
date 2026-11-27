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

// v1.9: in core 3.x pinMode() detaches LEDC from the pin, so v1.8's buzzOff() (ledcWrite then
// pinMode) left buzzAttached true on a detached pin and every later buzzOn() was silent.
// Now: an active buzzer at 100% is plain digital HIGH/LOW; LEDC is used only for PWM volume or a
// passive piezo, and is detached explicitly before the pin goes back to GPIO.
inline void buzzDetach() {
  if (BUZZER_PIN < 0 || !buzzAttached) return;
  ledcDetach((uint8_t)BUZZER_PIN);
  buzzAttached = false;
}
inline void buzzOff() {
  buzzState = false;
  if (BUZZER_PIN < 0) return;
  if (buzzAttached) { ledcWrite((uint8_t)BUZZER_PIN, 0); return; }
  digitalWrite(BUZZER_PIN, LOW);
}
inline void buzzOn(uint16_t freq) {
  if (BUZZER_PIN < 0 || !buzzEnabled || buzzVol == 0) { buzzOff(); return; }
  if (!PASSIVE_PIEZO && buzzVol >= 100) {
    buzzDetach();
    pinMode(BUZZER_PIN, OUTPUT);
    digitalWrite(BUZZER_PIN, HIGH);
    buzzState = true;
    return;
  }
  uint32_t duty = (uint32_t)buzzVol * 1023u / 100u;
  if (!duty) duty = 1;
  uint32_t tone = PASSIVE_PIEZO ? freq : 20000;
  if (!buzzAttached) buzzAttached = ledcAttach((uint8_t)BUZZER_PIN, tone, 10);
  else ledcChangeFrequency((uint8_t)BUZZER_PIN, tone, 10);
  if (buzzAttached) ledcWrite((uint8_t)BUZZER_PIN, duty);
  buzzState = true;
}
// Short confirmation beeps for the power key. Sound regardless of the alarm volume setting, so a
// worker always hears the ON / OFF change. Blocking: only used at power changes.
inline void buzzBeeps(uint8_t count, uint16_t onMs = 120, uint16_t offMs = 120) {
  if (BUZZER_PIN < 0) return;
  buzzDetach();
  pinMode(BUZZER_PIN, OUTPUT);
  for (uint8_t i = 0; i < count; i++) {
    if (i) delay(offMs);
    if (PASSIVE_PIEZO) { tone(BUZZER_PIN, 3000); delay(onMs); noTone(BUZZER_PIN); pinMode(BUZZER_PIN, OUTPUT); }
    else { digitalWrite(BUZZER_PIN, HIGH); delay(onMs); }
    digitalWrite(BUZZER_PIN, LOW);
  }
  buzzState = false;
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

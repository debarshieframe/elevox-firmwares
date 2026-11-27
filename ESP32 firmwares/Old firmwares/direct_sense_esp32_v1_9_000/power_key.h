#pragma once
// Power key SW1 (schematic A19, POWER KEY region).
// The board is powered whenever the cell is connected; ON/OFF is a firmware state.
// SW1 pulls PWR_BTN (GPIO35) to GND, R17 10k pulls it up to 3V3, C17 100 nF filters it. LOW = pressed.
//
//   ON,  press under 1 s : battery LED for 10 s (batt_led.h)
//   ON,  hold 3 s        : log "user OFF", beep twice, send a last report ("power":"OFF") if a server
//                          is set and Wi-Fi is up, then OFF: LEDs, buzzer and Wi-Fi off, ADXL345 in
//                          standby, deep sleep with ext0 wake on GPIO35 LOW.
//   OFF, any press       : the ESP32 wakes and times the press. Released before 3 s: back to sleep.
//                          Held 3 s: ON, one long beep, normal start.
//
// The state is kept in NVS ("power"/"on"), so a software restart, OTA reboot, crash or brownout
// returns to the same state. Connecting the cell (power-on reset) always starts ON, the safer state
// for a worn device; on the classic ESP32 the RESET key (EN) is also a power-on reset, so it starts ON too.
// In OFF the board draws roughly 90 uA (estimate, schematic notes): store units with the cell disconnected.
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include "esp_sleep.h"
#include "pins.h"

const uint32_t POWER_HOLD_MS = 3000;        // hold to switch ON or OFF
const uint32_t BATT_PRESS_MAX_MS = 1000;    // shorter than this shows the battery LED
const uint32_t PWR_DEBOUNCE_MS = 30;
const uint32_t PWR_RELEASE_WAIT_MS = 10000; // longest wait for the key to be released before sleeping
const uint32_t LAST_REPORT_WAIT_MS = 8000;  // longest wait for the last report before sleeping
const bool POWER_ON_AT_CELL_CONNECT = true;

static bool pwrPressed = false, pwrLastRaw = false, pwrLongDone = false, pwrIgnoreUntilRelease = false;
static uint32_t pwrRawAt = 0, pwrPressAt = 0;
static const char* powerOnReason = "restart";

inline bool pwrPressedRaw() { return PWR_BTN_PIN >= 0 && digitalRead(PWR_BTN_PIN) == LOW; }

inline bool powerStoredOn() {
  Preferences p;
  if (!p.begin("power", true)) return true;   // never saved: ON
  bool on = p.getBool("on", true);
  p.end();
  return on;
}
inline void powerStore(bool on) {
  Preferences p;
  if (!p.begin("power", false)) return;
  if (p.getBool("on", !on) != on) p.putBool("on", on);
  p.end();
}

// Everything that draws current goes off, then deep sleep until GPIO35 reads LOW. Never returns.
[[noreturn]] inline void powerSleepNow() {
  if (BUZZER_PIN >= 0) { pinMode(BUZZER_PIN, OUTPUT); digitalWrite(BUZZER_PIN, LOW); }
  ledShutdown();
  Wire.begin(IMU_SDA, IMU_SCL, 400000);
  imuStandby();
  pinMode(HOOK_A_PIN, INPUT); pinMode(HOOK_B_PIN, INPUT);
  // A key still held would wake the chip at once (ext0 is level-triggered).
  uint32_t t0 = millis(), upAt = 0;
  while ((uint32_t)(millis() - t0) < PWR_RELEASE_WAIT_MS) {
    if (pwrPressedRaw()) upAt = 0;
    else if (!upAt) upAt = millis();
    else if ((uint32_t)(millis() - upAt) >= 50) break;
    delay(5);
  }
  Serial.println("power OFF: deep sleep, hold the power key 3 s to switch ON");
  Serial.flush();
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PWR_BTN_PIN, 0);
  esp_deep_sleep_start();
}

// True when the key stays down until POWER_HOLD_MS after boot. millis() runs from app start, so the
// time the chip took to wake already counts toward the 3 s.
inline bool powerKeyHeldSinceBoot() {
  uint32_t upAt = 0;
  while (millis() < POWER_HOLD_MS) {
    if (pwrPressedRaw()) upAt = 0;
    else if (!upAt) upAt = millis();
    else if ((uint32_t)(millis() - upAt) >= 50) return false;
    delay(5);
  }
  return true;
}

// First thing in setup(). Returns only if the box is ON.
inline void powerBootGate() {
  if (BUZZER_PIN >= 0) { pinMode(BUZZER_PIN, OUTPUT); digitalWrite(BUZZER_PIN, LOW); }
  if (PWR_BTN_PIN < 0) return;
  pinMode(PWR_BTN_PIN, INPUT);   // GPIO35: no internal pull-up, R17 is fitted
  bool wokeByKey = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0;
  bool cellConnected = esp_reset_reason() == ESP_RST_POWERON;
  if (cellConnected && POWER_ON_AT_CELL_CONNECT && !wokeByKey) {
    powerStore(true);
    powerOnReason = "cell connected (power-on reset)";
    pwrIgnoreUntilRelease = pwrPressedRaw();
    return;
  }
  if (powerStoredOn()) {
    pwrIgnoreUntilRelease = pwrPressedRaw();
    return;
  }
  if (!powerKeyHeldSinceBoot()) powerSleepNow();   // short press while OFF: back to sleep
  powerStore(true);
  powerOnReason = "power key held 3 s";
  pwrIgnoreUntilRelease = true;                    // this press is spent
  buzzBeeps(1, 300);
}

inline void powerTurnOff() {
  logEvent("POWER OFF: power key held 3 s (user OFF). Monitoring stops until the key is held 3 s again");
  powerStore(false);
  buzzOff();
  buzzBeeps(2);
  ledShutdown();
  // Last report: the report task picks up the kick within 1 s and posts with "power":"OFF".
  if (WiFi.status() == WL_CONNECTED && elevox_report::cfg.url[0]) {
    uint32_t before = elevox_report::reports, t0 = millis();
    elevox_report::powerState = "OFF";
    elevox_report::kick = true;
    while (elevox_report::reports == before && (uint32_t)(millis() - t0) < LAST_REPORT_WAIT_MS) delay(20);
    Serial.printf("last report: %s (HTTP %d)\n", elevox_report::reports != before ? "sent" : "timed out", (int)elevox_report::lastStatus);
  }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  powerSleepNow();
}

// Call every loop pass while ON.
inline void powerKeyService(uint32_t now) {
  if (PWR_BTN_PIN < 0) return;
  bool raw = pwrPressedRaw();
  if (raw != pwrLastRaw) { pwrLastRaw = raw; pwrRawAt = now; }
  if ((uint32_t)(now - pwrRawAt) >= PWR_DEBOUNCE_MS && raw != pwrPressed) {
    pwrPressed = raw;
    if (pwrPressed) { pwrPressAt = now; pwrLongDone = false; }
    else if (pwrIgnoreUntilRelease) pwrIgnoreUntilRelease = false;
    else if (!pwrLongDone && (uint32_t)(now - pwrPressAt) < BATT_PRESS_MAX_MS) {
      battLedShow();
      if (battOk) logEvent("power key: battery %d%% (%.2f V), LED %s for 10 s", battPercent, battV, battLedColorName());
      else logEvent("power key: no battery reading on GPIO%d", BATT_PIN);
    }
  }
  if (pwrPressed && !pwrIgnoreUntilRelease && !pwrLongDone && (uint32_t)(now - pwrPressAt) >= POWER_HOLD_MS) {
    pwrLongDone = true;
    powerTurnOff();
  }
}

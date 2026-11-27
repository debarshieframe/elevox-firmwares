#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
// Pin map for the old harness on a classic ESP32.
// Hooks are GPIO 12 (A) and GPIO 14 (B). Buckles, the LED and the buzzer stay unset
// until those wires are confirmed. An unset hook fails the check. An unset buckle, LED
// or buzzer is "not fitted" and does not stop sensing.
// GPIO 12 is the MTDI strap. The 100 kΩ bleed holds it LOW at reset, which is what a
// 3.3 V flash module needs. It is allowed on a hook only. Do not hold it HIGH across a reboot.
//
// GPIO 12 in TOUCH mode (sensing mode 3): the hook cannot hold MTDI HIGH at reset.
// - The ESP32 datasheet samples the straps only at a system reset: power-on (and EN), brownout, RTC
//   watchdog. That reset also stops the touch peripheral and returns GPIO 12 to its reset state: input
//   with the internal pull-down (about 45 kΩ) on, in parallel with the 100 kΩ bleed. A software restart,
//   panic or task watchdog (SW_CPU_RESET) does not sample the straps again.
// - Even while it runs, the touch peripheral drives the pad only between 0.5 V and 1.7 V (arduino-esp32
//   3.3 default; V_IH is about 2.5 V). The hook electrode is a capacitor (hook and wire, about 100 pF):
//   through 100 kΩ || 45 kΩ it is LOW within microseconds, long before the strap is sampled.
// - Hand, body and grounded metal are no DC source. A body carries mains hum only through about 100 pF,
//   which the bleed shorts to millivolts. A floating battery box has no DC path to anything it touches.
// - Only a hook touching a live DC conductor above about 2.5 V relative to board GND at the moment of a
//   chip reset (a 3.3 V or 5 V rail, a battery terminal) could hold it HIGH. The flash would then run at
//   1.8 V and the board would not boot until the hook is removed; it cannot damage the board or the flash.
// - To remove the risk for good, burn the flash-voltage eFuse (espefuse.py set_flash_voltage 3.3V). It is
//   one-way and makes GPIO 12 an ordinary pin. Check the module is a 3.3 V flash part first.
//
// GPIO 34-39 are input-only. A buckle may use one, but the ESP32 has no internal pull-up there:
// fit an external pull-up to 3V3 so a broken wire still reads open and alarms.

const int HOOK_A_PIN = 12;
const int HOOK_B_PIN = 14;
const int BUCKLE_PINS[3] = {-1, -1, -1};
const int LED_PIN = -1;
const int LED_ACTIVE_HIGH = 1;   // 1: LED on while an alarm is active
const int BUZZER_PIN = -1;
const int PASSIVE_PIEZO = 0;     // 0: active buzzer (DC / PWM). 1: passive piezo (tone)
const int BATT_PIN = -1;         // ADC1 pin through a divider, or -1 if not fitted
const float BATT_DIVIDER = 2.0f; // (top + bottom) / bottom. 100k/100k = 2.0
const float BATT_CAL = 1.000f;
// USB 5 V sense for /data power_source: an ADC1 pin through a divider from USB VBUS, taken on the USB
// side of any diode or power path (a boost converter on the 5 V pin would read as USB). -1 if not fitted.
// Without it power_source stays UNKNOWN: the battery divider alone cannot see whether USB is plugged in.
const int VBUS_SENSE_PIN = -1;
const float VBUS_DIVIDER = 2.0f; // (top + bottom) / bottom. 100k/100k = 2.0, 5 V reads 2.5 V
const int IMU_SDA = 21;
const int IMU_SCL = 22;

struct PinReport {
  bool ok;
  bool buckleExt[3];
  char text[240];
};

inline bool pinIsStrappingOrReserved(int pin) {
  if (pin < 0 || pin > 39) return true;
  if (pin == 0 || pin == 2 || pin == 5 || pin == 12 || pin == 15) return true; // boot straps
  if (pin >= 6 && pin <= 11) return true; // flash
  if (pin == 1 || pin == 3) return true;  // USB serial
  if (pin == IMU_SDA || pin == IMU_SCL) return true;
  return false;
}

inline bool pinIsInputOnly(int pin) { return pin >= 34 && pin <= 39; }

inline PinReport checkPins() {
  PinReport r = {};
  r.ok = true;
  r.text[0] = 0;
  auto add = [&](const char* msg) {
    size_t n = strlen(r.text);
    if (n && n + 2 < sizeof(r.text)) { r.text[n++] = ';'; r.text[n++] = ' '; r.text[n] = 0; }
    strncat(r.text, msg, sizeof(r.text) - strlen(r.text) - 1);
  };
  char line[72];
  struct Item { const char* role; int pin; bool output; int buckleIndex; };
  Item items[7] = {
    {"hook A", HOOK_A_PIN, true, -1},
    {"hook B", HOOK_B_PIN, true, -1},
    {"LED", LED_PIN, true, -1},
    {"buzzer", BUZZER_PIN, true, -1},
    {"buckle 1", BUCKLE_PINS[0], false, 0},
    {"buckle 2", BUCKLE_PINS[1], false, 1},
    {"buckle 3", BUCKLE_PINS[2], false, 2},
  };
  for (uint8_t i = 0; i < 7; i++) {
    int pin = items[i].pin;
    if (pin < 0) {
      if (i < 2) { snprintf(line, sizeof(line), "%s pin is not set", items[i].role); add(line); r.ok = false; }
      else { snprintf(line, sizeof(line), "%s is not fitted", items[i].role); add(line); }
      continue;
    }
    if (pin == 12 && i < 2) {
      add("hook GPIO12 must stay LOW at reset (100k bleed to GND; touch mode cannot hold it HIGH)");
    } else if (pinIsStrappingOrReserved(pin)) {
      snprintf(line, sizeof(line), "%s GPIO%d is strapping, flash, serial or I2C", items[i].role, pin);
      add(line); r.ok = false; continue;
    }
    if (items[i].output && pinIsInputOnly(pin)) {
      snprintf(line, sizeof(line), "%s GPIO%d is input-only", items[i].role, pin);
      add(line); r.ok = false; continue;
    }
    if (!items[i].output && pinIsInputOnly(pin)) {
      r.buckleExt[items[i].buckleIndex] = true;
      snprintf(line, sizeof(line), "%s GPIO%d needs an external pull-up to 3V3", items[i].role, pin);
      add(line);
    }
    for (uint8_t k = 0; k < i; k++) if (items[k].pin == pin) {
      snprintf(line, sizeof(line), "%s and %s both use GPIO%d", items[k].role, items[i].role, pin);
      add(line); r.ok = false;
    }
  }
  if (BATT_PIN >= 0) {
    for (uint8_t i = 0; i < 7; i++) if (items[i].pin == BATT_PIN) {
      snprintf(line, sizeof(line), "battery GPIO%d collides with %s", BATT_PIN, items[i].role);
      add(line); r.ok = false;
    }
  }
  if (VBUS_SENSE_PIN >= 0) {
    bool clash = VBUS_SENSE_PIN == BATT_PIN;
    for (uint8_t i = 0; i < 7; i++) if (items[i].pin == VBUS_SENSE_PIN) clash = true;
    if (clash || VBUS_SENSE_PIN < 32) {
      snprintf(line, sizeof(line), "USB sense GPIO%d %s", VBUS_SENSE_PIN, clash ? "collides with another pin" : "is not an ADC1 pin (32-39)");
      add(line); r.ok = false;
    }
  }
  if (r.ok && !r.text[0]) snprintf(r.text, sizeof(r.text), "pins ok");
  return r;
}

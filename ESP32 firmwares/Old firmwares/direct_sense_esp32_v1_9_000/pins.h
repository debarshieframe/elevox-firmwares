#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
// Pin map for the Elevox ESP32 Harness Node, schematic rev A19 (ESP32-WROOM-32UE).
//
//   Net                    GPIO        Region
//   TOUCH_A / TOUCH_B      12 / 14     HOOKS (D2/D3 ESD clamps only)
//   BKL1 / BKL2 / BKL3     13 / 16 / 27 BUCKLES (reed to GND, INPUT_PULLUP, HIGH = open)
//   SDA / SCL              21 / 22     IMU (ADXL345 at 0x53)
//   ACC_INT1 / ACC_INT2    26 / 32     IMU (inputs, not used yet: the FIFO is polled)
//   PWR_BTN                35          POWER KEY (R17 10k pull-up, LOW = pressed, RTC wake pin)
//   LED_R / LED_G / LED_B  18 / 19 / 23 BATT LED (common anode on 3V3, active LOW)
//   BUZ                    25          BUZZER (NPN Q1, active buzzer on VO, HIGH = sound)
//   VBAT_SNS               34          PROG / VBAT (R3/R4 100k/100k, divider 2.0)
//   GAS_EN / AO / DO       17 / 36 / 39 GAS header J5: not used by this firmware (R8 keeps it off)
//
// GPIO 12 is the MTDI strap. Burn the flash-voltage eFuse once per board
// (espefuse.py set_flash_voltage 3.3V) so a touched hook can never block startup.
// In TOUCH mode the touch peripheral cannot hold MTDI HIGH at reset anyway (see v1.8 notes).
//
// GPIO 34-39 are input-only and have no internal pull-up. PWR_BTN has R17; VBAT_SNS is driven
// by R3/R4.

const int HOOK_A_PIN = 12;
const int HOOK_B_PIN = 14;
const int BUCKLE_PINS[3] = {13, 16, 27};
const int LED_PIN = -1;          // single alarm LED: not fitted on A19 (D7 is the battery RGB LED)
const int LED_ACTIVE_HIGH = 1;
const int BUZZER_PIN = 25;
const int PASSIVE_PIEZO = 0;     // 0: active buzzer (BZ1 on VO). 1: passive piezo (tone)
const int BATT_PIN = 34;         // VBAT_SNS, ADC1
const float BATT_DIVIDER = 2.0f; // R3/R4 100k/100k 1%
const float BATT_CAL = 1.000f;   // default gain; the per-board value from "cal <mV>" is stored in NVS
// USB 5 V sense: not fitted on A19 (the ESP32 does not read the charger). power_source stays UNKNOWN.
const int VBUS_SENSE_PIN = -1;
const float VBUS_DIVIDER = 2.0f;
const int IMU_SDA = 21;
const int IMU_SCL = 22;
const int ACC_INT1_PIN = 26;
const int ACC_INT2_PIN = 32;

const int PWR_BTN_PIN = 35;      // LOW = pressed
const int LED_R_PIN = 18;
const int LED_G_PIN = 19;
const int LED_B_PIN = 23;

struct PinReport {
  bool ok;
  bool buckleExt[3];
  char text[320];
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
  char line[80];
  // required: a pin that is not set fails the check. output: must not be input-only.
  struct Item { const char* role; int pin; bool output; bool required; int buckleIndex; bool adc; };
  const Item items[] = {
    {"hook A", HOOK_A_PIN, true, true, -1, false},
    {"hook B", HOOK_B_PIN, true, true, -1, false},
    {"LED", LED_PIN, true, false, -1, false},
    {"buzzer", BUZZER_PIN, true, false, -1, false},
    {"buckle 1", BUCKLE_PINS[0], false, false, 0, false},
    {"buckle 2", BUCKLE_PINS[1], false, false, 1, false},
    {"buckle 3", BUCKLE_PINS[2], false, false, 2, false},
    {"power key", PWR_BTN_PIN, false, true, -1, false},
    {"LED red", LED_R_PIN, true, false, -1, false},
    {"LED green", LED_G_PIN, true, false, -1, false},
    {"LED blue", LED_B_PIN, true, false, -1, false},
    {"ACC INT1", ACC_INT1_PIN, false, false, -1, false},
    {"ACC INT2", ACC_INT2_PIN, false, false, -1, false},
    {"battery", BATT_PIN, false, false, -1, true},
    {"USB sense", VBUS_SENSE_PIN, false, false, -1, true},
  };
  const uint8_t N = sizeof(items) / sizeof(items[0]);
  for (uint8_t i = 0; i < N; i++) {
    int pin = items[i].pin;
    if (pin < 0) {
      if (items[i].required) { snprintf(line, sizeof(line), "%s pin is not set", items[i].role); add(line); r.ok = false; }
      continue;   // optional and not fitted: nothing to report
    }
    if (pin == 12 && i < 2) {
      add("hook GPIO12 must stay LOW at reset (burn set_flash_voltage 3.3V)");
    } else if (pinIsStrappingOrReserved(pin)) {
      snprintf(line, sizeof(line), "%s GPIO%d is strapping, flash, serial or I2C", items[i].role, pin);
      add(line); r.ok = false; continue;
    }
    if (items[i].output && pinIsInputOnly(pin)) {
      snprintf(line, sizeof(line), "%s GPIO%d is input-only", items[i].role, pin);
      add(line); r.ok = false; continue;
    }
    if (items[i].buckleIndex >= 0 && pinIsInputOnly(pin)) {
      r.buckleExt[items[i].buckleIndex] = true;
      snprintf(line, sizeof(line), "%s GPIO%d needs an external pull-up to 3V3", items[i].role, pin);
      add(line);
    }
    if (items[i].adc && pin < 32) {
      snprintf(line, sizeof(line), "%s GPIO%d is not an ADC1 pin (32-39)", items[i].role, pin);
      add(line); r.ok = false;
    }
    for (uint8_t k = 0; k < i; k++) if (items[k].pin == pin) {
      snprintf(line, sizeof(line), "%s and %s both use GPIO%d", items[k].role, items[i].role, pin);
      add(line); r.ok = false;
    }
  }
  if (r.ok && !r.text[0]) snprintf(r.text, sizeof(r.text), "pins ok");
  return r;
}

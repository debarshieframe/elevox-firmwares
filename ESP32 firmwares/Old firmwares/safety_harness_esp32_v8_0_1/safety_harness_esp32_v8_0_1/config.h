#pragma once
#if __has_include("config.local.h")
#include "config.local.h"
#endif
#ifndef SBOX_WIFI_SSID
#define SBOX_WIFI_SSID ""
#endif
#ifndef SBOX_WIFI_PASSWORD
#define SBOX_WIFI_PASSWORD ""
#endif
#ifndef SBOX_DEVICE_ID
#define SBOX_DEVICE_ID "SBOX-2026-6265"
#endif

// ---------------- ESP32-WROOM-32U pin map ----------------
// Override any of these in config.local.h. Do not use GPIO6-11 (module flash).
// Lanyard hooks: must be GPIO 0-31 (fast register sensing) and bidirectional.
// GPIO12 is a boot strapping pin (flash voltage). It must read LOW at reset:
// anything that pulls it HIGH during boot stops a WROOM-32U from starting.
#ifndef HOOK_A_PIN_CFG
#define HOOK_A_PIN_CFG 12
#endif
#ifndef HOOK_B_PIN_CFG
#define HOOK_B_PIN_CFG 14
#endif
// Buckle switches close to GND; internal pull-ups are enabled. Avoid GPIO34-39 (no pull-ups).
#ifndef BUCKLE1_PIN
#define BUCKLE1_PIN 13
#endif
#ifndef BUCKLE2_PIN
#define BUCKLE2_PIN 16
#endif
#ifndef BUCKLE3_PIN
#define BUCKLE3_PIN 27
#endif
#ifndef LED_PIN
#define LED_PIN 2
#endif
#ifndef LED_ACTIVE_HIGH
#define LED_ACTIVE_HIGH 1
#endif
#ifndef BUZZER_PIN
#define BUZZER_PIN 25
#endif
// Battery: ADC1 pin only (ADC2 cannot be read while Wi-Fi runs). -1 disables.
// BATT_DIVIDER = (Rtop+Rbottom)/Rbottom. 2.0 = 100k/100k. Pin voltage must stay under ~3.1 V.
#ifndef BATT_PIN
#define BATT_PIN 34
#endif
#ifndef BATT_DIVIDER
#define BATT_DIVIDER 2.0f
#endif
#ifndef BATT_CAL
#define BATT_CAL 1.0f
#endif

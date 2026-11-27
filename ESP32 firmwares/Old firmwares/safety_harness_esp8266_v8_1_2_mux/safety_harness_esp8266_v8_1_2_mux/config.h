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
#ifndef SBOX_SCHEMATIC_PINOUT
#define SBOX_SCHEMATIC_PINOUT 0
#endif
// Lanyard inputs (v8.1.2): one resistor in parallel with a capacitor from each input to board GND.
// Resistor fitted on input 1..4 (mux channels 0..3), in ohms:
#ifndef SBOX_LANYARD_R0_OHM
#define SBOX_LANYARD_R0_OHM 10000UL
#endif
#ifndef SBOX_LANYARD_R1_OHM
#define SBOX_LANYARD_R1_OHM 22000UL
#endif
#ifndef SBOX_LANYARD_R2_OHM
#define SBOX_LANYARD_R2_OHM 47000UL
#endif
#ifndef SBOX_LANYARD_R3_OHM
#define SBOX_LANYARD_R3_OHM 220000UL
#endif
// Capacitor fitted on every input, in pF, and the estimated stray capacitance of mux + pin + wiring.
#ifndef SBOX_LANYARD_CAP_PF
#define SBOX_LANYARD_CAP_PF 200
#endif
#ifndef SBOX_LANYARD_STRAY_PF
#define SBOX_LANYARD_STRAY_PF 35
#endif
// HOOKED = value at least this many percent below that input's free baseline, held for 1 s.
#ifndef SBOX_LANYARD_DROP_PCT
#define SBOX_LANYARD_DROP_PCT 30
#endif
// 1 = an input tied straight to GND (value at the floor) is a FAULT instead of HOOKED.
#ifndef SBOX_LANYARD_SHORT_IS_FAULT
#define SBOX_LANYARD_SHORT_IS_FAULT 0
#endif
// 1 = bench measurement: no channel is required (buzzer quiet), Serial prints every 250 ms, and the calculated
// value may stand in for a missing baseline. MUST be 0 for real use.
#ifndef SBOX_BENCH_MODE
#define SBOX_BENCH_MODE 0
#endif

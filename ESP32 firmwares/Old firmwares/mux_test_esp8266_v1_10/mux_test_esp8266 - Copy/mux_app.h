#pragma once
#include <Arduino.h>
#include <stdarg.h>

extern const char* FIRMWARE_VERSION;

const uint8_t MUX_CHANNELS = 4;
const uint8_t MAX_SAMPLES = 64;
const uint32_t CYCLES_PER_US = F_CPU / 1000000;
enum Mode : uint8_t { MODE_FALL = 0, MODE_RISE = 1 };
const uint16_t RISE_CEIL_US_DEFAULT = 200, FALL_CEIL_US_DEFAULT = 10000;

// Direct RC sense pins (no 4051): CH0=D1, CH1=D2, CH2=D5, CH3=D7
extern const int SENSE_PINS[MUX_CHANNELS];
extern const char* const SENSE_PIN_NAMES[MUX_CHANNELS];

struct Settings {
  uint8_t mode = MODE_RISE, samples = 16, windowMs = 20;
  bool median = true, emaOn = false;
  uint8_t alphaPct = 20, bandPct = 10;
  uint16_t ceilUs = RISE_CEIL_US_DEFAULT;
  uint16_t contactPct = 60;
  uint8_t lockCh = 255;
};

struct Event {
  uint32_t id, ms;
  char text[72];
};

struct Channel {
  uint32_t buf[MAX_SAMPLES];
  uint8_t count = 0, finite = 0, sat = 0;
  uint32_t nextDue = 0;
  bool valid = false;
  float frameValue = 0, value = 0, ema = -1;
  uint32_t p2p = 0;
  uint8_t timeouts = 0, n = 0;
  uint32_t seq = 0;
  unsigned long lastFlip = 0;
  uint32_t aggFrames = 0, aggSamples = 0, aggTimeouts = 0;
  float aggMin = 0, aggMax = 0;
  double aggSum = 0;
};

extern Settings cfg;
extern uint32_t settingsRev;
extern Channel chans[MUX_CHANNELS];
extern float baseline[MUX_CHANNELS];
extern uint32_t samplesPerSec;

#define EVENT_SLOTS 48
extern Event events[EVENT_SLOTS];
extern uint32_t eventCount;

void logEvent(const char* fmt, ...);
void applyPinMode();
void resetReadings();
void parkSensePins();

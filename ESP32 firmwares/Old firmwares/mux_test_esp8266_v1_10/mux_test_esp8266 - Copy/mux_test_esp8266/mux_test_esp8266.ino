// mux-test v1.17: no multiplexer — D1/D2/D5/D7 each have their own R‖C to GND.
// Sampling is the same RISE/FALL cycle timing as the earlier mux-test firmware;
// /data JSON and the live dashboard stay in the v1.16 shape.
// Edit UI: index.html → python tools/embed_html.py → compile.
#include <ESP8266WiFi.h>
#include <stdarg.h>
#include "mux_app.h"
#include "api.h"

const char* FIRMWARE_VERSION = "mux-test-v1.17";

// NodeMCU labels → GPIO: D1=5, D2=4, D5=14, D7=13
const int SENSE_PINS[MUX_CHANNELS] = {5, 4, 14, 13};
const char* const SENSE_PIN_NAMES[MUX_CHANNELS] = {"D1", "D2", "D5", "D7"};
const int CHARGE_US = 50, DISCHARGE_US = 20;
const uint32_t SENSE_START_MS = 2000;

Settings cfg;
uint32_t settingsRev = 1;
Event events[EVENT_SLOTS];
uint32_t eventCount = 0;
Channel chans[MUX_CHANNELS];
float baseline[MUX_CHANNELS] = {0, 0, 0, 0};
uint8_t nextChannel = 0;
uint32_t totalSamples = 0, samplesPerSec = 0;
unsigned long rateStamp = 0;

void logEvent(const char* fmt, ...) {
  Event& e = events[eventCount % EVENT_SLOTS];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(e.text, sizeof(e.text), fmt, ap);
  va_end(ap);
  for (char* p = e.text; *p; p++)
    if (*p == '"' || *p == '\\') *p = '\'';
  e.ms = millis();
  e.id = ++eventCount;
  Serial.printf("[EVENT %u] %u ms: %s\n", e.id, e.ms, e.text);
}

inline uint32_t pinMask(uint8_t ch) { return 1u << SENSE_PINS[ch]; }

void parkSensePins() {
  for (uint8_t i = 0; i < MUX_CHANNELS; i++) {
    const uint32_t m = pinMask(i);
    GPOC = m;
    GPES = m;
  }
}

void applyPinMode() {
  for (uint8_t i = 0; i < MUX_CHANNELS; i++)
    pinMode(SENSE_PINS[i], cfg.mode == MODE_RISE ? INPUT_PULLUP : INPUT);
  parkSensePins();
}

void resetReadings() {
  for (uint8_t c = 0; c < MUX_CHANNELS; c++) {
    chans[c] = Channel();
    baseline[c] = 0;
  }
  nextChannel = 0;
}

// Same FALL sample as older mux-test / Elevox discharge timing, but on one sense pin.
uint32_t IRAM_ATTR sampleFall(uint8_t ch, uint32_t ceil) {
  const uint32_t m = pinMask(ch);
  GPOS = m;
  GPES = m;
  delayMicroseconds(CHARGE_US);
  uint32_t start = ESP.getCycleCount(), current = start;
  GPEC = m;
  while ((GPI & m) && (current - start < ceil)) current = ESP.getCycleCount();
  GPOC = m;
  GPES = m;
  return current - start;
}

// Same RISE sample as older mux-test: empty, release onto internal pull-up, time the rise.
uint32_t IRAM_ATTR sampleRise(uint8_t ch, uint32_t ceil) {
  const uint32_t m = pinMask(ch);
  GPOC = m;
  GPES = m;
  delayMicroseconds(DISCHARGE_US);
  noInterrupts();
  uint32_t start = ESP.getCycleCount(), current = start;
  GPEC = m;
  while (!(GPI & m) && (current - start < ceil)) current = ESP.getCycleCount();
  interrupts();
  GPOC = m;
  GPES = m;
  return current - start;
}

void finishFrame(uint8_t i) {
  Channel& c = chans[i];
  bool was = c.valid;
  c.n = c.count;
  c.timeouts = cfg.mode == MODE_RISE ? c.sat : c.count - c.finite;
  c.valid = c.finite > 0;
  c.aggSamples += c.count;
  c.aggTimeouts += c.timeouts;
  if (c.valid) {
    uint32_t* b = c.buf;
    uint8_t f = c.finite;
    for (uint8_t k = 1; k < f; k++) {
      uint32_t v = b[k];
      int j = k - 1;
      while (j >= 0 && b[j] > v) {
        b[j + 1] = b[j];
        j--;
      }
      b[j + 1] = v;
    }
    c.p2p = b[f - 1] - b[0];
    if (cfg.median)
      c.frameValue = (f & 1) ? (float)b[f / 2] : (b[f / 2 - 1] + b[f / 2]) / 2.0f;
    else {
      uint64_t t = 0;
      for (uint8_t k = 0; k < f; k++) t += b[k];
      c.frameValue = (float)t / f;
    }
    c.ema = (!cfg.emaOn || c.ema < 0) ? c.frameValue : c.ema + (cfg.alphaPct / 100.0f) * (c.frameValue - c.ema);
    c.value = cfg.emaOn ? c.ema : c.frameValue;
    if (!c.aggFrames) {
      c.aggMin = c.aggMax = c.value;
    }
    if (c.value < c.aggMin) c.aggMin = c.value;
    if (c.value > c.aggMax) c.aggMax = c.value;
    c.aggSum += c.value;
    c.aggFrames++;
  }
  if (was != c.valid && millis() - c.lastFlip >= 1000) {
    c.lastFlip = millis();
    logEvent(c.valid ? "ch%u valid again (%u/%u samples finished)" : "ch%u all %u samples timed out", i,
             c.valid ? c.finite : c.count, c.count);
  }
  c.seq++;
  c.count = c.finite = c.sat = 0;
}

void advanceSensing() {
  if (millis() < SENSE_START_MS) return;
  if (!apiSensingAllowed()) return;
  if (cfg.lockCh < MUX_CHANNELS) nextChannel = cfg.lockCh;
  uint8_t ch = nextChannel;
  Channel& c = chans[ch];
  uint32_t now = micros();
  if ((int32_t)(now - c.nextDue) < 0) return;
  uint32_t spacing = cfg.windowMs ? (uint32_t)cfg.windowMs * 1000 / cfg.samples : 0;
  c.nextDue = ((int32_t)(now - c.nextDue) > (int32_t)spacing) ? now + spacing : c.nextDue + spacing;
  nextChannel = (nextChannel + 1) % MUX_CHANNELS;

  // Other channels stay parked LOW (shield) while this pin is sampled.
  uint32_t ceil = (uint32_t)cfg.ceilUs * CYCLES_PER_US;
  uint32_t cycles = cfg.mode == MODE_RISE ? sampleRise(ch, ceil) : sampleFall(ch, ceil);
  c.count++;
  if (cfg.mode == MODE_RISE) {
    if (cycles >= ceil) {
      cycles = ceil;
      c.sat++;
    }
    c.buf[c.finite++] = cycles;
  } else if (cycles < ceil)
    c.buf[c.finite++] = cycles;
  totalSamples++;
  if (c.count >= cfg.samples) finishFrame(ch);

  static unsigned long lastLog = 0;
  if (millis() - lastLog >= 500) {
    lastLog = millis();
    Serial.printf("[SENSE %s]", cfg.mode == MODE_RISE ? "RISE" : "FALL");
    for (uint8_t i = 0; i < MUX_CHANNELS; i++)
      Serial.printf(" %s=%.2f(p2p %u, to %u/%u)", SENSE_PIN_NAMES[i], chans[i].valid ? chans[i].value : -1.0f,
                    chans[i].p2p, chans[i].timeouts, chans[i].n);
    Serial.printf("\n");
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("==================================================");
  Serial.printf("%s starting (serial 115200 baud)\n", FIRMWARE_VERSION);
  Serial.printf("chip %06x, reset: %s, free heap %u\n", ESP.getChipId(), ESP.getResetReason().c_str(),
                ESP.getFreeHeap());
  Serial.println("Pins: CH0=D1/GPIO5, CH1=D2/GPIO4, CH2=D5/GPIO14, CH3=D7/GPIO13 — no mux, no A0");
  Serial.println("Each pin: R‖C to GND. Same RISE/FALL sampling as older mux-test.");
  Serial.println("If you can read this, the sketch is running.");
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, HIGH);
  applyPinMode();
  logEvent("boot %s, reset: %s", FIRMWARE_VERSION, ESP.getResetReason().c_str());

  apiBegin(ESP.getChipId());
  Serial.println("==================================================");
}

void loop() {
  apiLoop();
  uint8_t clients = WiFi.softAPgetStationNum();
  apiOnStationCount(clients);
  if (clients) apiPumpNetwork(12);
  advanceSensing();
  if (clients) apiPumpNetwork(8);

  unsigned long now = millis();
  static unsigned long ledStamp = 0;
  static bool ledOn = false;
  if (now - ledStamp >= (clients ? 120UL : 600UL)) {
    ledStamp = now;
    ledOn = !ledOn;
    digitalWrite(LED_BUILTIN, ledOn ? LOW : HIGH);
  }
  static unsigned long netStamp = 0;
  if (now - netStamp >= 3000) {
    netStamp = now;
    Serial.printf("[NET] ssid=%s ap=%s clients=%u ip=%s sense=%s heap=%u up=%lus\n", apiApSsid(),
                  apiApUp() ? "UP" : "DOWN", clients, WiFi.softAPIP().toString().c_str(),
                  apiSensingAllowed() ? "on" : "paused", ESP.getFreeHeap(), now / 1000);
  }
  if (now - rateStamp >= 1000) {
    samplesPerSec = totalSamples * 1000 / (now - rateStamp);
    totalSamples = 0;
    rateStamp = now;
    static uint8_t lastClients = 0;
    if (clients != lastClients) {
      logEvent("hotspot clients: %u", clients);
      lastClients = clients;
    }
    static uint32_t minHeap = UINT32_MAX;
    uint32_t heap = ESP.getFreeHeap();
    if (heap < 8000 && heap < minHeap) logEvent("low heap: %u bytes", heap);
    if (heap < minHeap) minHeap = heap;
  }
  yield();
}

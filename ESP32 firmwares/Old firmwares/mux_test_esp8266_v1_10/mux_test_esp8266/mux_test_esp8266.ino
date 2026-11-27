// mux-test v1.16: 4051 mux — A=D2, B=D3, COM=D1; no A0. 22 nF on 3V3–GND recommended.
// Edit UI: index.html → python tools/embed_html.py → compile.
#include <ESP8266WiFi.h>
#include <stdarg.h>
#include "mux_app.h"
#include "api.h"

const char* FIRMWARE_VERSION = "mux-test-v1.16";
const int MUX_COM_PIN = 5, MUX_A_PIN = 4, MUX_B_PIN = 0;  // D1 COM, D2 A (pin11), D3 B (pin10)
const uint32_t COM_MASK = 1u << 5;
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
uint32_t selFaultA = 0, selFaultB = 0;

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

inline void holdComLow() {
  GPOC = COM_MASK;
  GPES = COM_MASK;
}
void applyPinMode() {
  pinMode(MUX_COM_PIN, cfg.mode == MODE_RISE ? INPUT_PULLUP : INPUT);
  holdComLow();
}
void selectChannel(uint8_t ch) {
  // Same idea as bitRead(channel, n) on 4051 S0/S1/S2 — we only drive A and B;
  // select C (4051 pin 9) is hardwired to GND, so only channels 0..3 (X0..X3).
  digitalWrite(MUX_A_PIN, bitRead(ch, 0));  // S0 / pin 11 → D2
  digitalWrite(MUX_B_PIN, bitRead(ch, 1));  // S1 / pin 10 → D3
  delayMicroseconds(200);                    // let the mux + R‖C node settle
  uint32_t diff = GPI ^ GPO;
  if (diff & (1u << MUX_A_PIN)) {
    if (!selFaultA++) logEvent("D2 (A) reads opposite of what is driven: short on the A line");
  }
  if (diff & (1u << MUX_B_PIN)) {
    if (!selFaultB++) logEvent("D3 (B) reads opposite of what is driven: short on the B line");
  }
}
void resetReadings() {
  for (uint8_t c = 0; c < MUX_CHANNELS; c++) {
    chans[c] = Channel();
    baseline[c] = 0;
  }
  nextChannel = 0;
}

uint32_t IRAM_ATTR sampleFall(uint32_t ceil) {
  GPOS = COM_MASK;
  delayMicroseconds(CHARGE_US);
  uint32_t start = ESP.getCycleCount(), current = start;
  GPEC = COM_MASK;
  while ((GPI & COM_MASK) && (current - start < ceil)) current = ESP.getCycleCount();
  holdComLow();
  return current - start;
}
uint32_t IRAM_ATTR sampleRise(uint32_t ceil) {
  holdComLow();
  delayMicroseconds(DISCHARGE_US);
  noInterrupts();
  uint32_t start = ESP.getCycleCount(), current = start;
  GPEC = COM_MASK;
  while (!(GPI & COM_MASK) && (current - start < ceil)) current = ESP.getCycleCount();
  interrupts();
  holdComLow();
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

  selectChannel(ch);
  uint32_t ceil = (uint32_t)cfg.ceilUs * CYCLES_PER_US;
  uint32_t cycles = cfg.mode == MODE_RISE ? sampleRise(ceil) : sampleFall(ceil);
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
    Serial.printf("[MUX %s]", cfg.mode == MODE_RISE ? "RISE" : "FALL");
    for (uint8_t i = 0; i < MUX_CHANNELS; i++)
      Serial.printf(" ch%u=%.2f(p2p %u, to %u/%u)", i, chans[i].valid ? chans[i].value : -1.0f, chans[i].p2p,
                    chans[i].timeouts, chans[i].n);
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
  Serial.println("Pins: A=D2/GPIO4 (4051.11), B=D3/GPIO0 (4051.10), COM=D1/GPIO5 (4051.3) — no A0");
  Serial.println("If you can read this, the sketch is running.");
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, HIGH);
  pinMode(MUX_A_PIN, OUTPUT);
  pinMode(MUX_B_PIN, OUTPUT);
  applyPinMode();
  selectChannel(0);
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

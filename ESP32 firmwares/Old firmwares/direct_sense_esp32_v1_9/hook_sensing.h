#pragma once
// Discharge sensing for the old harness: 100 kΩ bleed to GND, no pull-up.
// Charge the node HIGH, release it, and time the fall. The idle hook is the guard
// (driven HIGH in v6-high, LOW in the low modes). The A-B link is a separate rise measurement.
// Timing loops run from IRAM and read the GPIO registers directly. Interrupts are off only
// while one edge is being timed.
// TOUCH reads the ESP32 touch peripheral instead (touchRead, lower count = more capacitance, 0 = grounded
// metal). The hooks alternate one read per tick, so each hook is read every 1/sampleHz s. One sample
// combines the reads that span a whole 20 ms mains cycle (sampleHz / 50 reads, 8 at 400/s), so every
// phase of the 50 Hz hum is in it. The median/mean setting picks how: median by default, because hum
// only pushes counts up (metal clips at 0) and a mean would turn spikes into a steady offset; mean is
// the plain average. A frame is ceil(samples / reads-per-cycle) such samples (3 at the defaults, 60 ms)
// and its value is their median or mean. A read more than 2 ms late drops the cycle in progress, so a
// blocked loop cannot bunch reads into one part of the cycle. The touch driver settings are the core
// defaults: the bench captures (free about 26) used the same core, so the count scale is unchanged.
#include <Arduino.h>
#include <string.h>
#include "soc/gpio_reg.h"
#include "esp_attr.h"

const uint32_t MUTUAL_CEIL = 36000; // was 12000 ESP8266 cycles at 80 MHz
const int MUTUAL_SAMPLES = 12;
const int CHARGE_US = 50;
const int MUTUAL_GAP_US = 400;
const uint8_t MAX_HOOK_SAMPLES = 64;
const uint32_t CYCLE_CAP = 1000000; // Elevox backend rejects hook readings above this
const uint32_t MAINS_PERIOD_US = 20000; // 50 Hz
const uint32_t TOUCH_LATE_US = 2000;
const uint8_t MAX_TOUCH_READS = 32; // per hook per mains cycle (1600/s)

enum SensingMode : uint8_t { V6_HIGH = 0, LOW_BATCH = 1, LOW_ALTERNATING = 2, TOUCH = 3 };
inline bool validSensingMode(uint8_t value) { return value <= TOUCH; }
inline const char* sensingModeName(SensingMode mode) {
  switch (mode) {
    case V6_HIGH: return "v6-high";
    case LOW_BATCH: return "low-batch";
    case LOW_ALTERNATING: return "low-alternating";
    case TOUCH: return "touch";
    default: return "unknown";
  }
}

struct CapStat {
  uint32_t med, p2p, mean;
  bool valid;
  uint8_t timeouts, count;
  uint32_t readP2p; // TOUCH: spread of the single touchRead() values behind the frame (hum size)
};

struct PinIo {
  volatile uint32_t* in;
  volatile uint32_t* outSet;
  volatile uint32_t* outClr;
  volatile uint32_t* enSet;
  volatile uint32_t* enClr;
  uint32_t mask;
  uint8_t bank;
  int pin;
};

inline bool pinIoInit(PinIo& p, int pin) {
  if (pin < 0 || pin > 39) return false;
  p.pin = pin;
  if (pin < 32) {
    p.in = (volatile uint32_t*)GPIO_IN_REG;
    p.outSet = (volatile uint32_t*)GPIO_OUT_W1TS_REG;
    p.outClr = (volatile uint32_t*)GPIO_OUT_W1TC_REG;
    p.enSet = (volatile uint32_t*)GPIO_ENABLE_W1TS_REG;
    p.enClr = (volatile uint32_t*)GPIO_ENABLE_W1TC_REG;
    p.mask = 1u << pin;
    p.bank = 0;
  } else {
    p.in = (volatile uint32_t*)GPIO_IN1_REG;
    p.outSet = (volatile uint32_t*)GPIO_OUT1_W1TS_REG;
    p.outClr = (volatile uint32_t*)GPIO_OUT1_W1TC_REG;
    p.enSet = (volatile uint32_t*)GPIO_ENABLE1_W1TS_REG;
    p.enClr = (volatile uint32_t*)GPIO_ENABLE1_W1TC_REG;
    p.mask = 1u << (pin - 32);
    p.bank = 1;
  }
  return true;
}

static inline __attribute__((always_inline)) uint32_t cycleCount() {
  uint32_t c;
  __asm__ __volatile__("rsr %0,ccount" : "=a"(c));
  return c;
}
static inline __attribute__((always_inline)) void ioHigh(const PinIo& p) { *p.outSet = p.mask; *p.enSet = p.mask; }
static inline __attribute__((always_inline)) void ioLow(const PinIo& p) { *p.outClr = p.mask; *p.enSet = p.mask; }
static inline __attribute__((always_inline)) void ioRelease(const PinIo& p) { *p.enClr = p.mask; }
static inline __attribute__((always_inline)) bool ioIsHigh(const PinIo& p) { return (*p.in & p.mask) != 0; }

// Charge sensor HIGH, hold the guard, release the sensor, count cycles until it reads LOW.
uint32_t IRAM_ATTR sampleDischarge(const PinIo& sensor, const PinIo& guard, bool guardHigh, uint32_t ceil) {
  ioRelease(sensor);
  if (guardHigh) ioHigh(guard);
  else ioLow(guard);
  ioHigh(sensor);
  delayMicroseconds(CHARGE_US);
  portDISABLE_INTERRUPTS();
  uint32_t start = cycleCount(), now = start;
  ioRelease(sensor);
  while (ioIsHigh(sensor) && (now - start < ceil)) now = cycleCount();
  portENABLE_INTERRUPTS();
  ioRelease(sensor);
  ioRelease(guard);
  return now - start;
}

// Link: wait until both nodes have bled LOW, then drive A HIGH and time B's rise.
// A node that never falls makes the link unknown rather than an instant short.
uint32_t IRAM_ATTR sampleMutual(const PinIo& drive, const PinIo& sense, uint32_t ceil, bool& valid) {
  ioRelease(drive);
  ioRelease(sense);
  uint32_t start = cycleCount();
  while (ioIsHigh(drive) || ioIsHigh(sense)) {
    if (cycleCount() - start >= ceil) { valid = false; return ceil; }
  }
  portDISABLE_INTERRUPTS();
  ioHigh(drive);
  uint32_t t0 = cycleCount(), t = t0;
  while (!ioIsHigh(sense) && (t - t0 < ceil)) t = cycleCount();
  portENABLE_INTERRUPTS();
  ioRelease(drive);
  ioRelease(sense);
  valid = true;
  return t - t0;
}

class HookEngine {
public:
  bool bind(int pinA, int pinB) {
    ready = pinIoInit(a, pinA) && pinIoInit(b, pinB);
    if (ready) releaseBoth();
    return ready;
  }
  bool bound() const { return ready; }
  void releaseBoth() { if (ready) { ioRelease(a); ioRelease(b); } }
  void beginFrame(SensingMode selected, uint8_t samples, uint32_t ceilCycles, uint16_t sampleHz, bool useMedian) {
    mode = validSensingMode((uint8_t)selected) ? selected : LOW_BATCH;
    need = samples < 1 ? 1 : samples > MAX_HOOK_SAMPLES ? MAX_HOOK_SAMPLES : samples;
    ceil = ceilCycles < 1000 ? 1000 : ceilCycles > CYCLE_CAP ? CYCLE_CAP : ceilCycles;
    nA = nB = satA = satB = nM = 0;
    mutOk = true;
    active = ready;
    startedMs = millis();
    if (ready) releaseBoth();
    if (mode == TOUCH) {
      uint32_t reads = ((uint32_t)sampleHz * MAINS_PERIOD_US + 500000UL) / 1000000UL;
      perCycle = reads < 1 ? 1 : reads > MAX_TOUCH_READS ? MAX_TOUCH_READS : (uint8_t)reads;
      need = (uint8_t)((need + perCycle - 1) / perCycle); // whole mains cycles per frame
      cycleMedian = useMedian;
      accA.lo = accB.lo = UINT32_MAX; accA.hi = accB.hi = 0; accA.n = accB.n = 0;
      nextA = true;
    }
  }
  bool activeFrame() const { return active; }
  bool finished() const { return !active && nM == MUTUAL_SAMPLES && nA == need && nB == need; }
  uint32_t frameStartMs() const { return startedMs; }
  // One hook sample, or one mutual sample once both bursts are full. True when a sample was taken.
  bool step() {
    if (!active || !ready) return false;
    bool needA = nA < need, needB = nB < need;
    if (mode == TOUCH) {
      bool sampleA = nextA;
      nextA = !nextA;
      if (sampleA ? needA : needB) {
        uint32_t value = touchRead(sampleA ? a.pin : b.pin);
        TouchAcc& acc = sampleA ? accA : accB;
        acc.reads[acc.n++] = value;
        if (value < acc.lo) acc.lo = value;
        if (value > acc.hi) acc.hi = value;
        if (acc.n >= perCycle) {
          uint32_t cycleValue = combine(acc.reads, acc.n, cycleMedian);
          if (sampleA) bufA[nA++] = cycleValue;
          else bufB[nB++] = cycleValue;
          acc.n = 0;
        }
      }
      if (nA >= need && nB >= need) { nM = MUTUAL_SAMPLES; mutOk = false; active = false; }
      return true;
    }
    if (needA || needB) {
      bool sampleA = mode == LOW_ALTERNATING ? (needA && (!needB || nA <= nB)) : needA;
      const PinIo& sensor = sampleA ? a : b;
      const PinIo& guard = sampleA ? b : a;
      uint32_t cycles = sampleDischarge(sensor, guard, mode == V6_HIGH, ceil);
      bool sat = cycles >= ceil;
      if (sat) cycles = ceil;
      if (sampleA) { bufA[nA++] = cycles; if (sat) satA++; }
      else { bufB[nB++] = cycles; if (sat) satB++; }
      return true;
    }
    if (nM >= MUTUAL_SAMPLES) { active = false; return false; }
    if (nM) delayMicroseconds(MUTUAL_GAP_US);
    bool ok = false;
    mut[nM] = sampleMutual(a, b, MUTUAL_CEIL, ok);
    if (!ok) mutOk = false;
    nM++;
    if (nM >= MUTUAL_SAMPLES) active = false;
    return true;
  }
  CapStat result(bool hookA, bool useMedian) const {
    const uint32_t* src = hookA ? bufA : bufB;
    uint8_t n = hookA ? nA : nB;
    uint8_t sat = hookA ? satA : satB;
    CapStat stat = {0, 0, 0, false, sat, n, 0};
    if (!n) return stat;
    uint32_t lo = src[0], hi = src[0]; uint64_t sum = src[0];
    for (uint8_t i = 1; i < n; i++) {
      uint32_t v = src[i];
      if (v < lo) lo = v;
      if (v > hi) hi = v;
      sum += v;
    }
    if (useMedian) {
      uint32_t s[MAX_HOOK_SAMPLES];
      memcpy(s, src, n * sizeof(uint32_t));
      for (uint8_t i = 1; i < n; i++) {
        uint32_t v = s[i]; int j = (int)i - 1;
        while (j >= 0 && s[j] > v) { s[j + 1] = s[j]; j--; }
        s[j + 1] = v;
      }
      stat.med = (n & 1) ? s[n / 2] : (s[n / 2 - 1] + s[n / 2]) / 2;
    } else {
      stat.med = (uint32_t)(sum / n);
    }
    if (mode == TOUCH) {
      stat.mean = (uint32_t)(sum / n);
      stat.p2p = hi - lo;
      const TouchAcc& acc = hookA ? accA : accB;
      stat.readP2p = acc.hi >= acc.lo ? acc.hi - acc.lo : 0;
      stat.timeouts = 0;
      if (!useMedian) stat.med = stat.mean;
      stat.valid = true;
      return stat;
    }
    lo = UINT32_MAX; hi = 0; sum = 0; uint8_t finite = 0;
    for (uint8_t i = 0; i < n; i++) if (src[i] < ceil) {
      finite++; sum += src[i];
      if (src[i] < lo) lo = src[i];
      if (src[i] > hi) hi = src[i];
    }
    stat.mean = finite ? (uint32_t)(sum / finite) : 0;
    stat.p2p = finite ? hi - lo : 0;
    uint32_t shown = useMedian ? stat.med : stat.mean;
    stat.med = shown; // callers publish this as the frame value
    bool halfTimedOut = sat > n / 2;
    stat.valid = !halfTimedOut && shown > 0 && shown < ceil;
    return stat;
  }
  uint32_t mutualValue(bool& valid) const {
    valid = false;
    if (!mutOk || nM != MUTUAL_SAMPLES) return MUTUAL_CEIL;
    uint32_t s[MUTUAL_SAMPLES];
    memcpy(s, mut, sizeof(s));
    for (int i = 1; i < MUTUAL_SAMPLES; i++) {
      uint32_t v = s[i]; int j = i - 1;
      while (j >= 0 && s[j] > v) { s[j + 1] = s[j]; j--; }
      s[j + 1] = v;
    }
    valid = true;
    return (s[MUTUAL_SAMPLES / 2 - 1] + s[MUTUAL_SAMPLES / 2]) / 2;
  }
  const PinIo& pinA() const { return a; }
  const PinIo& pinB() const { return b; }
  // TOUCH: drop the mains cycle in progress (a late read would bunch the reads into part of it).
  // Keeps A and B on the same cycles. True when reads were thrown away.
  bool touchDropCycle() {
    if (!active || mode != TOUCH) return false;
    bool partial = accA.n || accB.n || nA != nB;
    accA.n = accB.n = 0;
    nA = nB = nA < nB ? nA : nB;
    nextA = true;
    if (partial) touchDropped++;
    return partial;
  }
  uint8_t touchReadsPerCycle() const { return perCycle; }
  uint8_t touchCyclesPerFrame() const { return need; }
  uint32_t touchCyclesDropped() const { return touchDropped; }

private:
  struct TouchAcc { uint32_t reads[MAX_TOUCH_READS]; uint32_t lo, hi; uint8_t n; };
  // Median (middle pair averaged) or rounded mean of one mains cycle of reads.
  static uint32_t combine(const uint32_t* src, uint8_t n, bool median) {
    if (!median) {
      uint64_t sum = 0;
      for (uint8_t i = 0; i < n; i++) sum += src[i];
      return (uint32_t)((sum + n / 2) / n);
    }
    uint32_t s[MAX_TOUCH_READS];
    memcpy(s, src, n * sizeof(uint32_t));
    for (uint8_t i = 1; i < n; i++) {
      uint32_t v = s[i]; int j = (int)i - 1;
      while (j >= 0 && s[j] > v) { s[j + 1] = s[j]; j--; }
      s[j + 1] = v;
    }
    return (n & 1) ? s[n / 2] : (s[n / 2 - 1] + s[n / 2] + 1) / 2;
  }
  PinIo a = {}, b = {};
  bool ready = false, active = false, mutOk = true, nextA = true, cycleMedian = true;
  SensingMode mode = LOW_BATCH;
  TouchAcc accA = {}, accB = {};
  uint8_t perCycle = 8;
  uint32_t touchDropped = 0;
  uint8_t need = 24, nA = 0, nB = 0, satA = 0, satB = 0, nM = 0;
  uint32_t ceil = 480000, startedMs = 0;
  uint32_t bufA[MAX_HOOK_SAMPLES] = {}, bufB[MAX_HOOK_SAMPLES] = {}, mut[MUTUAL_SAMPLES] = {};
};

// Tick scheduler. sampleHz is per hook. Mutual samples use the same ticks after both bursts.
// Returns true when samples are still due (the loop should not sleep).
class SenseClock {
public:
  HookEngine engine;
  bool frameReady = false;
  uint32_t frameMs = 0;
  uint32_t taken = 0;
  uint32_t nextDueUs() const { return nextTick; }
  bool service(uint16_t sampleHz, SensingMode mode, uint8_t samples, uint32_t ceilCycles, bool useMedian) {
    if (!engine.bound() || frameReady) return frameReady;
    uint32_t interval = 1000000UL / ((uint32_t)sampleHz * 2u);
    if (!interval) interval = 1;
    uint32_t now = micros();
    if (!ticking) { nextTick = now; ticking = true; }
    if (mode == TOUCH && (int32_t)(now - nextTick) > (int32_t)TOUCH_LATE_US) { engine.touchDropCycle(); nextTick = now; }
    if ((int32_t)(now - nextTick) > 20000) nextTick = now;
    uint8_t done = 0;
    while ((int32_t)(micros() - nextTick) >= 0) {
      if (done >= 16) return true;
      if (mode == TOUCH && (int32_t)(micros() - nextTick) > (int32_t)TOUCH_LATE_US) {
        engine.touchDropCycle();
        nextTick = micros();
      }
      if (!engine.activeFrame()) engine.beginFrame(mode, samples, ceilCycles, sampleHz, useMedian);
      engine.step();
      taken++;
      nextTick += interval;
      done++;
      if (engine.finished()) {
        frameMs = millis() - engine.frameStartMs();
        frameReady = true;
        return (int32_t)(micros() - nextTick) >= 0;
      }
    }
    return false;
  }
  void ack() { frameReady = false; }
private:
  uint32_t nextTick = 0;
  bool ticking = false;
};

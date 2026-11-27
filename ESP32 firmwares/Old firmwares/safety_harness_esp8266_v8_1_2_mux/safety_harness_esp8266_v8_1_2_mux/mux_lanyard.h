// 4051 lanyard sensing for safety_harness_esp8266 (v8.1.2-mux): one ID resistor in parallel with a capacitor on
// every lanyard input, both to BOARD GND. Works with a CD4051 or a 74HC4051.
//
// Wiring: 4051 COM(pin3)->D1/GPIO5, A(pin11)->D2/GPIO4, B(pin10)->D3/GPIO0, C(pin9)/INH(pin6)/VEE(pin7)/VSS(pin8)->GND,
//   VDD(pin16)->3.3V with a 22-100 nF capacitor to pin 8. X0..X3 (pins 13,14,15,12) -> lanyard inputs 1..4.
//   Each input: resistor to GND (10k / 22k / 47k / 220k by default) and 200 pF to GND. The hook wire joins the input.
//   No pull-up on COM and nothing on A0. Do NOT use SD1/SD2/SD3 (flash pins). D3/GPIO0 is a boot pin: nothing may
//   hold it LOW at power-up (the 4051 select input does not).
//
// Measurement (one sample): COM is driven LOW 20 us (empties the input), HIGH 20 us (charges the capacitor), then
//   released. The capacitor discharges through the input's resistor and the firmware counts CPU cycles (80 per us)
//   until COM reads LOW. That count is the output value.  cycles ~ 0.93 x R x (C + stray) x 80e6.
//   A scan takes the median of 5 samples per channel. A sample that never falls is stored as the timeout value.
//
// States (per channel, against that channel's own free value, the "baseline"):
//   FAULT_OPEN   value reached the timeout: nothing discharges the input (resistor or lanyard missing)
//   HOOKED       value is at least SBOX_LANYARD_DROP_PCT below the baseline (extra path from the hook to board GND),
//                held for HOOK_CONFIRM_SCANS scans in a row
//   UNHOOKED     anything else, including a value that is higher than the baseline
//   NO_BASELINE  no measured baseline and estimated ones are not allowed (real use); never counts as hooked
//   FAULT_SELECT a mux select line did not read back what was driven
//   FAULT_SHORT  only if SBOX_LANYARD_SHORT_IS_FAULT is 1: value at the floor (input tied straight to GND)
#pragma once
#include <stdint.h>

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
#ifndef SBOX_LANYARD_CAP_PF
#define SBOX_LANYARD_CAP_PF 200
#endif
#ifndef SBOX_LANYARD_STRAY_PF
#define SBOX_LANYARD_STRAY_PF 35     // mux + pin + wiring, estimate
#endif
#ifndef SBOX_LANYARD_DROP_PCT
#define SBOX_LANYARD_DROP_PCT 30     // HOOKED when the value is at least this far below the baseline
#endif
#ifndef SBOX_LANYARD_SHORT_IS_FAULT
#define SBOX_LANYARD_SHORT_IS_FAULT 0
#endif
#ifndef MUX_COM_PIN
#define MUX_COM_PIN 5
#endif
#ifndef MUX_A_PIN
#define MUX_A_PIN 4
#endif
#ifndef MUX_B_PIN
#define MUX_B_PIN 0
#endif

#if defined(F_CPU) && (F_CPU != 80000000L)
#error "Lanyard values are in 80 MHz CPU cycles. Build with CPU Frequency 80 MHz (xtal=80)."
#endif
#if (MUX_A_PIN > 15) || (MUX_B_PIN > 15) || (MUX_COM_PIN > 15)
#error "Mux pins must be GPIO0..GPIO15 (GPIO16 is not on the GPI register)."
#endif
#if (SBOX_LANYARD_DROP_PCT < 10) || (SBOX_LANYARD_DROP_PCT > 90)
#error "SBOX_LANYARD_DROP_PCT must be 10..90."
#endif

static const uint8_t  MUX_CHANNELS     = 4;
static const uint32_t MUX_SETTLE_US    = 5;      // after channel select
static const uint32_t MUX_DISCHARGE_US = 20;
static const uint32_t MUX_CHARGE_US    = 20;
static const uint32_t MUX_TIMEOUT_US   = 150;    // 220k x 235 pF falls in ~48 us; 150 us leaves room for a slower input
static const uint32_t MUX_TIMEOUT_CYCLES = MUX_TIMEOUT_US * 80;
static const uint8_t  MUX_SAMPLES      = 5;      // median of 5 per channel per scan
static const uint32_t LANYARD_SHORT_MAX_CYCLES = 40;   // at or below this the input is tied straight to GND
static const uint8_t  LANYARD_HISTORY  = 8;      // scans averaged when a baseline is captured

static const uint32_t LANYARD_R_OHM[MUX_CHANNELS] = {SBOX_LANYARD_R0_OHM, SBOX_LANYARD_R1_OHM, SBOX_LANYARD_R2_OHM, SBOX_LANYARD_R3_OHM};
static const uint32_t LANYARD_C_TOTAL_PF = (uint32_t)SBOX_LANYARD_CAP_PF + SBOX_LANYARD_STRAY_PF;

// cycles = 0.93 x R x C x 80e6 = R[ohm] x C[pF] x 74.4e-6. The 0.93 is ln(3.3 V / pin threshold), taken from the
// Sbox board's measured free value (~1840 cycles for 100k || 220 pF). Estimate: expect the real value within ~20 %.
inline uint32_t lanyardExpectedCycles(uint32_t rOhm) {
  return (uint32_t)(((uint64_t)rOhm * LANYARD_C_TOTAL_PF * 744ULL) / 10000000ULL);
}
// The same relation the other way round: which resistance would give this fall time.
inline uint32_t lanyardCyclesToOhm(uint32_t cycles) {
  return (uint32_t)(((uint64_t)cycles * 10000000ULL) / ((uint64_t)LANYARD_C_TOTAL_PF * 744ULL));
}

enum LanyardState : uint8_t {
  LS_UNKNOWN = 0, LS_HOOKED = 1, LS_UNHOOKED = 2, LS_FAULT_SHORT = 3, LS_FAULT_OPEN = 4, LS_FAULT_SELECT = 5, LS_NO_BASELINE = 6
};

inline const char* lanyardStateName(LanyardState s) {
  switch (s) {
    case LS_HOOKED: return "HOOKED";
    case LS_UNHOOKED: return "UNHOOKED";
    case LS_FAULT_SHORT: return "FAULT_SHORT";
    case LS_FAULT_OPEN: return "FAULT_OPEN";
    case LS_FAULT_SELECT: return "FAULT_SELECT";
    case LS_NO_BASELINE: return "NO_BASELINE";
    default: return "UNKNOWN";
  }
}
inline bool lanyardIsFault(LanyardState s) {
  return s == LS_FAULT_SHORT || s == LS_FAULT_OPEN || s == LS_FAULT_SELECT;
}

// One scan value against a baseline (0 = no baseline).
inline LanyardState classifyLanyard(uint32_t cycles, uint32_t baseline) {
  if (cycles >= MUX_TIMEOUT_CYCLES) return LS_FAULT_OPEN;
  if (SBOX_LANYARD_SHORT_IS_FAULT && cycles <= LANYARD_SHORT_MAX_CYCLES) return LS_FAULT_SHORT;
  if (!baseline) return LS_NO_BASELINE;
  const uint32_t hookedMax = (uint32_t)(((uint64_t)baseline * (100 - SBOX_LANYARD_DROP_PCT)) / 100);
  return cycles <= hookedMax ? LS_HOOKED : LS_UNHOOKED;
}

// Fail-safe debounce: HOOKED is shown only after HOOK_CONFIRM_SCANS consecutive hooked scans
// (20 x 50 ms = 1 s); any other result replaces it on the first scan.
class LanyardTracker {
public:
  static const uint8_t HOOK_CONFIRM_SCANS = 20;
  LanyardTracker() { for (uint8_t i = 0; i < MUX_CHANNELS; i++) captured_[i] = 0; allowEstimated_ = false; reset(); }
  void reset() {
    for (uint8_t i = 0; i < MUX_CHANNELS; i++) {
      shown_[i] = last_[i] = LS_UNKNOWN; run_[i] = 0; raw_[i] = 0; histN_[i] = 0; histI_[i] = 0;
      for (uint8_t k = 0; k < LANYARD_HISTORY; k++) hist_[i][k] = 0;
    }
  }
  // Bench mode may use the calculated value as the baseline. Real use needs a measured one.
  void allowEstimatedBaseline(bool allow) { allowEstimated_ = allow; }
  uint32_t expected(uint8_t ch) const { return ch < MUX_CHANNELS ? lanyardExpectedCycles(LANYARD_R_OHM[ch]) : 0; }
  bool baselineCaptured(uint8_t ch) const { return ch < MUX_CHANNELS && captured_[ch] != 0; }
  uint32_t capturedBaseline(uint8_t ch) const { return ch < MUX_CHANNELS ? captured_[ch] : 0; }
  uint32_t baseline(uint8_t ch) const {
    if (ch >= MUX_CHANNELS) return 0;
    if (captured_[ch]) return captured_[ch];
    return allowEstimated_ ? expected(ch) : 0;
  }
  uint32_t hookedMax(uint8_t ch) const { return (uint32_t)(((uint64_t)baseline(ch) * (100 - SBOX_LANYARD_DROP_PCT)) / 100); }
  // A stored or freshly measured baseline is accepted only if it is plausible for that channel's resistor.
  bool baselinePlausible(uint8_t ch, uint32_t cycles) const {
    if (ch >= MUX_CHANNELS || cycles >= MUX_TIMEOUT_CYCLES) return false;
    const uint32_t e = expected(ch);
    return cycles >= 25 && cycles >= e / 2 && cycles <= e + (e * 6) / 10;     // 0.5x .. 1.6x of the calculated value
  }
  bool setBaseline(uint8_t ch, uint32_t cycles) {
    if (!baselinePlausible(ch, cycles)) return false;
    captured_[ch] = cycles; last_[ch] = LS_UNKNOWN; run_[ch] = 0;
    return true;
  }
  void clearBaselines() { for (uint8_t i = 0; i < MUX_CHANNELS; i++) { captured_[i] = 0; last_[i] = LS_UNKNOWN; run_[i] = 0; } }
  // Capture the mean of the last LANYARD_HISTORY scans as the free value. A channel is skipped when it has too few
  // scans, is not steady (spread over 10 %), or is not plausible. Returns a bit mask of the channels that were set.
  uint8_t captureBaselines() {
    uint8_t mask = 0;
    for (uint8_t ch = 0; ch < MUX_CHANNELS; ch++) {
      if (histN_[ch] < LANYARD_HISTORY) continue;
      uint32_t lo = hist_[ch][0], hi = hist_[ch][0]; uint64_t sum = 0;
      for (uint8_t k = 0; k < LANYARD_HISTORY; k++) { const uint32_t v = hist_[ch][k]; sum += v; if (v < lo) lo = v; if (v > hi) hi = v; }
      const uint32_t mean = (uint32_t)(sum / LANYARD_HISTORY);
      if (mean == 0 || (uint64_t)(hi - lo) * 10 > mean) continue;
      if (setBaseline(ch, mean)) mask |= (uint8_t)(1u << ch);
    }
    return mask;
  }
  void update(uint8_t ch, uint32_t cycles) {
    if (ch >= MUX_CHANNELS) return;
    raw_[ch] = cycles;
    hist_[ch][histI_[ch]] = cycles; histI_[ch] = (uint8_t)((histI_[ch] + 1) % LANYARD_HISTORY);
    if (histN_[ch] < LANYARD_HISTORY) histN_[ch]++;
    apply(ch, classifyLanyard(cycles, baseline(ch)));
  }
  // A scan that could not be measured (select line read-back mismatch). Shown immediately.
  void fault(uint8_t ch, LanyardState s) {
    if (ch >= MUX_CHANNELS) return;
    raw_[ch] = 0; histN_[ch] = 0; histI_[ch] = 0;
    apply(ch, s);
  }
  LanyardState state(uint8_t ch) const { return ch < MUX_CHANNELS ? shown_[ch] : LS_UNKNOWN; }
  uint32_t raw(uint8_t ch) const { return ch < MUX_CHANNELS ? raw_[ch] : 0; }
  // Change from the baseline in percent (negative = dropped). 0 when there is no baseline or no finite reading.
  int32_t deltaPct(uint8_t ch) const {
    const uint32_t b = baseline(ch);
    if (!b || ch >= MUX_CHANNELS || raw_[ch] >= MUX_TIMEOUT_CYCLES) return 0;
    return (int32_t)(((int64_t)raw_[ch] - (int64_t)b) * 100 / (int64_t)b);
  }
  bool hooked(uint8_t ch) const { return state(ch) == LS_HOOKED; }
  // mask bit n = channel n must be hooked (e.g. 0x03 = ch0 and ch1)
  bool allHooked(uint8_t mask) const {
    for (uint8_t i = 0; i < MUX_CHANNELS; i++) if ((mask >> i) & 1 && !hooked(i)) return false;
    return true;
  }
  // true if any required channel reports a fault (drives the sensor alarm)
  bool anyFault(uint8_t mask) const {
    for (uint8_t i = 0; i < MUX_CHANNELS; i++) if ((mask >> i) & 1 && lanyardIsFault(shown_[i])) return true;
    return false;
  }
private:
  void apply(uint8_t ch, LanyardState s) {
    if (s == last_[ch]) { if (run_[ch] < 255) run_[ch]++; } else { last_[ch] = s; run_[ch] = 1; }
    if (s == LS_HOOKED) shown_[ch] = run_[ch] >= HOOK_CONFIRM_SCANS ? LS_HOOKED : (shown_[ch] == LS_HOOKED ? LS_HOOKED : LS_UNKNOWN);
    else shown_[ch] = s;
  }
  LanyardState shown_[MUX_CHANNELS], last_[MUX_CHANNELS];
  uint8_t run_[MUX_CHANNELS], histN_[MUX_CHANNELS], histI_[MUX_CHANNELS];
  uint32_t raw_[MUX_CHANNELS], captured_[MUX_CHANNELS], hist_[MUX_CHANNELS][LANYARD_HISTORY];
  bool allowEstimated_;
};

// Saved baselines (EEPROM record). Offset 1792 is clear of every other record in this firmware.
static const unsigned LANYARD_BASELINE_OFFSET = 1792;
struct LanyardBaselineRecord { uint32_t magic; uint32_t base[MUX_CHANNELS]; uint32_t checksum; };
static_assert(sizeof(LanyardBaselineRecord) == 24, "Lanyard baseline record layout changed");
static_assert(LANYARD_BASELINE_OFFSET + sizeof(LanyardBaselineRecord) <= 2048, "Lanyard baseline exceeds EEPROM");
static const uint32_t LANYARD_BASELINE_MAGIC = 0x4C42534CUL;
inline uint32_t lanyardBaselineChecksum(const LanyardBaselineRecord& r) {
  uint32_t h = 2166136261UL;
  const uint32_t words[1 + MUX_CHANNELS] = {r.magic, r.base[0], r.base[1], r.base[2], r.base[3]};
  for (unsigned i = 0; i < 1 + MUX_CHANNELS; i++) for (unsigned j = 0; j < 4; j++) h = (h ^ ((words[i] >> (j * 8)) & 255)) * 16777619UL;
  return h;
}
template<class Storage> void loadLanyardBaselines(Storage& storage, LanyardTracker& t) {
  LanyardBaselineRecord r; storage.get(LANYARD_BASELINE_OFFSET, r);
  if (r.magic != LANYARD_BASELINE_MAGIC || r.checksum != lanyardBaselineChecksum(r)) return;
  for (uint8_t i = 0; i < MUX_CHANNELS; i++) if (r.base[i]) t.setBaseline(i, r.base[i]);   // implausible values are ignored
}
template<class Storage> bool saveLanyardBaselines(Storage& storage, const LanyardTracker& t) {
  LanyardBaselineRecord r; r.magic = LANYARD_BASELINE_MAGIC;
  for (uint8_t i = 0; i < MUX_CHANNELS; i++) r.base[i] = t.capturedBaseline(i);
  r.checksum = lanyardBaselineChecksum(r);
  LanyardBaselineRecord previous; storage.get(LANYARD_BASELINE_OFFSET, previous);
  storage.put(LANYARD_BASELINE_OFFSET, r);
  if (!storage.commit()) { storage.put(LANYARD_BASELINE_OFFSET, previous); return false; }
  return true;
}

#ifdef ARDUINO
// Hardware sampler: call step() from loop(); each call measures one channel (~1 ms). Returns true when a full scan finished.
class MuxLanyardSampler {
public:
  void begin() {
    digitalWrite(MUX_COM_PIN, LOW); pinMode(MUX_COM_PIN, OUTPUT);   // park COM LOW before any channel is selected
    pinMode(MUX_A_PIN, OUTPUT); pinMode(MUX_B_PIN, OUTPUT);
    ch_ = 0; select(0);
  }
  bool step(LanyardTracker& tracker) {
    select(ch_);                                   // COM is parked LOW here, so switching never pulses a hook
    delayMicroseconds(MUX_SETTLE_US);
    if (!selectReadBackOk(ch_)) {
      tracker.fault(ch_, LS_FAULT_SELECT);         // A/B pin shorted or held (e.g. GPIO0 boot button pressed)
    } else {
      uint32_t s[MUX_SAMPLES];
      for (uint8_t i = 0; i < MUX_SAMPLES; i++) { s[i] = sampleOnce(); yield(); }
      for (uint8_t i = 1; i < MUX_SAMPLES; i++) { uint32_t k = s[i]; int j = i - 1; while (j >= 0 && s[j] > k) { s[j + 1] = s[j]; j--; } s[j + 1] = k; }
      tracker.update(ch_, s[MUX_SAMPLES / 2]);     // median of 5
    }
    ch_ = (ch_ + 1) % MUX_CHANNELS;
    return ch_ == 0;
  }
private:
  uint8_t ch_ = 0;
  static void select(uint8_t ch) { digitalWrite(MUX_A_PIN, ch & 1); digitalWrite(MUX_B_PIN, (ch >> 1) & 1); }
  // GPI returns the pad level even for outputs, so a shorted or externally held select line shows up here.
  static bool selectReadBackOk(uint8_t ch) {
    const uint32_t g = GPI;
    return (((g >> MUX_A_PIN) & 1u) == (uint32_t)(ch & 1)) && (((g >> MUX_B_PIN) & 1u) == (uint32_t)((ch >> 1) & 1));
  }
  // THE OUTPUT VALUE: CPU cycles from releasing COM until it reads LOW.
  static uint32_t sampleOnce() {
    const uint32_t m = 1u << MUX_COM_PIN;
    GPOC = m; GPES = m; delayMicroseconds(MUX_DISCHARGE_US);  // drive LOW: empty the input capacitor
    GPOS = m; delayMicroseconds(MUX_CHARGE_US);               // drive HIGH: charge it to 3.3 V
    noInterrupts();
    uint32_t t0 = ESP.getCycleCount(), t = t0;
    GPEC = m;                                                 // release COM: the resistor now discharges the capacitor
    while ((GPI & m) && (t - t0) < MUX_TIMEOUT_CYCLES) t = ESP.getCycleCount();
    interrupts();
    GPOC = m; GPES = m;                                       // park LOW again
    return t - t0;                                            // cycles (80 per us); the timeout value if it never fell
  }
};
#endif

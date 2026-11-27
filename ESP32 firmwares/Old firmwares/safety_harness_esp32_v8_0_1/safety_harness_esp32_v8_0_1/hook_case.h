// Revised v7.3.2 prototype rules: 3 unsafe frames; 10 safe frames AND 2 s dwell.
// Invalid data clears immediately; all pending transitions are not anchored.
#pragma once
#include <stdint.h>

// Data-derived electrical classifier for SBOX-2026-9509, LOW_BATCH only.
// Other devices, sensing modes and untested anchors are not calibrated.
// Electrical classification does not prove the hook gate is closed.

enum HookCase : uint8_t {
  CASE_DETECTING    = 0,
  CASE_SHARED_METAL = 1,  // both hooks read ~0: hooks bridged by one conductor
  CASE_A_METAL      = 2,
  CASE_B_METAL      = 3,
  CASE_UNRECOGNISED = 4,  // both hooks in the metal band, no clear winner (untested)
  CASE_BOTH_FREE    = 5,
  CASE_BODY         = 6,
  CASE_A_HAND       = 7,
  CASE_B_HAND       = 8,
  CASE_BOTH_HANDS   = 9,
  CASE_NOT_ANCHORED = 11,
  CASE_METAL_AND_HAND = 12, // metal contact inferred, side unknown
  CASE_SENSOR_FAULT = 10
};

struct HookCaseLimits {
  int32_t shortMax;    // max(A,B) below this  -> shared metal
  int32_t metalMin;    // max(A,B) at/above    -> metal band
  int32_t mixedMin;    // max(A,B) at/above -> metal and hand, side unknown
  int32_t bridgeMin;   // max(A,B) at/above    -> both in hands (body bridge)
  int32_t heldMin;     // min(A,B) at/above    -> both held (steady grip)
  int32_t metalDiff;   // |A-B| needed to say which hook is on metal
  int32_t handDiffA;   // A-B at/above         -> hook A in hand
  int32_t handDiffB;   // A-B at/below         -> hook B in hand (negative)
  int32_t bodyDrop;    // both hooks this far below free baseline -> body
};

static const HookCaseLimits HOOK_CASE_LIMITS = {100, 2230, 3000, 7500, 1975, 120, 120, -40, 100};

// Baseline learning: needs BASE_LEARN_MS of continuous BOTH_FREE frames, then
// follows slow drift (time constant BASE_TAU_MS) only while the case is BOTH_FREE.
static const uint32_t BASE_LEARN_MS = 5000;
static const uint32_t BASE_TAU_MS = 30000;
// While BODY is shown the baseline still creeps toward the reading, far slower.
// Prevents a stale baseline (drift while anchored) from locking free as BODY;
// cost: a hook resting on the body for many minutes drifts toward "free".
// Both labels are NOT ANCHORED, so the safety state is unaffected.
static const uint32_t BASE_TAU_BODY_MS = 600000;

inline bool hookCaseAnchored(HookCase c) {
  return c == CASE_SHARED_METAL || c == CASE_A_METAL || c == CASE_B_METAL || c == CASE_METAL_AND_HAND;
}

inline const char* hookCaseCode(HookCase c) {
  switch (c) {
    case CASE_METAL_AND_HAND: return "METAL_AND_HAND";
    case CASE_SHARED_METAL: return "SHARED_METAL";
    case CASE_A_METAL:      return "A_METAL";
    case CASE_B_METAL:      return "B_METAL";
    case CASE_UNRECOGNISED: return "UNRECOGNISED";
    case CASE_BOTH_FREE:    return "BOTH_FREE";
    case CASE_BODY:         return "BODY";
    case CASE_A_HAND:       return "A_HAND";
    case CASE_B_HAND:       return "B_HAND";
    case CASE_BOTH_HANDS:   return "BOTH_HANDS";
    case CASE_NOT_ANCHORED: return "NOT_ANCHORED";
    case CASE_SENSOR_FAULT: return "SENSOR_FAULT";
    default:                return "DETECTING";
  }
}

inline const char* hookCaseLabel(HookCase c) {
  switch (c) {
    case CASE_METAL_AND_HAND: return "Metal and hand (metal side unknown)";
    case CASE_SHARED_METAL: return "Both hooks on shared metal";
    case CASE_A_METAL:      return "Hook A on metal";
    case CASE_B_METAL:      return "Hook B on metal";
    case CASE_UNRECOGNISED: return "Unrecognised reading";
    case CASE_BOTH_FREE:    return "Both hooks free";
    case CASE_BODY:         return "Hooks touching body";
    case CASE_A_HAND:       return "Hook A in hand";
    case CASE_B_HAND:       return "Hook B in hand";
    case CASE_BOTH_HANDS:   return "Both hooks in hands";
    case CASE_NOT_ANCHORED: return "Not anchored (free, hand or body)";
    case CASE_SENSOR_FAULT: return "Sensor fault";
    default:                return "Detecting";
  }
}

// Single-frame classification: shared metal, body bridge, metal, not anchored.
inline HookCase classifyHookFrame(bool validA, bool validB, int32_t a, int32_t b,
                                  bool baseReady, int32_t baseA, int32_t baseB,
                                  const HookCaseLimits& L) {
  if (!validA || !validB || a < 0 || b < 0 || a > 1000000 || b > 1000000) return CASE_SENSOR_FAULT;
  const int32_t hi = a > b ? a : b;
  const int32_t lo = a < b ? a : b;
  const int32_t d = a - b;
  if (hi < L.shortMax) return CASE_SHARED_METAL;
  if (hi >= L.bridgeMin) return CASE_BOTH_HANDS;
  if (hi >= L.mixedMin) return CASE_METAL_AND_HAND;
  if (hi >= L.metalMin) {
    if (d >= L.metalDiff) return CASE_A_METAL;
    if (d <= -L.metalDiff) return CASE_B_METAL;
    return CASE_UNRECOGNISED;
  }
  if (baseReady && a <= baseA - L.bodyDrop && b <= baseB - L.bodyDrop) return CASE_BODY;
  if (d >= L.handDiffA) return CASE_A_HAND;
  if (d <= L.handDiffB) return CASE_B_HAND;
  if (lo >= L.heldMin) return CASE_BOTH_HANDS;
  return CASE_BOTH_FREE;
}

// Fail-safe debounce: a not-anchored case is shown after UNSAFE_FRAMES
// consecutive frames, an anchored case only after SAFE_FRAMES AND SAFE_DWELL_MS.
// A pending transition never retains a previous anchored result.
class HookCaseTracker {
public:
  static const uint8_t UNSAFE_FRAMES = 3;
  static const uint8_t SAFE_FRAMES = 10;

  static const uint32_t SAFE_DWELL_MS = 2000;

  void reset() {
    shown_ = candidate_ = last_ = CASE_DETECTING; run_ = 0;
    haveLast_ = false; lastMs_ = 0; candidateStartMs_ = 0;
    relearnBaseline();
  }
  void relearnBaseline() {
    baseReady_ = false; learning_ = false; sumA_ = sumB_ = 0; count_ = 0; learnStart_ = 0;
  }

  HookCase update(bool validA, bool validB, int32_t a, int32_t b, uint32_t nowMs, bool calibratedMode = true) {
    if (!calibratedMode) { reset(); return shown_; }
    if (haveLast_ && (uint32_t)(nowMs-lastMs_) > 3000) reset();
    last_ = classifyHookFrame(validA, validB, a, b, baseReady_,
                              (int32_t)(baseA_ + 0.5f), (int32_t)(baseB_ + 0.5f), HOOK_CASE_LIMITS);
    learnBaseline(a, b, nowMs);
    if (last_ == candidate_) { if (run_ < 255) run_++; }
    else { candidate_ = last_; run_ = 1; candidateStartMs_ = nowMs; }
    const uint8_t need = hookCaseAnchored(candidate_) ? SAFE_FRAMES : UNSAFE_FRAMES;
    const bool dwell = !hookCaseAnchored(candidate_) || (uint32_t)(nowMs - candidateStartMs_) >= SAFE_DWELL_MS;
    if (candidate_ == CASE_SENSOR_FAULT) shown_ = CASE_SENSOR_FAULT;
    else if (candidate_ != shown_) shown_ = run_ >= need && dwell ? candidate_ : CASE_DETECTING;
    lastMs_ = nowMs; haveLast_ = true;
    return shown_;
  }

  HookCase shown() const { return shown_; }
  HookCase lastFrame() const { return last_; }
  bool anchored() const { return hookCaseAnchored(shown_); }
  bool baselineReady() const { return baseReady_; }
  int32_t baselineA() const { return baseReady_ ? (int32_t)(baseA_ + 0.5f) : -1; }
  int32_t baselineB() const { return baseReady_ ? (int32_t)(baseB_ + 0.5f) : -1; }

private:
  void learnBaseline(int32_t a, int32_t b, uint32_t nowMs) {
    const bool free = last_ == CASE_BOTH_FREE;
    if (!baseReady_) {
      if (!free) { learning_ = false; sumA_ = sumB_ = 0; count_ = 0; return; }
      if (!learning_) { learning_ = true; learnStart_ = nowMs; sumA_ = sumB_ = 0; count_ = 0; }
      sumA_ += a; sumB_ += b; count_++;
      if ((uint32_t)(nowMs - learnStart_) >= BASE_LEARN_MS && count_ >= 10) {
        baseA_ = (float)sumA_ / count_; baseB_ = (float)sumB_ / count_;
        baseReady_ = true; learning_ = false;
      }
      return;
    }
    const bool body = last_ == CASE_BODY;
    if ((!free && !body) || !haveLast_) return;
    uint32_t dt = nowMs - lastMs_;
    if (dt > 2000) dt = 2000;  // ignore long stalls
    const float k = (float)dt / (float)(free ? BASE_TAU_MS : BASE_TAU_BODY_MS);
    baseA_ += (a - baseA_) * k;
    baseB_ += (b - baseB_) * k;
  }

  HookCase shown_ = CASE_DETECTING, candidate_ = CASE_DETECTING, last_ = CASE_DETECTING;
  uint8_t run_ = 0;
  bool baseReady_ = false, learning_ = false, haveLast_ = false;
  float baseA_ = 0, baseB_ = 0;
  int64_t sumA_ = 0, sumB_ = 0;
  uint32_t count_ = 0, learnStart_ = 0, lastMs_ = 0, candidateStartMs_ = 0;
};

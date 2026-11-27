// Revised v7.3.2 prototype rules, moved to the ESP32 with cycle limits scaled by 240/80.
// Invalid data clears immediately. A not-anchored label needs 3 frames.
// An anchored label needs 10 frames and 2 s. Electrical classification is not proof of fastening.
#pragma once
#include <stdint.h>
#include <string.h>

enum HookCase : uint8_t {
  CASE_DETECTING    = 0,
  CASE_SHARED_METAL = 1,
  CASE_A_METAL      = 2,
  CASE_B_METAL      = 3,
  CASE_UNRECOGNISED = 4,
  CASE_BOTH_FREE    = 5,
  CASE_BODY         = 6,
  CASE_A_HAND       = 7,
  CASE_B_HAND       = 8,
  CASE_BOTH_HANDS   = 9,
  CASE_NOT_ANCHORED = 11,
  CASE_METAL_AND_HAND = 12,
  CASE_SENSOR_FAULT = 10
};

struct HookCaseLimits {
  int32_t shortMax;
  int32_t metalMin;
  int32_t mixedMin;
  int32_t bridgeMin;
  int32_t heldMin;
  int32_t metalDiff;
  int32_t handDiffA;
  int32_t handDiffB;
  int32_t bodyDrop;
};

// ESP8266 @ 80 MHz values were {100, 2230, 3000, 7500, 1975, 120, 120, -40, 100}.
// Scaled by 3. Unvalidated on the ESP32: recapture from a bench CSV.
inline HookCaseLimits defaultHookLimits() {
  HookCaseLimits L = {300, 6690, 9000, 22500, 5925, 360, 360, -120, 300};
  return L;
}

static const unsigned HOOK_LIMITS_OFFSET = 1760;
struct HookLimitRecord {
  uint32_t magic;
  HookCaseLimits limits;
  uint32_t checksum;
};
static_assert(HOOK_LIMITS_OFFSET + sizeof(HookLimitRecord) <= 1856, "Hook limits overlap the sense-tune record");

inline uint32_t hookLimitChecksum(const HookLimitRecord& r) {
  uint32_t h = 2166136261UL;
  const uint8_t* b = (const uint8_t*)&r;
  for (unsigned i = 0; i < sizeof(HookLimitRecord) - 4; i++) h = (h ^ b[i]) * 16777619UL;
  return h;
}
inline bool validHookLimitValues(const HookCaseLimits& L) {
  if (L.shortMax < 1 || L.shortMax > 100000) return false;
  if (L.metalMin <= L.shortMax || L.mixedMin <= L.metalMin || L.bridgeMin <= L.mixedMin) return false;
  if (L.bridgeMin > 1000000 || L.heldMin < 0 || L.heldMin > L.metalMin) return false;
  if (L.metalDiff < 1 || L.handDiffA < 1 || L.handDiffB > -1 || L.bodyDrop < 1) return false;
  if (L.metalDiff > 100000 || L.handDiffA > 100000 || L.handDiffB < -100000 || L.bodyDrop > 100000) return false;
  return true;
}
inline HookCaseLimits& activeHookLimits() {
  static HookCaseLimits limits = defaultHookLimits();
  return limits;
}
template<class Storage> void loadHookLimits(Storage& storage) {
  HookLimitRecord r;
  storage.get(HOOK_LIMITS_OFFSET, r);
  if (r.magic == 0x4C494D31UL && validHookLimitValues(r.limits) && r.checksum == hookLimitChecksum(r))
    activeHookLimits() = r.limits;
  else activeHookLimits() = defaultHookLimits();
}
template<class Storage> bool saveHookLimits(Storage& storage, const HookCaseLimits& next) {
  if (!validHookLimitValues(next)) return false;
  HookLimitRecord previous;
  storage.get(HOOK_LIMITS_OFFSET, previous);
  HookLimitRecord rec;
  memset(&rec, 0, sizeof(rec));
  rec.magic = 0x4C494D31UL;
  rec.limits = next;
  rec.checksum = hookLimitChecksum(rec);
  storage.put(HOOK_LIMITS_OFFSET, rec);
  if (!storage.commit()) { storage.put(HOOK_LIMITS_OFFSET, previous); return false; }
  activeHookLimits() = next;
  return true;
}

static const uint32_t BASE_LEARN_MS = 5000;
static const uint32_t BASE_TAU_MS = 30000;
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
    if (haveLast_ && (uint32_t)(nowMs - lastMs_) > 3000) reset();
    last_ = classifyHookFrame(validA, validB, a, b, baseReady_,
                              (int32_t)(baseA_ + 0.5f), (int32_t)(baseB_ + 0.5f), activeHookLimits());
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
    if (dt > 2000) dt = 2000;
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

// direct-esp32 v1.9
// v1.9: Elevox ESP32 Harness Node, schematic rev A19 (ESP32-WROOM-32UE). Changes from v1.8:
//   - pins.h follows the A19 pin map: buckles 13/16/27, buzzer 25, VBAT_SNS 34, power key 35,
//     RGB battery LED 18/19/23, ADXL345 INT 26/32 (see pins.h for the table). The MQ-2 header J5
//     (GAS_EN 17, AO 36, DO 39) is not used: R8 keeps the module unpowered.
//   - Power key SW1 (power_key.h): press under 1 s shows the battery LED for 10 s; hold 3 s toggles the
//     box ON/OFF. OFF = last report, LED/Wi-Fi off, ADXL345 standby, deep sleep, wake on the key.
//     The state survives restarts and OTA (NVS); connecting the cell always starts ON.
//   - Battery LED D7 (batt_led.h): green above 50%, blue 20-50%, red below 20% (blinking at 10% and
//     below). Percent from the DMEGC 26E NMC curve, about 10 s smoothing, 2% hysteresis. Lit for 10 s
//     after power-on and after a short press, dark otherwise.
//   - Per-board battery calibration over serial: "cal <mV>" (meter reading at J1.1), "cal reset", "bat".
//   - IMU is an ADXL345 at 0x53 (imu_runtime.h). Same detectors, limits and /data "imu" object.
//   - The bench page is stored gzip-compressed (index_html_gz.h, ~26 KB instead of ~80 KB) so the
//     sketch fits the 1.25 MB OTA app partition. Edit web/index.html, then run web/make_index_gz.py.
//   - buzzer.h: active buzzer at 100% is driven as plain GPIO (v1.8 lost the pin to pinMode after the
//     first LEDC tone on core 3.x); new buzzBeeps() for power-key feedback.
//   - The server report carries "power":"ON"/"OFF"; a last "OFF" report is sent before sleeping.
// ---- v1.8 notes ----
// Old Elevox harness (2 hooks, 100 k bleed, 3 buckles, buzzer, LED) on a classic ESP32,
// with the v1.7 page, MPU6050 motion code and Wi-Fi. Sensing is the v8.0.1 discharge
// measurement, not the v1.7 RISE/FALL/PASSIVE modes. Electrical labels are not proof of
// mechanical fastening and this build is not an EN 362 claim.
//
// Board: ESP32 Dev Module, 240 MHz, arduino-esp32 core 3.x.
// Hooks are GPIO 12 and GPIO 14. Buckle, LED and buzzer pins stay unset until wired.
// A failed pin check stops sensing and holds the SENSOR alarm.
//
// Handoff
// -------
// From v8.0.1 (ESP8266, 80 MHz, see elevox/firmware/build_v801.sh xtal=80):
//   Same discharge measurement, guard, A-B link, hook-case rules, range alarm, prediction,
//   buzzer patterns, buckle polarity (pull-up, HIGH = open) and /data field names.
//   Cycle-count defaults are multiplied by 240/80 = 3. The 10 ms timeout is not kept:
//   the backend rejects readings above 1,000,000 cycles, so the timeout is 500-4000 us
//   (default 2000 us, 480,000 cycles at 240 MHz).
//   Burst is 24 samples and the frame value defaults to the median (v4 shape). v8.0.1
//   averaged 16 samples. Samples per frame and median/mean stay editable.
//   Buckle alarm is forced ON at every boot. A saved "off" is never loaded.
//   GET /wifi keeps the v8.0.1 keys but every password is "". Each profile has "saved".
//   POST /wifi still accepts the website's index / password / make_default / disconnect.
//   A blank password on an existing SSID keeps the stored one.
// From v1.7:
//   Dropped RISE ext, RISE int, FALL and PASSIVE. This board has no 470 k pull-up.
//   Kept the page, FastWebServer, idle-hook CPU stats, MPU6050 logic, battery divider,
//   OTA, hotspot and saved networks (NVS, no ESP8266 EEPROM migration).
//   /data still carries the v1.7 objects after the v8.0.1 fields. Aggregates reset per
//   client id (?cid=) so the website poll does not eat the page's min/max window.
// Scaled defaults (ESP8266 at 80 MHz -> ESP32 at 240 MHz), all unvalidated until a CSV recapture:
//   MUTUAL_CEIL 12000 -> 36000, mutShortMax 380 -> 1140, mutBridgeMax 1000 -> 3000
//   baseA/baseB 3870 -> 11610, hookDelta 250 -> 750
//   hook ranges 100/2229/7500/1000000 -> 300/6687/22500/1000000
//   classifier short 300, metal 6690, mixed 9000, bridge 22500, held 5925,
//   metalDiff 360, handDiffA 360, handDiffB -120, bodyDrop 300
//   calibration minimum delta 20 -> 60
// Unchanged because they are times, not cycle counts: 50 us charge, 400 us link gap,
//   50 ms buckle debounce, 10 s manual pulse, buzzer patterns, 7-sample prediction hysteresis.
//   The range alarm now clears only after 7 clean frames.
// First bench run: power bank (board GND not earthed), set pins.h, capture baseline,
//   relearn the free-hook baseline, then hook free / hand / metal / both hooks together,
//   each buckle open and closed (and a pulled wire), a drop for the fall alert, and a
//   Wi-Fi save with a blank password (the stored password must stay). Compare the CSV
//   with the scaled defaults before trusting an alarm limit.
// A missing MPU6050 holds the SENSOR alarm. A FALL is shown and logged; it does not
// sound the buzzer. GPIO 34-39 can be a buckle only with an external pull-up.
// v1.8.2: /data and GET /wifi write a static JSON buffer (no Arduino String growth on each poll).
//   Wi-Fi SSID/IP cached on connect. Loop sleep matches the next sample. GET /bench times JSON build.
// v1.8.1, TOUCH mode (sensing mode 3) only; the discharge modes 0-2 are unchanged:
//   Each hook sample is the mean of touchRead() values spread evenly over one 20 ms mains cycle
//   (see hook_sensing.h). The box makes no hook-case decision and raises no range alarm on touch
//   counts; /data reports hook_case "UNKNOWN", hook_case_anchored and hookviol null.
//   /data adds power_source (BATTERY only when measured, else UNKNOWN), usb_power and fw_version.
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPUpdateServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <Preferences.h>
#include <DNSServer.h>
#include <stdarg.h>
#include "esp_system.h"
#include "esp_freertos_hooks.h"
#include "pins.h"
#include "batt_led.h"
#include "nvs_store.h"
#include "alarm_logic.h"
#include "hook_ranges.h"
#include "hook_case.h"
#include "threshold_settings.h"
#include "device_preferences.h"
#include "sensing_settings.h"
#include "buckle_alarm_settings.h"
#include "prediction_calibration.h"
#include "hook_sensing.h"
#include "imu_runtime.h"
#include "index_html_gz.h"
#include "json_buf.h"
#include "elevox_report.h"

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "This sketch is for the classic ESP32. Select board: ESP32 Dev Module."
#endif
#if ESP_ARDUINO_VERSION_MAJOR < 3
#error "This sketch needs arduino-esp32 core 3.x."
#endif

const char* FIRMWARE_VERSION = "direct-esp32-v1.9.0"; // v1.9.0: A19 pin map, power key ON/OFF, RGB battery LED, ADXL345, gzip page
                                                      // v1.8.3: "_elevox._tcp" mDNS + report-in to the Elevox server (elevox_report.h)
                                                      // v1.8.2: static /data JSON, cached Wi-Fi, adaptive loop sleep
const uint32_t CYCLE_RECORD_OFFSET = 1888;
const unsigned SENSE_TUNE_OFFSET = 1856;
const uint32_t EE_MAGIC = 0x5B0C0023;
const uint32_t CYCLE_MAGIC = 0x43594331;
const uint8_t WIFI_SLOTS = 5;
const int DEBOUNCE_MS = 50;
const uint8_t AGG_SLOTS = 4;

enum HookState : uint8_t { ST_FREE, ST_CONTACT, ST_HUMAN, ST_SHORT };
struct SenseTune {
  uint32_t magic;
  uint8_t samples;
  uint8_t median;
  uint16_t sampleHz;
  uint16_t pollMs;
  uint16_t ceilUs;
  uint32_t checksum;
};
struct CycleRecord {
  uint32_t magic, mutShortMax, mutBridgeMax, baseA, baseB, hookDelta, checksum;
};
struct WifiNet { char ssid[33]; char pass[65]; };
struct Event { uint32_t id, ms; char text[112]; };
struct AggSlot {
  char cid[12];
  uint32_t seen;
  uint32_t frames[2], samples[2], timeouts[2];
  float minv[2], maxv[2], sum[2];
  bool used;
};
class FastWebServer : public WebServer {
public:
  explicit FastWebServer(int port) : WebServer(port) {}
  static const uint32_t IDLE_SOCKET_MS = 300;
  uint32_t droppedIdle = 0;
  void handleClient() override {
    if (_currentStatus == HC_WAIT_READ && _currentClient.connected() && !_currentClient.available()) {
      uint32_t waited = millis() - _statusChange;
      if (waited > IDLE_SOCKET_MS || (waited > 5 && _server.hasClient())) {
        _currentClient.stop();
        _currentClient = NetworkClient();
        _currentStatus = HC_NONE;
        droppedIdle++;
      }
    }
    WebServer::handleClient();
  }
};

NvsBlob nvs;
FastWebServer server(80);
HTTPUpdateServer httpUpdater;
Preferences wifiPrefs;
DNSServer dnsServer;
MotionCfg mcfg;
ImuData imu;
SenseClock sampler;
HookCaseTracker hookCase;
PinReport pinCheck = {};
prediction_calibration::PredictionCalibration calibration = {};
prediction_calibration::CalibrationSession calibrationSession;

char hostName[32], apSsid[32], deviceId[24];
volatile bool otaBusy = false;
bool pinCheckOk = false;
uint32_t cyclesPerUs = 240;
uint32_t settingsRev = 1, sensingRevision = 0, motionRev = 1;

bool guardFloat = false, emaOn = true, predictOn = true, buzzEnabled = true;
uint16_t settleUs = 3000, gapMs = 5, freqBuckle = 4000, freqHook = 2200, freqManual = 3000;
uint32_t mutShortMax = 1140, mutBridgeMax = 3000, baseA = 11610, baseB = 11610, hookDelta = 750;
uint8_t emaAlphaPct = 20, patBuckle = 0, patHook = 1, patManual = 2, buzzVol = 100, gain = 1;
float emaA = -1, emaB = -1;
uint8_t cfgSamples = 24;
bool cfgMedian = true;
uint16_t cfgHz = 400, cfgPoll = 200, cfgCeilUs = 2000;

ThresholdState thresholdState;
uint32_t& thresholdA = thresholdState.a;
uint32_t& thresholdB = thresholdState.b;
uint8_t& hookAlarmEnabled = thresholdState.enabled;
HookRanges hookRanges = defaultHookRanges();
DevicePreferences preferences = {};
bool nameApplyPending = false;
uint32_t nameQueuedAt = 0;
bool calibrationHandled = false;
const char* calibrationSaveError = "";

WifiNet wifiNets[WIFI_SLOTS];
uint8_t wifiCount = 0;
int8_t wifiDefault = -1, staTarget = -1, lastAttemptProfile = -1;
bool apKeepOn = true, apRunning = false, staConnecting = false, wifiAutoConnect = true;
uint32_t staLastTryMs = 0, hotspotStartCount = 0, routerAttemptCount = 0, automaticAttemptCancelledCount = 0;
wl_status_t staLastStatus = WL_IDLE_STATUS;
char cachedApIp[16] = "192.168.4.1", cachedStaIp[16] = "", cachedStaSsid[33] = "";
bool cachedStaOk = false;
const char* rstText = "other";

CapStat hookA = {}, hookB = {};
uint32_t dispA = 0, dispB = 0, mutualAB = MUTUAL_CEIL, sampleSequence = 0, sampleStamp = 0, frameDuration = 0;
int32_t loadA = 0, loadB = 0, linkIdx = 0;
bool mutualValid = false, bridged = false, hookViolation = false;
uint8_t rangeClean = 0;
HookState rawState = ST_FREE, stableState = ST_FREE;
uint8_t hist[7] = {}, histI = 0, hkA = 0, hkB = 0;
SensingMode sensingMode = LOW_BATCH;

bool buckleState[3] = {true, true, true}, lastReading[3] = {true, true, true};
uint32_t debounceAt[3] = {};
bool buckleAlarmEnabled = true;
AlarmMode curMode = ALARM_NONE;
bool alarmActive = false;
uint32_t alarmStartTime = 0;
bool senseHold = false;

float baseline[2] = {};
uint32_t baselineAtMs = 0;
AggSlot aggs[AGG_SLOTS];

float battV = 0;
bool battOk = false;
int battPercent = 0;
float battPctF = 0;          // smoothed percent from the cell curve (batt_led.h)
float battCal = BATT_CAL;    // per-board gain, "cal <mV>" on serial, stored in NVS "power"/"bcal"
float battRawV = 0;          // last uncalibrated reading (divider applied), for "cal"
uint8_t battLevel = 0;
const float BATT_LOW_V = 3.50f, BATT_CRIT_V = 3.30f;
bool vbusKnown = false, vbusPresent = false;
const float VBUS_PRESENT_V = 4.0f;

volatile uint32_t idleAcc[2] = {};
uint32_t idleLast[2] = {};
uint32_t senseCyc = 0;
uint8_t cpuPct[2] = {};
float sensePct = 0;
bool idleHooksOk = false;
uint32_t totalSamples = 0, samplesPerSec = 0, rateStamp = 0;

const uint8_t EVENT_SLOTS = 48;
Event events[EVENT_SLOTS];
uint32_t eventCount = 0;

bool saveConfig();
void logEvent(const char* fmt, ...);
bool argInRange(const char* name, long lo, long hi, long& out);
String jsonString(const char* text);
const char* resetReasonText();

#include "buzzer.h"
#include "power_key.h"

void logEvent(const char* fmt, ...) {
  Event& e = events[eventCount % EVENT_SLOTS];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(e.text, sizeof(e.text), fmt, ap);
  va_end(ap);
  for (char* p = e.text; *p; p++) if (*p == '"' || *p == '\\' || (uint8_t)*p < 32) *p = '\'';
  e.ms = millis();
  e.id = ++eventCount;
  Serial.printf("[EVENT %u] %u ms: %s\n", (unsigned)e.id, (unsigned)e.ms, e.text);
}
String jsonString(const char* text) {
  String result = "\"";
  if (!text) text = "";
  for (const unsigned char* p = (const unsigned char*)text; *p; p++) {
    if (*p == '"' || *p == '\\') { result += '\\'; result += (char)*p; }
    else if (*p < 32) { char escape[7]; snprintf(escape, sizeof(escape), "\\u%04x", *p); result += escape; }
    else result += (char)*p;
  }
  return result + "\"";
}
bool argInRange(const char* name, long lo, long hi, long& out) {
  String s = server.arg(name);
  if (!s.length() || s.length() > 7) return false;
  for (unsigned i = 0; i < s.length(); i++) if (s[i] < '0' || s[i] > '9') return false;
  out = s.toInt();
  return out >= lo && out <= hi;
}
bool argInRangeSigned(const char* name, long lo, long hi, long& out) {
  String s = server.arg(name);
  if (!s.length() || s.length() > 8) return false;
  unsigned i = 0;
  bool neg = false;
  if (s[0] == '-') { neg = true; i = 1; if (s.length() < 2) return false; }
  long v = 0;
  for (; i < s.length(); i++) { if (s[i] < '0' || s[i] > '9') return false; v = v * 10 + (s[i] - '0'); }
  if (neg) v = -v;
  out = v;
  return v >= lo && v <= hi;
}
const char* resetReasonText() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_EXT: return "reset pin";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_DEEPSLEEP: return "deep sleep wake";
    default: return "other";
  }
}
bool IRAM_ATTR idleHook0() {
  uint32_t c = cycleCount();
  uint32_t d = c - idleLast[0];
  idleLast[0] = c;
  if (d < 240u * 20u) idleAcc[0] += d;
  return false;
}
bool IRAM_ATTR idleHook1() {
  uint32_t c = cycleCount();
  uint32_t d = c - idleLast[1];
  idleLast[1] = c;
  if (d < 240u * 20u) idleAcc[1] += d;
  return false;
}

uint32_t cycleChecksum(const CycleRecord& r) {
  return 0x43594331U ^ r.mutShortMax ^ (r.mutBridgeMax << 1) ^ (r.baseA << 2) ^ (r.baseB << 3) ^ (r.hookDelta << 4);
}
void loadCycleRecord() {
  CycleRecord r;
  nvs.get(CYCLE_RECORD_OFFSET, r);
  if (r.magic == CYCLE_MAGIC && r.checksum == cycleChecksum(r) && r.mutShortMax >= 1 && r.mutShortMax <= 36000 &&
      r.mutBridgeMax >= 1 && r.mutBridgeMax <= 36000 && r.baseA >= 1 && r.baseA <= 1000000 &&
      r.baseB >= 1 && r.baseB <= 1000000 && r.hookDelta >= 20 && r.hookDelta <= 100000) {
    mutShortMax = r.mutShortMax; mutBridgeMax = r.mutBridgeMax;
    baseA = r.baseA; baseB = r.baseB; hookDelta = r.hookDelta;
  }
}
void writeCycleRecord() {
  CycleRecord r = {CYCLE_MAGIC, mutShortMax, mutBridgeMax, baseA, baseB, hookDelta, 0};
  r.checksum = cycleChecksum(r);
  nvs.put(CYCLE_RECORD_OFFSET, r);
}
uint32_t tuneChecksum(const SenseTune& t) {
  return 0x53544E31U ^ t.samples ^ ((uint32_t)t.median << 8) ^ ((uint32_t)t.sampleHz << 16) ^ t.pollMs ^ ((uint32_t)t.ceilUs << 8);
}
void loadSenseTune() {
  SenseTune t;
  nvs.get(SENSE_TUNE_OFFSET, t);
  if (t.magic != 0x53544E31UL || t.checksum != tuneChecksum(t)) return;
  if (t.samples < 1 || t.samples > MAX_HOOK_SAMPLES || t.median > 1) return;
  if (t.sampleHz < 200 || t.sampleHz > 1600 || t.pollMs < 50 || t.pollMs > 5000) return;
  if (t.ceilUs < 200 || t.ceilUs > 4000) return;
  cfgSamples = t.samples; cfgMedian = t.median; cfgHz = t.sampleHz; cfgPoll = t.pollMs; cfgCeilUs = t.ceilUs;
}
void writeSenseTune() {
  SenseTune t = {0x53544E31UL, cfgSamples, (uint8_t)cfgMedian, cfgHz, cfgPoll, cfgCeilUs, 0};
  t.checksum = tuneChecksum(t);
  nvs.put(SENSE_TUNE_OFFSET, t);
}
void loadConfig() {
  uint32_t magic;
  nvs.get(0, magic);
  if (magic != EE_MAGIC) return;
  nvs.get(44, thresholdA); nvs.get(48, thresholdB);
  uint8_t enabled; nvs.get(52, enabled); hookAlarmEnabled = (enabled == 1);
  uint32_t metadataMagic, checksum; nvs.get(84, metadataMagic); nvs.get(80, checksum);
  if (metadataMagic == 0x54485236) {
    ThresholdState saved; nvs.get(56, saved);
    if (saved.a <= 100000 && saved.b <= 100000 && saved.baseA <= 100000 && saved.baseB <= 100000 &&
        saved.enabled <= 1 && saved.pending <= 1 && saved.baseValid <= 1 && checksum == thresholdChecksum(saved))
      thresholdState = saved;
  }
  uint8_t g; nvs.get(8, g); guardFloat = g;
  nvs.get(10, settleUs); nvs.get(12, gapMs);
  uint8_t e; nvs.get(14, e); emaOn = e;
  nvs.get(15, emaAlphaPct);
  nvs.get(16, patBuckle); nvs.get(17, patHook); nvs.get(18, patManual);
  nvs.get(20, freqBuckle); nvs.get(22, freqHook); nvs.get(24, freqManual);
  uint8_t p; nvs.get(26, p); predictOn = p;
  uint8_t b; nvs.get(36, b); buzzEnabled = b;
  nvs.get(37, buzzVol); nvs.get(40, gain);
  if (thresholdA > 100000 || thresholdB > 100000) { thresholdA = 0; thresholdB = 0; hookAlarmEnabled = false; }
  if (emaAlphaPct < 1 || emaAlphaPct > 100) emaAlphaPct = 20;
  if (patBuckle >= BUZZ_NPATS) patBuckle = 0;
  if (patHook >= BUZZ_NPATS) patHook = 1;
  if (patManual >= BUZZ_NPATS) patManual = 2;
  if (buzzVol > 100) buzzVol = 100;
  if (gain < 1 || gain > 10) gain = 1;
  loadCycleRecord();
}
bool saveConfig() {
  nvs.put(0, EE_MAGIC);
  nvs.put(44, thresholdA); nvs.put(48, thresholdB); nvs.put(52, (uint8_t)hookAlarmEnabled);
  nvs.put(8, (uint8_t)guardFloat); nvs.put(10, settleUs); nvs.put(12, gapMs);
  nvs.put(14, (uint8_t)emaOn); nvs.put(15, emaAlphaPct);
  nvs.put(16, patBuckle); nvs.put(17, patHook); nvs.put(18, patManual);
  nvs.put(20, freqBuckle); nvs.put(22, freqHook); nvs.put(24, freqManual);
  nvs.put(26, (uint8_t)predictOn);
  nvs.put(36, (uint8_t)buzzEnabled); nvs.put(37, buzzVol); nvs.put(40, gain);
  nvs.put(56, thresholdState); nvs.put(80, thresholdChecksum(thresholdState)); nvs.put(84, (uint32_t)0x54485236);
  writeCycleRecord();
  return nvs.commit();
}
void loadSensingCalibration() {
  if ((uint8_t)sensingMode > 2) { calibration = {}; return; }
  nvs.get(calibrationOffset((uint8_t)sensingMode), calibration);
  if (!prediction_calibration::validCalibration(calibration)) calibration = {};
}
bool hasSavedSensingMode() {
  SensingSettings saved;
  nvs.get(SENSING_SETTINGS_OFFSET, saved);
  return validSensingSettings(saved);
}
void clearPrediction() {
  memset(hist, 0, sizeof(hist));
  histI = 0; hkA = hkB = 0;
  rawState = stableState = ST_FREE;
}
void resetReadings() {
  hookA = {}; hookB = {};
  emaA = emaB = -1; dispA = dispB = 0;
  mutualValid = false; mutualAB = MUTUAL_CEIL; linkIdx = loadA = loadB = 0; bridged = false;
  sampler.frameReady = false;
  sampler.engine.releaseBoth();
}
void applySensingMode(uint8_t mode) {
  sensingMode = (SensingMode)mode;
  sensingRevision++; settingsRev++;
  resetReadings();
  hookCase.reset();
  hookViolation = false; rangeClean = 0;
  clearPrediction();
  calibrationSession.cancel();
  calibrationHandled = false;
  calibrationSaveError = "";
  loadSensingCalibration();
  baseline[0] = baseline[1] = 0; baselineAtMs = 0;
}

const char* stName(HookState s) { return s == ST_SHORT ? "STRONG LINK" : s == ST_HUMAN ? "WEAK LINK" : s == ST_CONTACT ? "CONTACT" : "FREE"; }
const char* hkName(uint8_t h) {
  if (prediction_calibration::validCalibration(calibration))
    return h == 3 ? "UNCERTAIN" : h == 1 ? (calibration.mode == 1 ? "HAND-LIKE" : "METAL-LIKE") : "BASELINE";
  return h == 2 ? "BELOW BASE" : h == 1 ? "ABOVE BASE" : "NEAR BASE";
}
bool predictionValid() { return mutualValid && hookA.valid && hookB.valid && hkA != 3 && hkB != 3; }
const char* predictionName() { return !predictOn ? "OFF" : predictionValid() ? stName(stableState) : "UNKNOWN"; }
const char* modeName(AlarmMode m) { return m == ALARM_SENSOR ? "SENSOR" : m == ALARM_BUCKLE ? "BUCKLE" : m == ALARM_HOOK ? "HOOK" : m == ALARM_MANUAL ? "MANUAL" : "NONE"; }
HookState classifyReading() {
  if (!mutualValid || !hookA.valid || !hookB.valid) return ST_FREE;
  if (mutualAB < mutShortMax) return ST_SHORT;
  if (mutualAB < mutBridgeMax) return ST_HUMAN;
  if ((hkA && hkA != 3) || (hkB && hkB != 3)) return ST_CONTACT;
  return ST_FREE;
}
void updateState() {
  bool calibrated = prediction_calibration::validCalibration(calibration);
  uint32_t referenceA = calibrated ? calibration.baselineA : baseA;
  uint32_t referenceB = calibrated ? calibration.baselineB : baseB;
  loadA = ((int32_t)dispA - (int32_t)referenceA) * (int32_t)gain;
  loadB = ((int32_t)dispB - (int32_t)referenceB) * (int32_t)gain;
  int32_t dA = (int32_t)dispA - (int32_t)referenceA, dB = (int32_t)dispB - (int32_t)referenceB;
  if (calibrated) {
    using namespace prediction_calibration;
    HookMatch a = calibratedHook(dispA, calibration.baselineA, calibration.deltaA, calibration.directionA);
    HookMatch b = calibratedHook(dispB, calibration.baselineB, calibration.deltaB, calibration.directionB);
    hkA = a == REFERENCE ? 1 : a == BASELINE ? 0 : 3;
    hkB = b == REFERENCE ? 1 : b == BASELINE ? 0 : 3;
  } else {
    hkA = dA < -(int32_t)hookDelta ? 2 : dA > (int32_t)hookDelta ? 1 : 0;
    hkB = dB < -(int32_t)hookDelta ? 2 : dB > (int32_t)hookDelta ? 1 : 0;
  }
  rawState = classifyReading();
  // Keep hkA/hkB. Clearing them would turn UNCERTAIN into a FREE label.
  if (!predictionValid()) { memset(hist, 0, sizeof(hist)); histI = 0; stableState = ST_FREE; return; }
  hist[histI] = (uint8_t)rawState;
  histI = (histI + 1) % 7;
  uint8_t c[4] = {};
  for (int i = 0; i < 7; i++) c[hist[i]]++;
  if (c[ST_SHORT] >= 2) stableState = ST_SHORT;
  else if (c[ST_HUMAN] >= 2) stableState = ST_HUMAN;
  else if (c[ST_CONTACT] >= 3) stableState = ST_CONTACT;
  else stableState = ST_FREE;
}
float shownValue(const CapStat& cap, float ema) {
  if (!cap.valid) return 0;
  return emaOn && ema >= 0 ? ema : (float)cap.med;
}
void noteAgg(float a, float b) {
  float v[2] = {a, b};
  uint8_t n[2] = {hookA.count, hookB.count};
  uint8_t t[2] = {hookA.timeouts, hookB.timeouts};
  for (uint8_t s = 0; s < AGG_SLOTS; s++) if (aggs[s].used) {
    for (uint8_t c = 0; c < 2; c++) {
      if (!aggs[s].frames[c]) { aggs[s].minv[c] = aggs[s].maxv[c] = v[c]; }
      if (v[c] < aggs[s].minv[c]) aggs[s].minv[c] = v[c];
      if (v[c] > aggs[s].maxv[c]) aggs[s].maxv[c] = v[c];
      aggs[s].sum[c] += v[c];
      aggs[s].frames[c]++; aggs[s].samples[c] += n[c]; aggs[s].timeouts[c] += t[c];
    }
  }
}
bool frameFresh() { return sampleSequence && (uint32_t)(millis() - sampleStamp) < 3000; }
bool caseStaleNoted = false;
void noteStaleCase() {
  bool stale = sampleSequence && !frameFresh();
  if (stale && !caseStaleNoted) { hookCase.reset(); caseStaleNoted = true; }
  if (!stale) caseStaleNoted = false;
}
void commitFrame() {
  hookA = sampler.engine.result(true, cfgMedian);
  hookB = sampler.engine.result(false, cfgMedian);
  mutualAB = sampler.engine.mutualValue(mutualValid);
  bridged = mutualValid && mutualAB < MUTUAL_CEIL;
  linkIdx = mutualValid && mutualAB ? (int32_t)(1000000UL / mutualAB) : 0;
  int32_t rawA = hookA.valid ? (int32_t)hookA.med : -1;
  int32_t rawB = hookB.valid ? (int32_t)hookB.med : -1;
  if (emaOn) {
    emaA = smoothHook(emaA, rawA, emaAlphaPct);
    emaB = smoothHook(emaB, rawB, emaAlphaPct);
    dispA = hookA.valid ? (uint32_t)emaA : 0;
    dispB = hookB.valid ? (uint32_t)emaB : 0;
  } else { emaA = emaB = -1; dispA = hookA.valid ? hookA.med : 0; dispB = hookB.valid ? hookB.med : 0; }
  bool touch = sensingMode == TOUCH;
  // Touch counts are not RC cycles (metal reads 0, which the RC rules call a short), so in TOUCH the
  // box makes no hook-case decision and raises no range alarm. /data reports both as unknown and the
  // backend touch classifier decides.
  if (touch) { hookCase.reset(); hookViolation = false; rangeClean = 0; }
  else hookCase.update(hookA.valid, hookB.valid, hookA.valid ? (int32_t)dispA : -1, hookB.valid ? (int32_t)dispB : -1, millis(), sensingMode == LOW_BATCH);
  if (predictOn && !touch) updateState();
  else if (touch) { memset(hist, 0, sizeof(hist)); histI = 0; stableState = ST_FREE; }
  bool viol = !touch && hookA.valid && hookB.valid && bothHooksInRanges((int32_t)hookA.med, (int32_t)hookB.med, hookRanges);
  if (viol) { hookViolation = true; rangeClean = 0; }
  else if (!touch && hookViolation && hookA.valid && hookB.valid) { if (++rangeClean >= 7) hookViolation = false; }
  sampleSequence++; if (!sampleSequence) sampleSequence = 1;
  sampleStamp = millis();
  frameDuration = sampler.frameMs;
  calibrationSession.observe(sampleStamp, hookA.med, hookB.med, hookA.valid, hookB.valid);
  noteAgg(shownValue(hookA, emaA), shownValue(hookB, emaB));
  sampler.ack();
}
bool updateBuckles() {
  if (!pinCheckOk) return false;
  uint32_t now = millis();
  bool anyOpen = false;
  for (int i = 0; i < 3; i++) {
    if (BUCKLE_PINS[i] < 0) continue;
    bool rd = digitalRead(BUCKLE_PINS[i]);
    if (rd != lastReading[i]) debounceAt[i] = now;
    if ((uint32_t)(now - debounceAt[i]) > DEBOUNCE_MS && rd != buckleState[i]) buckleState[i] = rd;
    lastReading[i] = rd;
    if (buckleState[i]) anyOpen = true;
  }
  return anyOpen;
}
void noteHook(const char* name, const PinIo& p) {
  ioRelease(p);
  delay(2);
  bool bled = !ioIsHigh(p);
  ioHigh(p);
  delayMicroseconds(300);
  bool highOk = ioIsHigh(p);
  uint32_t ceil = 4000u * cyclesPerUs;
  portDISABLE_INTERRUPTS();
  uint32_t t0 = cycleCount(), now = t0;
  ioRelease(p);
  while (ioIsHigh(p) && (now - t0 < ceil)) now = cycleCount();
  portENABLE_INTERRUPTS();
  uint32_t us = cyclesPerUs ? (now - t0) / cyclesPerUs : 0;
  if (!highOk) logEvent("%s GPIO%d reads LOW while driven HIGH. Short to GND?", name, p.pin);
  else if (!bled) logEvent("%s GPIO%d stayed HIGH when released. 100k bleed missing, or short to 3V3", name, p.pin);
  else if (us >= 4000) logEvent("%s GPIO%d did not fall within 4 ms after release", name, p.pin);
  else logEvent("%s GPIO%d discharge %u us (100k bleed to GND)", name, p.pin, (unsigned)us);
}
void wiringCheck() {
  if (!pinCheckOk) { logEvent("wiring check skipped: pin map is not valid"); return; }
  senseHold = true;
  noteHook("hook A", sampler.engine.pinA());
  noteHook("hook B", sampler.engine.pinB());
  for (int i = 0; i < 3; i++) {
    if (BUCKLE_PINS[i] < 0) { logEvent("buckle %d is not fitted", i + 1); continue; }
    logEvent("buckle %d GPIO%d reads %s%s", i + 1, BUCKLE_PINS[i], digitalRead(BUCKLE_PINS[i]) ? "OPEN" : "CLOSED", pinCheck.buckleExt[i] ? " (external pull-up)" : "");
  }
  sampler.engine.releaseBoth();
  senseHold = false;
}
uint32_t humPhases(uint32_t hz) { uint32_t a = hz, b = 50; while (b) { uint32_t t = a % b; a = b; b = t; } return hz / a; }
int aggTouch(const String& cid) {
  if (cid.length() < 4 || cid.length() > 10) return -1;
  for (unsigned i = 0; i < cid.length(); i++) {
    char c = cid[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) return -1;
  }
  uint32_t now = millis();
  int freeSlot = -1, oldest = 0;
  for (uint8_t i = 0; i < AGG_SLOTS; i++) {
    if (aggs[i].used && (uint32_t)(now - aggs[i].seen) > 10000) aggs[i].used = false;
    if (aggs[i].used && strcmp(aggs[i].cid, cid.c_str()) == 0) { aggs[i].seen = now; return i; }
    if (!aggs[i].used) freeSlot = i;
    else if (freeSlot < 0 && aggs[i].seen < aggs[oldest].seen) oldest = i;
  }
  int slot = freeSlot >= 0 ? freeSlot : oldest;
  memset(&aggs[slot], 0, sizeof(aggs[slot]));
  strncpy(aggs[slot].cid, cid.c_str(), sizeof(aggs[slot].cid) - 1);
  aggs[slot].used = true; aggs[slot].seen = now;
  float v[2] = {shownValue(hookA, emaA), shownValue(hookB, emaB)};
  for (uint8_t c = 0; c < 2; c++) { aggs[slot].minv[c] = aggs[slot].maxv[c] = v[c]; aggs[slot].sum[c] = v[c]; aggs[slot].frames[c] = sampleSequence ? 1 : 0; }
  return slot;
}

#include "hook_ranges_runtime.h"

void buildTelemetryJson(int slot, bool consumeImu) {
  bool fresh = frameFresh();
  noteStaleCase();
  bool reportA = hookA.valid && fresh && pinCheckOk;
  bool reportB = hookB.valid && fresh && pinCheckOk;
  bool up = cachedStaOk;
  char ranges[240];
  rangeJson(ranges, sizeof(ranges), hookRanges);
  const HookCaseLimits& L = activeHookLimits();
  bool touch = sensingMode == TOUCH;
  char hostLocal[40];
  snprintf(hostLocal, sizeof(hostLocal), "%s.local", hostName);
  jClear();
  jAddc('{'); jAdd(ranges);
  jAdd(",\"hook_case\":"); jQuoted(touch ? "UNKNOWN" : hookCaseCode(hookCase.shown()));
  jAdd(",\"hook_case_label\":"); jQuoted(touch ? "Not judged on the box in touch mode" : hookCaseLabel(hookCase.shown()));
  jAdd(",\"hook_case_id\":"); if (touch) jAdd("null"); else jAddu((unsigned)hookCase.shown());
  jAdd(",\"hook_case_anchored\":"); if (touch) jAdd("null"); else jAddb(hookCase.anchored());
  jAdd(",\"hook_case_frame\":"); jQuoted(touch ? "UNKNOWN" : hookCaseCode(hookCase.lastFrame()));
  jAdd(",\"hook_case_enabled\":"); jAddb(!touch);
  jAdd(",\"hook_range_alarm_enabled\":"); jAddb(!touch);
  jAdd(",\"case_base_ready\":"); jAddb(hookCase.baselineReady());
  jAdd(",\"case_base_a\":"); jAddi(hookCase.baselineA());
  jAdd(",\"case_base_b\":"); jAddi(hookCase.baselineB());
  jAdd(",\"hook_raw_a\":"); jAddi(reportA ? (int)hookA.med : -1);
  jAdd(",\"hook_raw_b\":"); jAddi(reportB ? (int)hookB.med : -1);
  jAdd(",\"sensing_mode\":"); jAddu((unsigned)sensingMode);
  jAdd(",\"sensing_name\":"); jQuoted(sensingModeName(sensingMode));
  jAdd(",\"sensing_revision\":"); jAddu(sensingRevision);
  jAdd(",\"device_name\":"); jQuoted(preferences.name);
  jAdd(",\"light_mode\":"); jAddb(preferences.light);
  if (touch) {
    const HookEngine& e = sampler.engine;
    jAdd(",\"touch_reads_per_cycle\":"); jAddu(e.touchReadsPerCycle());
    jAdd(",\"touch_cycles_per_frame\":"); jAddu(e.touchCyclesPerFrame());
    jAdd(",\"touch_cycles_dropped\":"); jAddu(e.touchCyclesDropped());
    jAdd(",\"a_read_p2p\":"); jAddu(hookA.readP2p);
    jAdd(",\"b_read_p2p\":"); jAddu(hookB.readP2p);
  }
  jAdd(",\"power_source\":"); jQuoted(powerSourceName());
  jAdd(",\"usb_power\":"); if (!vbusKnown) jAdd("null"); else jAddb(vbusPresent);
  jAdd(",\"fw_version\":"); jQuoted(FIRMWARE_VERSION);
  jAdd(",\"sample_seq\":"); jAddu(sampleSequence);
  jAdd(",\"sample_uptime_ms\":"); jAddu(sampleStamp);
  jAdd(",\"sample_age_ms\":"); jAddu(sampleSequence ? (uint32_t)(millis() - sampleStamp) : UINT32_MAX);
  jAdd(",\"uptime_ms\":"); jAddu((uint32_t)millis());
  jAdd(",\"prediction_calibrated\":"); jAddb(prediction_calibration::validCalibration(calibration));
  jAdd(",\"calibration_mode\":"); jQuoted(prediction_calibration::validCalibration(calibration) ? (calibration.mode == 1 ? "hand" : "metal") : "none");
  jAdd(",\"calibration_capture_mode\":"); jQuoted(calibrationSession.mode() == 1 ? "hand" : calibrationSession.mode() == 2 ? "metal" : "none");
  jAdd(",\"calibration_running\":"); jAddb(calibrationSession.running());
  jAdd(",\"calibration_step\":"); jAddu(calibrationSession.step());
  jAdd(",\"calibration_completed\":"); jAddu(calibrationSession.completedSteps());
  jAdd(",\"calibration_remaining_ms\":"); jAddu(calibrationSession.remainingMs(millis()));
  jAdd(",\"calibration_error\":"); jQuoted(calibrationSaveError[0] ? calibrationSaveError : calibrationSession.error());
  jAdd(",\"threshold_edit_revision\":"); jAddu(thresholdState.revision);
  jAdd(",\"threshold_edit_pending\":"); jAddb(thresholdState.pending);
  jAdd(",\"threshold_base_a\":"); jAddu(thresholdState.baseA);
  jAdd(",\"threshold_base_b\":"); jAddu(thresholdState.baseB);
  jAdd(",\"threshold_base_valid\":"); jAddb(thresholdState.baseValid);
  jAdd(",\"protocol\":\"elevox-v5/1\",\"firmware\":"); jQuoted(FIRMWARE_VERSION);
  jAdd(",\"mutual_valid\":"); jAddb(mutualValid && fresh);
  jAdd(",\"a_timeouts\":"); jAddu(hookA.timeouts);
  jAdd(",\"b_timeouts\":"); jAddu(hookB.timeouts);
  jAdd(",\"id\":"); jQuoted(deviceId);
  jAdd(",\"guard\":"); jQuoted(sensingMode == TOUCH ? "FLOAT" : sensingMode == V6_HIGH ? "HIGH" : "LOW");
  jAdd(",\"raw1\":"); jAddi(reportA ? (int)dispA : -1);
  jAdd(",\"raw2\":"); jAddi(reportB ? (int)dispB : -1);
  jAdd(",\"a_p2p\":"); jAddu(hookA.p2p);
  jAdd(",\"b_p2p\":"); jAddu(hookB.p2p);
  jAdd(",\"loadA\":"); jAddi((int)loadA);
  jAdd(",\"loadB\":"); jAddi((int)loadB);
  jAdd(",\"link\":"); jAddi((int)linkIdx);
  jAdd(",\"hkA\":"); jAddu(hkA);
  jAdd(",\"hkB\":"); jAddu(hkB);
  jAdd(",\"hkAn\":"); jQuoted(hkName(hkA));
  jAdd(",\"hkBn\":"); jQuoted(hkName(hkB));
  jAdd(",\"batt_pct\":"); jAddi(battPercent);
  jAdd(",\"batt_v\":"); jAddf(battOk ? battV : 0.0f, 2);
  jAdd(",\"b1\":"); jAddb(!buckleState[0]);
  jAdd(",\"b2\":"); jAddb(!buckleState[1]);
  jAdd(",\"b3\":"); jAddb(!buckleState[2]);
  jAdd(",\"threshold_a\":"); jAddu(thresholdA);
  jAdd(",\"threshold_b\":"); jAddu(thresholdB);
  jAdd(",\"hook_alarm_enabled\":"); jAddb(hookAlarmEnabled);
  jAdd(",\"buckle_alarm_enabled\":"); jAddb(buckleAlarmEnabled);
  jAdd(",\"hook_a_valid\":"); jAddb(reportA);
  jAdd(",\"hook_b_valid\":"); jAddb(reportB);
  jAdd(",\"hookviol\":"); if (touch) jAdd("null"); else jAddb(hookViolation);
  jAdd(",\"mutual\":"); jAddu(mutualAB);
  jAdd(",\"state\":"); jQuoted(predictionName());
  jAdd(",\"ema\":"); jAddb(emaOn);
  jAdd(",\"alpha\":"); jAddu(emaAlphaPct);
  jAdd(",\"predict\":"); jAddb(predictOn);
  jAdd(",\"msh\":"); jAddu(mutShortMax);
  jAdd(",\"mbr\":"); jAddu(mutBridgeMax);
  jAdd(",\"hd\":"); jAddu(hookDelta);
  jAdd(",\"gain\":"); jAddu(gain);
  jAdd(",\"baseA\":"); jAddu(baseA);
  jAdd(",\"baseB\":"); jAddu(baseB);
  jAdd(",\"pb\":"); jAddu(patBuckle);
  jAdd(",\"ph\":"); jAddu(patHook);
  jAdd(",\"pm\":"); jAddu(patManual);
  jAdd(",\"buzz\":"); jAddb(buzzEnabled);
  jAdd(",\"vol\":"); jAddu(buzzVol);
  jAdd(",\"passive\":"); jAddb(PASSIVE_PIEZO);
  jAdd(",\"alarm\":"); jAddb(curMode != ALARM_NONE);
  jAdd(",\"mode\":"); jQuoted(modeName(curMode));
  jAdd(",\"sta_up\":"); jAddb(up);
  jAdd(",\"sta_ip\":"); jQuoted(up ? cachedStaIp : "-");
  jAdd(",\"ap_ip\":"); jQuoted(cachedApIp);
  jAdd(",\"rssi\":"); jAddi(up ? WiFi.RSSI() : 0);
  jAdd(",\"heap\":"); jAddu(ESP.getFreeHeap());
  jAdd(",\"host\":"); jQuoted(hostLocal);
  jAdd(",\"fw\":"); jQuoted(FIRMWARE_VERSION);
  jAdd(",\"up\":"); jAddu((uint32_t)millis());
  jAdd(",\"sps\":"); jAddu(samplesPerSec);
  jAdd(",\"rev\":"); jAddu(settingsRev);
  jAdd(",\"mhz\":"); jAddu(cyclesPerUs);
  jAdd(",\"pins\":["); jAddi(HOOK_A_PIN); jAddc(','); jAddi(HOOK_B_PIN); jAddc(']');
  jAdd(",\"cfg\":{\"mode\":"); jAddu((unsigned)sensingMode);
  jAdd(",\"ceil\":"); jAddu(cfgCeilUs);
  jAdd(",\"samples\":"); jAddu(cfgSamples);
  jAdd(",\"hz\":"); jAddu(cfgHz);
  jAdd(",\"poll\":"); jAddu(cfgPoll);
  jAdd(",\"median\":"); jAddb(cfgMedian);
  jAdd(",\"ema\":"); jAddb(emaOn);
  jAdd(",\"alpha\":"); jAddu(emaAlphaPct);
  jAdd(",\"band\":3,\"contact\":10,\"cpf\":0,\"fk\":0}");
  const CapStat* caps[2] = {&hookA, &hookB};
  float emas[2] = {emaA, emaB};
  jAdd(",\"ch\":[");
  for (uint8_t i = 0; i < 2; i++) {
    if (i) jAddc(',');
    float frame = caps[i]->valid ? (float)caps[i]->med : 0;
    float value = shownValue(*caps[i], emas[i]);
    bool ok = (i == 0 ? reportA : reportB);
    jAdd("{\"valid\":"); jAddb(ok);
    jAdd(",\"v\":"); jAddf(value, 1);
    jAdd(",\"f\":"); jAddf(frame, 1);
    jAdd(",\"b\":"); jAddf(baseline[i], 1);
    jAdd(",\"p2p\":"); jAddu(caps[i]->p2p);
    uint32_t af = 0, as = 0, at = 0; float mn = 0, mx = 0, avg = 0;
    if (slot >= 0) {
      af = aggs[slot].frames[i]; as = aggs[slot].samples[i]; at = aggs[slot].timeouts[i];
      mn = aggs[slot].minv[i]; mx = aggs[slot].maxv[i]; avg = af ? aggs[slot].sum[i] / af : 0;
      aggs[slot].frames[i] = aggs[slot].samples[i] = aggs[slot].timeouts[i] = 0;
      aggs[slot].sum[i] = aggs[slot].minv[i] = aggs[slot].maxv[i] = 0;
    }
    jAdd(",\"af\":"); jAddu(af); jAdd(",\"as\":"); jAddu(as); jAdd(",\"at\":"); jAddu(at);
    jAdd(",\"mn\":"); jAddf(mn, 1); jAdd(",\"mx\":"); jAddf(mx, 1); jAdd(",\"avg\":"); jAddf(avg, 1);
    jAddc('}');
  }
  jAdd("],\"imu\":{\"ok\":"); jAddb(imu.present);
  jAdd(",\"who\":"); jAddu(imu.who); jAdd(",\"rate\":"); jAddu(imu.rate); jAdd(",\"ovf\":"); jAddu(imu.overflows);
  jAdd(",\"n\":"); jAddu(imu.aggN); jAdd(",\"mn\":"); jAddf(imu.aggMin, 3); jAdd(",\"mx\":"); jAddf(imu.aggMax, 3);
  jAdd(",\"jk\":"); jAddf(imu.aggJerk, 1); jAdd(",\"mag\":"); jAddf(imu.mag, 3); jAdd(",\"rms\":"); jAddf(imu.rms, 3);
  jAdd(",\"ax\":"); jAddf(imu.ax, 3); jAdd(",\"ay\":"); jAddf(imu.ay, 3); jAdd(",\"az\":"); jAddf(imu.az, 3);
  jAdd(",\"st\":"); jAddu((unsigned)motionState()); jAdd(",\"fall\":"); jAddb(imu.fallLatched);
  jAdd(",\"fallAgo\":"); jAddu(imu.fallLatched ? (uint32_t)(millis() - imu.fallAt) : 0u);
  jAdd(",\"fallFf\":"); jAddu(imu.fallFfMs); jAdd(",\"fallPeak\":"); jAddf(imu.fallPeak, 2);
  jAdd(",\"cnt\":["); jAddu(imu.nFreeFall); jAddc(','); jAddu(imu.nImpact); jAddc(','); jAddu(imu.nFall);
  jAddc(','); jAddu(imu.nRapid); jAddc(','); jAddu(imu.nRash);
  jAdd("],\"rev\":"); jAddu(motionRev);
  jAdd(",\"cfg\":{\"ff\":"); jAddu(mcfg.ffMilliG); jAdd(",\"ffms\":"); jAddu(mcfg.ffMs);
  jAdd(",\"imp\":"); jAddu(mcfg.impactDeciG); jAdd(",\"jerk\":"); jAddu(mcfg.jerkGps);
  jAdd(",\"rash\":"); jAddu(mcfg.rashCentiG); jAdd(",\"rashms\":"); jAddu(mcfg.rashMs);
  jAdd(",\"imuhz\":"); jAddu(mcfg.imuHz); jAdd("}}");
  if (consumeImu) imu.aggN = 0;
  uint32_t heapTotal = ESP.getHeapSize(), heapFree = ESP.getFreeHeap();
  jAdd(",\"sys\":{\"ok\":"); jAddb(idleHooksOk);
  jAdd(",\"c0\":"); jAddu(cpuPct[0]); jAdd(",\"c1\":"); jAddu(cpuPct[1]);
  jAdd(",\"sn\":"); jAddf(sensePct, 1);
  jAdd(",\"ht\":"); jAddu(heapTotal); jAdd(",\"hf\":"); jAddu(heapFree);
  jAdd(",\"hm\":"); jAddu(ESP.getMinFreeHeap()); jAdd(",\"ds\":"); jAddu(server.droppedIdle); jAddc('}');
  jAdd(",\"bat\":{\"ok\":"); jAddb(battOk); jAdd(",\"v\":"); jAddf(battV, 3);
  jAdd(",\"lo\":"); jAddf(BATT_LOW_V, 2); jAdd(",\"cr\":"); jAddf(BATT_CRIT_V, 2);
  jAdd(",\"pin\":"); jAddi(BATT_PIN); jAdd(",\"pct\":"); jAddi(battPercent); jAddc('}');
  jAdd(",\"wifi\":{\"ap\":"); jAddb(apRunning); jAdd(",\"apKeep\":"); jAddb(apKeepOn);
  jAdd(",\"apSsid\":"); jQuoted(apSsid); jAdd(",\"apIp\":"); jQuoted(cachedApIp);
  jAdd(",\"sta\":"); jAddb(up); jAdd(",\"staSsid\":"); jQuoted(up ? cachedStaSsid : "");
  jAdd(",\"staIp\":"); jQuoted(up ? cachedStaIp : "");
  jAdd(",\"trying\":"); jAddb(staConnecting); jAdd(",\"trySsid\":");
  jQuoted(staConnecting && staTarget >= 0 && staTarget < (int)wifiCount ? wifiNets[staTarget].ssid : "");
  jAdd(",\"host\":"); jQuoted(hostName); jAdd(",\"def\":"); jAddi((int)wifiDefault); jAdd(",\"nets\":[");
  for (uint8_t i = 0; i < wifiCount; i++) {
    if (i) jAddc(',');
    jAdd("{\"ssid\":"); jQuoted(wifiNets[i].ssid);
    jAdd(",\"def\":"); jAddb(wifiDefault == (int8_t)i); jAddc('}');
  }
  jAdd("]}");
  jAdd(",\"baseAt\":"); jAddu(baselineAtMs);
  jAdd(",\"rst\":"); jQuoted(rstText);
  jAdd(",\"buckles\":[");
  jAddb(buckleState[0]); jAddc(',');
  jAddb(buckleState[1]); jAddc(',');
  jAddb(buckleState[2]); jAddc(']');
  jAdd(",\"buckle_pins\":["); jAddi(BUCKLE_PINS[0]); jAddc(','); jAddi(BUCKLE_PINS[1]); jAddc(','); jAddi(BUCKLE_PINS[2]); jAddc(']');
  jAdd(",\"alarm_detail\":{\"cause\":"); jQuoted(modeName(curMode));
  jAdd(",\"manual\":"); jAddb(alarmActive);
  jAdd(",\"sensor_ok\":"); jAddb(pinCheckOk && fresh && hookA.valid && hookB.valid && imu.present);
  jAdd(",\"buckle_alarm\":"); jAddb(buckleAlarmEnabled); jAddc('}');
  jAdd(",\"pin_check\":{\"ok\":"); jAddb(pinCheckOk);
  jAdd(",\"reason\":"); jQuoted(pinCheck.text); jAddc('}');
  jAdd(",\"limits\":{\"short\":"); jAddi(L.shortMax); jAdd(",\"metal\":"); jAddi(L.metalMin);
  jAdd(",\"mixed\":"); jAddi(L.mixedMin); jAdd(",\"bridge\":"); jAddi(L.bridgeMin);
  jAdd(",\"held\":"); jAddi(L.heldMin); jAdd(",\"mdiff\":"); jAddi(L.metalDiff);
  jAdd(",\"handa\":"); jAddi(L.handDiffA); jAdd(",\"handb\":"); jAddi(L.handDiffB);
  jAdd(",\"body\":"); jAddi(L.bodyDrop); jAddc('}');
  jAdd(",\"power\":{\"state\":\"ON\",\"key\":"); jAddb(pwrPressed);
  jAdd(",\"hold_ms\":"); jAddu(POWER_HOLD_MS); jAdd(",\"on_reason\":"); jQuoted(powerOnReason); jAddc('}');
  jAdd(",\"batt_led\":{\"color\":"); jQuoted(battLedColorName());
  jAdd(",\"on\":"); jAddb(battLedOn()); jAdd(",\"pct\":"); jAddf(battOk ? battPctF : 0.0f, 1);
  jAdd(",\"cal\":"); jAddf(battCal, 4); jAddc('}');
  jAdd(",\"esp32_defaults_unvalidated\":true,\"ev\":[");
  uint32_t since = server.hasArg("ev") ? (uint32_t)server.arg("ev").toInt() : 0;
  uint32_t first = eventCount > EVENT_SLOTS ? eventCount - EVENT_SLOTS + 1 : 1;
  if (since + 1 > first) first = since + 1;
  for (uint32_t id = first; id <= eventCount; id++) {
    const Event& e = events[(id - 1) % EVENT_SLOTS];
    if (id != first) jAddc(',');
    jAddc('['); jAddu(e.id); jAddc(','); jAddu(e.ms); jAddc(','); jQuoted(e.text); jAddc(']');
  }
  jAdd("]}");
  jDone();
}
void handleData() {
  int slot = server.hasArg("cid") ? aggTouch(server.arg("cid")) : -1;
  buildTelemetryJson(slot, true);
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Access-Control-Allow-Origin", "*");   // read-only telemetry: lets the website's browser scan read it
  server.send(200, "application/json", jsonBuf);
}
// The bench page is gzip in flash; every browser in use accepts Content-Encoding: gzip.
void sendIndexPage() {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Content-Encoding", "gzip");
  server.send_P(200, "text/html", (const char*)INDEX_HTML_GZ, INDEX_HTML_GZ_LEN);
}
void handleBench() {
  const int N = 20;
  uint32_t t0 = micros();
  size_t bytes = 0;
  for (int i = 0; i < N; i++) { buildTelemetryJson(-1, false); bytes = jsonAt; }
  uint32_t jsonUs = (micros() - t0) / (uint32_t)N;
  jClear();
  jAdd("{\"fw\":"); jQuoted(FIRMWARE_VERSION);
  jAdd(",\"jsonUs\":"); jAddu(jsonUs);
  jAdd(",\"jsonBytes\":"); jAddu((uint32_t)bytes);
  jAdd(",\"jsonN\":"); jAddu((uint32_t)N);
  jAdd(",\"heap\":"); jAddu(ESP.getFreeHeap());
  jAdd(",\"sps\":"); jAddu(samplesPerSec);
  jAdd(",\"sensePct\":"); jAddf(sensePct, 1);
  jAdd(",\"cpu0\":"); jAddu(cpuPct[0]);
  jAdd(",\"cpu1\":"); jAddu(cpuPct[1]);
  jAdd(",\"hz\":"); jAddu(cfgHz);
  jAddc('}');
  jDone();
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", jsonBuf);
}
void handleSettings() {
  long v; const char* bad = nullptr;
  uint8_t nextMode = (uint8_t)sensingMode;
  uint8_t nextSamples = cfgSamples;
  bool nextMedian = cfgMedian, nextEma = emaOn;
  uint16_t nextHz = cfgHz, nextPoll = cfgPoll, nextCeil = cfgCeilUs;
  uint8_t nextAlpha = emaAlphaPct;
  if (server.hasArg("mode")) { if (argInRange("mode", 0, 3, v)) nextMode = (uint8_t)v; else bad = "mode must be 0, 1, 2 or 3"; }
  if (server.hasArg("ceil")) { if (argInRange("ceil", 200, 4000, v)) nextCeil = (uint16_t)v; else bad = "timeout must be 200-4000 us"; }
  if (server.hasArg("n")) { if (argInRange("n", 1, MAX_HOOK_SAMPLES, v)) nextSamples = (uint8_t)v; else bad = "n must be 1-64"; }
  if (server.hasArg("hz")) {
    if (argInRange("hz", 200, 1600, v) && (uint32_t)v * 2 <= 6400 && humPhases((uint32_t)v) >= 4) nextHz = (uint16_t)v;
    else bad = "hz must be 200, 400, 800 or 1600";
  }
  if (server.hasArg("poll")) { if (argInRange("poll", 50, 5000, v)) nextPoll = (uint16_t)v; else bad = "poll must be 50-5000 ms"; }
  if (server.hasArg("median")) { if (argInRange("median", 0, 1, v)) nextMedian = v; else bad = "median must be 0 or 1"; }
  if (server.hasArg("ema")) { if (argInRange("ema", 0, 1, v)) nextEma = v; else bad = "ema must be 0 or 1"; }
  if (server.hasArg("alpha")) { if (argInRange("alpha", 1, 100, v)) nextAlpha = (uint8_t)v; else bad = "alpha must be 1-100"; }
  if (bad) { server.send(400, "text/plain", bad); return; }
  if (nextMode != (uint8_t)sensingMode && calibrationSession.running()) {
    server.send(409, "text/plain", "Finish or cancel calibration before changing sensing mode");
    return;
  }
  bool measure = nextMode != (uint8_t)sensingMode || nextSamples != cfgSamples || nextMedian != cfgMedian || nextHz != cfgHz || nextCeil != cfgCeilUs;
  if (nextMode != (uint8_t)sensingMode || !hasSavedSensingMode()) {
    if (!saveSensingMode(nvs, nextMode)) { server.send(500, "text/plain", "Sensing mode could not be saved; previous mode retained"); return; }
  }
  cfgSamples = nextSamples; cfgMedian = nextMedian; cfgHz = nextHz; cfgPoll = nextPoll; cfgCeilUs = nextCeil;
  emaOn = nextEma; emaAlphaPct = nextAlpha;
  writeSenseTune();
  if (!saveConfig()) { server.send(500, "text/plain", "Configuration could not be persisted"); return; }
  settingsRev++;
  if (nextMode != (uint8_t)sensingMode) applySensingMode(nextMode);
  else if (measure) { resetReadings(); hookCase.reset(); baseline[0] = baseline[1] = 0; baselineAtMs = 0; }
  else if (!emaOn) emaA = emaB = -1;
  logEvent("measure rev %u: %s %u us n=%u %u/s %s ema=%s", (unsigned)settingsRev, sensingModeName(sensingMode), (unsigned)cfgCeilUs, (unsigned)cfgSamples, (unsigned)cfgHz, cfgMedian ? "median" : "mean", emaOn ? "on" : "off");
  server.send(200, "application/json", String("{\"rev\":") + settingsRev + "}");
}
void handleBaseline() {
  String a = server.arg("action");
  if (a == "clear") { baseline[0] = baseline[1] = 0; baselineAtMs = 0; settingsRev++; logEvent("baseline cleared"); }
  else if (a == "capture") {
    baseline[0] = hookA.valid ? shownValue(hookA, emaA) : 0;
    baseline[1] = hookB.valid ? shownValue(hookB, emaB) : 0;
    baselineAtMs = millis(); if (!baselineAtMs) baselineAtMs = 1;
    settingsRev++;
    logEvent("baseline: %.0f %.0f", baseline[0], baseline[1]);
  } else { server.send(400, "text/plain", "action must be capture or clear"); return; }
  server.send(200, "application/json", "{\"ok\":true}");
}
void handleMotion() {
  if (server.hasArg("clear")) {
    bool was = imu.fallLatched; imu.fallLatched = false; imu.fallPeak = 0; imu.fallFfMs = 0;
    logEvent(was ? "fall alert cleared from the page" : "clear fall alert pressed (no alert was active)");
    server.send(200, "application/json", "{\"ok\":true}");
    return;
  }
  MotionCfg next = mcfg; long v; const char* bad = nullptr;
  if (server.hasArg("ff")) { if (argInRange("ff", 100, 900, v)) next.ffMilliG = (uint16_t)v; else bad = "ff must be 100-900 milli-g"; }
  if (server.hasArg("ffms")) { if (argInRange("ffms", 50, 2000, v)) next.ffMs = (uint16_t)v; else bad = "ffms must be 50-2000 ms"; }
  if (server.hasArg("imp")) { if (argInRange("imp", 15, 160, v)) next.impactDeciG = (uint16_t)v; else bad = "imp must be 15-160"; }
  if (server.hasArg("jerk")) { if (argInRange("jerk", 5, 2000, v)) next.jerkGps = (uint16_t)v; else bad = "jerk must be 5-2000 g/s"; }
  if (server.hasArg("rash")) { if (argInRange("rash", 5, 400, v)) next.rashCentiG = (uint16_t)v; else bad = "rash must be 5-400"; }
  if (server.hasArg("rashms")) { if (argInRange("rashms", 200, 10000, v)) next.rashMs = (uint16_t)v; else bad = "rashms must be 200-10000 ms"; }
  if (server.hasArg("imuhz")) { if (argInRange("imuhz", 50, 200, v) && (v == 50 || v == 100 || v == 200)) next.imuHz = (uint16_t)v; else bad = "imuhz must be 50, 100 or 200"; }
  if (bad) { server.send(400, "text/plain", bad); return; }
  bool rateChanged = next.imuHz != mcfg.imuHz;
  mcfg = next; motionRev++;
  if (rateChanged && imu.present) { if (imuSetRate()) { imuFifoReset(); imuResetDetectors(); } else imuLost("rate change failed"); }
  logEvent("motion rev %u: %u/s", (unsigned)motionRev, (unsigned)mcfg.imuHz);
  server.send(200, "application/json", String("{\"rev\":") + motionRev + "}");
}
// BATTERY only when USB 5 V is measured absent (VBUS_SENSE_PIN) and the battery divider reads a cell.
// The battery divider alone cannot tell: a cell still reads while USB is plugged in. USB present is not
// reported as USB_PC because a PC, a mains charger and a power bank look the same here; usb_power says it.
const char* powerSourceName() {
  if (vbusKnown && !vbusPresent && battOk) return "BATTERY";
  return "UNKNOWN";
}
void vbusService() {
  static uint32_t last = 0;
  if (VBUS_SENSE_PIN < 0 || millis() - last < 500) return;
  last = millis();
  uint32_t mv = 0;
  for (uint8_t k = 0; k < 8; k++) mv += analogReadMilliVolts(VBUS_SENSE_PIN);
  bool present = mv / 8.0f / 1000.0f * VBUS_DIVIDER >= VBUS_PRESENT_V;
  if (vbusKnown && present != vbusPresent) logEvent(present ? "USB power connected" : "USB power removed");
  vbusPresent = present;
  vbusKnown = true;
}
float battReadUncal(uint8_t n) {
  uint32_t mv = 0;
  for (uint8_t k = 0; k < n; k++) mv += analogReadMilliVolts(BATT_PIN);
  return mv / (float)n / 1000.0f * BATT_DIVIDER;
}
void battLoadCal() {
  Preferences p;
  if (!p.begin("power", true)) return;
  float c = p.getFloat("bcal", BATT_CAL);
  p.end();
  if (c >= 0.85f && c <= 1.15f) battCal = c;
}
bool battSaveCal(float c) {
  Preferences p;
  if (!p.begin("power", false)) return false;
  bool ok = p.putFloat("bcal", c) > 0;
  p.end();
  return ok;
}
// Sampled once a second; the EMA (alpha 0.1) smooths over about 10 s. force: read now (setup, cal).
void battService(bool force = false) {
  static uint32_t last = 0;
  vbusService();
  if (BATT_PIN < 0 || (!force && millis() - last < 1000)) return;
  last = millis();
  battRawV = battReadUncal(16);
  float v = battRawV * battCal;
  if (v < 1.0f) {
    if (battOk) logEvent("battery reading lost (GPIO%d)", BATT_PIN);
    battOk = false; battPercent = 0; battPctF = 0; battBand = BAND_UNKNOWN;
    return;
  }
  battV = battOk ? battV + 0.1f * (v - battV) : v;
  battOk = true;
  battPctF = battPercentFromV(battV);
  battPercent = (int)(battPctF + 0.5f);
  battBandUpdate(battPctF);
  uint8_t lvl = battV < BATT_CRIT_V ? 2 : battV < BATT_LOW_V ? 1 : 0;
  if (lvl > battLevel) { logEvent(lvl == 2 ? "BATTERY CRITICAL: %.2f V" : "battery low: %.2f V", battV); battLevel = lvl; }
  else if (lvl < battLevel && battV > (battLevel == 2 ? BATT_CRIT_V : BATT_LOW_V) + 0.05f) { logEvent("battery back to %.2f V", battV); battLevel = lvl; }
}
// Serial commands: "cal <mV>" (cell voltage measured at J1.1 with a meter), "cal reset", "bat".
void serialCommands() {
  static char line[32];
  static uint8_t n = 0;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c != '\n' && c != '\r') { if (n < sizeof(line) - 1) line[n++] = c; continue; }
    if (!n) continue;
    line[n] = 0; n = 0;
    if (strcmp(line, "bat") == 0) {
      Serial.printf("battery %s: %.3f V (raw %.3f V x cal %.4f), %.1f%%, LED %s\n", battOk ? "ok" : "no reading",
                    battV, battRawV, battCal, battPctF, battLedColorName());
    } else if (strcmp(line, "cal reset") == 0) {
      battCal = BATT_CAL;
      Serial.println(battSaveCal(battCal) ? "battery calibration reset to 1.0000" : "could not save calibration");
      battOk = false; battService(true);
    } else if (strncmp(line, "cal ", 4) == 0) {
      long mv = atol(line + 4);
      float raw = BATT_PIN >= 0 ? battReadUncal(64) : 0;
      if (mv < 2500 || mv > 4500) Serial.println("cal: give the meter reading in mV, 2500-4500 (e.g. cal 3987)");
      else if (raw < 1.0f) Serial.println("cal: no battery reading on VBAT_SNS");
      else {
        float c = mv / 1000.0f / raw;
        if (c < 0.85f || c > 1.15f) Serial.printf("cal: gain %.4f is outside 0.85-1.15. Check R3/R4 and the meter\n", c);
        else if (!battSaveCal(c)) Serial.println("cal: could not save");
        else {
          battCal = c; battOk = false; battService(true);
          logEvent("battery calibrated: gain %.4f (meter %ld mV, ADC %.3f V)", c, mv, raw);
        }
      }
    } else Serial.printf("unknown command '%s'. Use: bat | cal <mV> | cal reset\n", line);
  }
}
void updateStats() {
  static uint32_t stampUs = 0, idlePrev[2] = {};
  if (millis() - rateStamp < 1000) return;
  uint32_t nowUs = micros();
  uint64_t el = (uint64_t)(nowUs - stampUs) * cyclesPerUs;
  samplesPerSec = rateStamp ? totalSamples * 1000 / (millis() - rateStamp) : 0;
  totalSamples = 0;
  imu.rate = rateStamp ? imu.rateCount * 1000 / (millis() - rateStamp) : 0;
  imu.rateCount = 0; rateStamp = millis();
  if (el > 0) {
    for (uint8_t k = 0; k < 2; k++) {
      uint32_t a = idleAcc[k], d = a - idlePrev[k]; idlePrev[k] = a;
      float busy = 100.0f - (float)d * 100.0f / (float)el;
      cpuPct[k] = busy < 0 ? 0 : busy > 100 ? 100 : (uint8_t)(busy + 0.5f);
    }
    sensePct = (float)senseCyc * 100.0f / (float)el; if (sensePct > 100) sensePct = 100;
  }
  senseCyc = 0; stampUs = nowUs;
}
void serialStatus() {
  static uint32_t last = 0;
  if (millis() - last < 1000) return;
  last = millis();
  Serial.printf("[%s] A=%d B=%d link=%u case=%s alarm=%s heap=%u\n", sensingModeName(sensingMode),
    hookA.valid ? (int)hookA.med : -1, hookB.valid ? (int)hookB.med : -1, (unsigned)mutualAB,
    sensingMode == TOUCH ? "UNKNOWN" : hookCaseCode(hookCase.shown()), modeName(curMode), (unsigned)ESP.getFreeHeap());
}

#include "tuning_transaction.h"
#include "wifi_runtime.h"
#include "legacy_routes.h"

void setup() {
  Serial.begin(115200);
  powerBootGate();   // OFF: times the wake press and goes back to sleep unless the key is held 3 s
  cyclesPerUs = getCpuFrequencyMhz();
  nvs.begin();
  loadConfig();
  hookRanges = loadHookRanges(nvs);
  loadHookLimits(nvs);
  loadSenseTune();
  hookAlarmEnabled = true;
  buckleAlarmEnabled = true;
  uint32_t chip = (uint32_t)(ESP.getEfuseMac() >> 24) & 0xFFFFFF;
  snprintf(hostName, sizeof(hostName), "sbox-%06x", (unsigned)chip);
  snprintf(apSsid, sizeof(apSsid), "SBox-%06x", (unsigned)chip);
  snprintf(deviceId, sizeof(deviceId), "SBOX-%06X", (unsigned)chip);
  nvs.get(1024, preferences);
  if (!validPreferences(preferences)) preferences = makePreferences(apSsid, false);
  else { strncpy(apSsid, preferences.name, sizeof(apSsid) - 1); apSsid[sizeof(apSsid) - 1] = 0; }
  sensingMode = (SensingMode)loadSensingMode(nvs);
  loadSensingCalibration();
  pinCheck = checkPins();
  pinCheckOk = pinCheck.ok;
  rstText = resetReasonText();
  logEvent("boot %s, reset: %s, CPU %u MHz", FIRMWARE_VERSION, rstText, (unsigned)cyclesPerUs);
  logEvent("power ON: %s", powerOnReason);
  if (cyclesPerUs != 240) logEvent("CPU is not 240 MHz. Cycle defaults assume 240. Set CPU Frequency to 240 MHz");
  logEvent("scaled defaults are unvalidated on ESP32. Recapture baseline from a CSV");
  if (!pinCheckOk) logEvent("PIN MAP INVALID: %s. Sensing is off and the SENSOR alarm is held", pinCheck.text);
  else {
    if (pinCheck.text[0]) logEvent("%s", pinCheck.text);
    pinMode(HOOK_A_PIN, INPUT); pinMode(HOOK_B_PIN, INPUT);
    sampler.engine.bind(HOOK_A_PIN, HOOK_B_PIN);
    for (int i = 0; i < 3; i++) {
      if (BUCKLE_PINS[i] < 0) { buckleState[i] = lastReading[i] = false; continue; }
      pinMode(BUCKLE_PINS[i], pinIsInputOnly(BUCKLE_PINS[i]) ? INPUT : INPUT_PULLUP);
      buckleState[i] = lastReading[i] = digitalRead(BUCKLE_PINS[i]);
    }
    if (LED_PIN >= 0) { pinMode(LED_PIN, OUTPUT); digitalWrite(LED_PIN, LED_ACTIVE_HIGH ? LOW : HIGH); }
    if (BUZZER_PIN >= 0) { pinMode(BUZZER_PIN, OUTPUT); digitalWrite(BUZZER_PIN, LOW); }
  }
  if (ACC_INT1_PIN >= 0) pinMode(ACC_INT1_PIN, INPUT);
  if (ACC_INT2_PIN >= 0) pinMode(ACC_INT2_PIN, INPUT);
  ledInit();
  idleHooksOk = esp_register_freertos_idle_hook_for_cpu(idleHook0, 0) == ESP_OK;
  idleHooksOk = (esp_register_freertos_idle_hook_for_cpu(idleHook1, 1) == ESP_OK) && idleHooksOk;
  Wire.begin(IMU_SDA, IMU_SCL, 400000);
  Wire.setTimeOut(20);
  if (BATT_PIN >= 0) {
    pinMode(BATT_PIN, INPUT); analogReadResolution(12);
    battLoadCal();
    battService(true);
    if (battOk) logEvent("battery %.2f V, %d%% (cal %.4f)", battV, battPercent, battCal);
    else logEvent("no battery reading on VBAT_SNS GPIO%d", BATT_PIN);
  }
  battLedShow();   // battery LED for 10 s after power-on
  if (VBUS_SENSE_PIN >= 0) { pinMode(VBUS_SENSE_PIN, INPUT); analogReadResolution(12); }
  if (!imuInit()) logEvent("ADXL345 not found at 0x53 on SDA GPIO%d / SCL GPIO%d. SENSOR alarm stays on until it answers", IMU_SDA, IMU_SCL);
  wifiLoad();
  WiFi.persistent(false);
  WiFi.setSleep(false);
  WiFi.setHostname(hostName);
  WiFi.mode(WIFI_AP);
  wifiStartAp();
  if (wifiAutoConnect && wifiDefault >= 0) wifiConnectSlot(wifiDefault);
  httpUpdater.setup(&server, "/update");
  setupEndpoints();
  reportRoutes(server);
  server.begin();
  ArduinoOTA.setHostname(hostName);
  ArduinoOTA.onStart([]() { otaBusy = true; buzzOff(); logEvent("OTA update started"); });
  ArduinoOTA.onEnd([]() { otaBusy = false; });
  ArduinoOTA.onError([](ota_error_t e) { otaBusy = false; logEvent("OTA error %u", (unsigned)e); });
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);
  elevox_report::powerState = "ON";
  reportBegin(deviceId, FIRMWARE_VERSION, hostName, []() -> const char * { return sensingModeName(sensingMode); });
  rateStamp = millis();
  if (pinCheckOk) wiringCheck();
  Serial.printf("%s ready: hotspot %s, http://192.168.4.1/\n", FIRMWARE_VERSION, apSsid);
  Serial.println("power key: press <1 s = battery LED, hold 3 s = OFF. Serial: bat | cal <mV> | cal reset");
}
void loop() {
  ArduinoOTA.handle();
  if (otaBusy) { delay(1); return; }
  server.handleClient();
  dnsServer.processNextRequest();
  wifiService();
  serviceDeviceSettings();
  serviceCalibration();
  bool behind = false;
  if (pinCheckOk && !senseHold) {
    uint32_t t0 = cycleCount();
    uint32_t ceil = (uint32_t)cfgCeilUs * cyclesPerUs;
    if (ceil > CYCLE_CAP) ceil = CYCLE_CAP;
    uint32_t mark = sampler.taken;
    behind = sampler.service(cfgHz, sensingMode, cfgSamples, ceil, cfgMedian);
    if (sampler.frameReady) commitFrame();
    totalSamples += sampler.taken - mark;
    senseCyc += cycleCount() - t0;
  }
  imuService();
  battService();
  uint32_t now = millis();
  powerKeyService(now);   // hold 3 s: OFF (does not return)
  battLedService(now);
  serialCommands();
  noteStaleCase();
  bool anyOpen = updateBuckles();
  if (alarmActive && pulseExpired(now, alarmStartTime)) alarmActive = false;
  bool sensorOk = pinCheckOk && frameFresh() && hookA.valid && hookB.valid && imu.present;
  AlarmMode want = selectAlarmMode(anyOpen, buckleAlarmEnabled, sensorOk, hookViolation, alarmActive);
  if (want != curMode) {
    curMode = want;
    patternReset(now);
    if (want == ALARM_NONE) buzzOff();
    else if (pinCheckOk) buzzOn(freqFor(want));
    logEvent("alarm %s", modeName(want));
  }
  if (pinCheckOk) { serviceBuzzer(curMode, now); setAlarmLed(curMode); }
  serialStatus();
  updateStats();
  if (!behind) {
    int32_t slack = pinCheckOk && !senseHold ? (int32_t)(sampler.nextDueUs() - micros()) : 1500;
    if (slack >= 1500) delay(1);
    else if (slack > 40) delayMicroseconds((uint32_t)slack - 20);
  }
}

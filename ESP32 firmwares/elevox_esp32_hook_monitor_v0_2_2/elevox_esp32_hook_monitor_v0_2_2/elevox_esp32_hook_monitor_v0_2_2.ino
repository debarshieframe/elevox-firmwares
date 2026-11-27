/*
  Elevox Harness Node A19  |  ESP32 firmware: Hook Monitor  |  v0.2.2-esp32  (2026-11-26)
  Eframe Infomedia Pvt. Ltd.   BENCH FIRMWARE. Not EN362 certified. Not for boxes on workers.

  Port of Hook Monitor v0.1.2 (STM32F411 + ESP-07S) to a single ESP32-WROOM-32UE on the A19 board.
  The STM32, the UART link, the STM32 OTA flasher and the RC discharge sensing are gone.
  v0.2.2 (Ankit, 26 Nov): OFF by default when the cell is connected; battery colour on a single tap.
  v0.2.1: checked against the real v0.1.2 / v0.1.1 sources. /data hooks are integers again (counts x10, as
  v0.1.2 sends 0.1 pF), a radio change no longer drops the site Wi-Fi, /s sends 25 samples per reply in debug.

  WHAT IT DOES
  - Hooks: ESP32 touch pads, Hook A GPIO12 (T5), Hook B GPIO14 (T6). No RC circuits.
    One frame = 40 touchRead() per hook with random 4-7 ms gaps (about 220 ms, about 4.5 frames/s),
    which breaks the 50 Hz beat seen on A19. Frame value = mean of sorted samples 10..25 (drops the
    upward mains spikes), x10 as an integer, so 26.4 counts travels as 264 (page and /data alike).
    Units are raw touch counts: LOWER = MORE CONTACT (free about 26, hand 7-9, grounded metal 0 on the
    15 Oct bench box). Touch cannot detect a cut wire: it reads like a free hook.
  - Alarm (unchanged rule): up to 8 rows, each = hook A range AND hook B range, typed Safe or Alarm.
      1. any Alarm row matches -> alarm (mode HOOK)
      2. else any Safe row matches -> quiet
      3. else, if at least one Safe row exists -> alarm
    Fast to alarm (one frame), quiet only after 1 s clean. Alarm switch OFF silences HOOK/SENSOR.
    /trigger = 10 s MANUAL alarm (sounds regardless), /stop clears MANUAL only.
  - Power button SW1 (GPIO35, R17 pull-up, LOW = pressed):
      single tap while ON = battery colour for 3 s (red < 20 %, yellow < 60 %, green >= 60 %).
                            A tap is a press of 30 ms to under 1 s, shown on release.
      hold 3 s while ON   = OFF, always allowed (Ankit, 26 Nov): long beep, Wi-Fi off, deep sleep.
      hold 3 s while OFF  = ON (two beeps, battery colour 2 s). A shorter press goes straight back to sleep.
    OFF by default: cell connected, RESET button (SW2/EN) and brownout start OFF (deep sleep).
    A software reset, OTA reboot, crash or watchdog can only happen while ON, so those come back ON.
  - Open hotspot "Elevox-XXXXXX" (no password), page at http://192.168.4.1 (Hooks, Connectivity,
    Alarm, Update). Up to 5 saved site networks, radio channel auto/fixed, 802.11b switch.
  - GET /data legacy JSON for the backend poller. Default:
      {"id":..,"raw1":int,"raw2":int,"b1":true,"b2":true,"b3":true,"mode":..,"alarm":bool,
       "batt_pct":int,"batt_v":float}
    raw = touch counts x10 as an integer (264 = 26.4 counts), -1 before the first frame. Same integer
    format as v0.1.2 (which sent 0.1 pF). Polarity is free = high, like the old RC v7 cycles.
  - ESP32 self-update at POST /update. No login on anything (Ankit, 21 Nov 2026).

  HARDWARE (Elevox ESP32 Harness Node, schematic rev A19, 27 Oct 2026)
    TOUCH_A GPIO12 (T5), TOUCH_B GPIO14 (T6), D2/D3 ESD9L5.0 clamps only.
    PWR_BTN GPIO35 (input only, R17 10k pull-up, C17 100 nF), LOW = pressed, RTC pin for ext0 wake.
    LED_R/G/B GPIO18/19/23, common anode, LOW = on. BUZ GPIO25, HIGH = on (active buzzer).
    VBAT_SNS GPIO34 = VBAT / 2. GAS_EN GPIO17 held LOW (MQ-2 heater off). ADXL345 untouched
    (it powers up in standby). Buckles not read: b1-b3 are fixed true (Ankit, 26 Nov).
    BEFORE FIRST USE burn the flash-voltage eFuse once per board: espefuse.py set_flash_voltage 3.3V
    (GPIO12 is a strapping pin; a touched hook at reset would otherwise select 1.8 V flash).

  ARDUINO IDE: esp32 by Espressif 3.0.x, board "ESP32 Dev Module", CPU 240 MHz,
  Partition Scheme "Default 4MB with spiffs (1.2MB APP/1.5MB SPIFFS)".
*/

#include <WiFi.h>
#include <WebServer.h>
#include <Update.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <esp_wifi.h>
#include <esp_mac.h>
#include <esp_sleep.h>
#include <esp_task_wdt.h>
#include <driver/gpio.h>
#include <stdarg.h>
#include "page_esp32_v0_2_2.h"

// ------------------------------------------------------------------ types (declared before use)
enum Mode : uint8_t { M_NONE = 0, M_HOOK = 1, M_MANUAL = 2, M_SENSOR = 3 };

struct HookRange { uint8_t t; int32_t a1, a2, b1, b2; };       // t: 0 safe, 1 alarm; values counts x10
struct AlarmCfg  { uint8_t en, snd, n; HookRange r[8]; };
struct SavedNet  { char s[33]; char p[65]; bool d; };
struct OutField  { char k[17]; char src[6]; char t[25]; };
struct Frame     { uint32_t seq; uint32_t ms; int32_t a; int32_t b; uint16_t da[5]; uint16_t db[5]; };

// ------------------------------------------------------------------ constants
static const char *FW_VERSION = "0.2.3-esp32";

static const uint8_t PIN_TOUCH_A = 12, PIN_TOUCH_B = 14, PIN_BTN = 35, PIN_R = 18, PIN_G = 19, PIN_B = 23,
                     PIN_BUZ = 25, PIN_VBAT = 34, PIN_GAS_EN = 17;

static const uint8_t  TOUCH_SAMPLES = 40;                // reads per hook per frame
static const uint8_t  TRIM_LO = 10, TRIM_HI = 25;        // frame value = mean of sorted[10..25]
static const uint8_t  GAP_MIN_MS = 4, GAP_MAX_MS = 7;    // random gap between reads (50 Hz alias breaker)

static const uint32_t CLEAR_MS = 1000;                   // quiet only after 1 s of clean frames
static const uint32_t MANUAL_MS = 10000;                 // backend /trigger pulse
static const uint32_t TEST_MS = 2000;
static const uint32_t TAP_MIN_MS = 30, TAP_MAX_MS = 1000;  // single tap = battery colour (shown on release)
static const uint32_t HOLD_OFF_MS = 3000, HOLD_ON_MS = 3000, BATT_SHOW_MS = 3000;
static const uint32_t WDT_MS = 8000;                     // loop watchdog (covers the 2-3 s auto-channel scan)

static const uint8_t MAX_NETS = 5, MAX_FIELDS = 12, MAX_RANGES = 8, RING = 64;
static const char *NET_PATH = "/wifi.txt", *OUT_PATH = "/out.txt", *RADIO_PATH = "/radio.txt";

static const char *DEF_FIELDS[][2] = {{"id", "id"}, {"raw1", "a"}, {"raw2", "b"}, {"b1", "on"}, {"b2", "on"}, {"b3", "on"},
                                      {"mode", "mode"}, {"alarm", "alarm"}, {"batt_pct", "bp"}, {"batt_v", "bv"}};
static const char *MODE_NAME[4] = {"NONE", "HOOK", "MANUAL", "SENSOR"};

// Battery: generic 1S Li-ion open-circuit curve (mV -> %), same table as v0.1. Refit from a logged discharge.
static const uint16_t BATT_MV[]  = {3270, 3610, 3690, 3710, 3730, 3750, 3770, 3790, 3800, 3820, 3840, 3850, 3870, 3910, 3950, 3980, 4020, 4080, 4110, 4150, 4200};
static const uint8_t  BATT_PCT[] = {0, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 95, 100};

// ------------------------------------------------------------------ globals
WebServer server(80);
Preferences prefs;
char hostName[24], boxId[33];

SavedNet nets[MAX_NETS];   uint8_t netCount = 0;
OutField fields[MAX_FIELDS]; uint8_t fieldCount = 0;
int8_t staTry = -1;        uint32_t staStartMs = 0;
uint8_t radioCh = 0, radio11b = 1, apChan = 0;           // radioCh 0 = auto; apChan = channel in use
uint32_t radioApplyAt = 0;

// hooks
uint16_t tsA[TOUCH_SAMPLES], tsB[TOUCH_SAMPLES];
uint8_t tsN = 0; uint32_t tsNext = 0, tsFrameMs = 0;
Frame ring[RING]; uint32_t seqNow = 0;
int32_t hookA10 = -1, hookB10 = -1;                       // last frame, counts x10, -1 = no frame yet
bool haveFrame = false, dbgOn = false;

// alarm
AlarmCfg cfg;
Mode mode = M_SENSOR;
bool sounding = false, unsafeSeen = false, lastFault = false, manualOn = false, testOn = false;
uint32_t lastUnsafeMs = 0, manualEnd = 0, testEnd = 0, battShowUntil = 0;
uint8_t testSnd = 0;

// battery
uint16_t battMv = 0; uint8_t battPct = 0;

bool wdtOn = false;
char jbuf[4096];                                           // shared JSON/text reply buffer

// ------------------------------------------------------------------ helpers
void logMsg(const char *fmt, ...) {
  char line[160];
  va_list ap; va_start(ap, fmt); vsnprintf(line, sizeof(line), fmt, ap); va_end(ap);
  Serial.printf("[%6lu] %s\n", (unsigned long)(millis() / 100), line);
}

void wdtFeed() { if (wdtOn) esp_task_wdt_reset(); }

// Appends printf output to jbuf at *pos without overflowing.
void jcat(size_t *pos, const char *fmt, ...) {
  if (*pos >= sizeof(jbuf) - 1) return;
  va_list ap; va_start(ap, fmt);
  int n = vsnprintf(jbuf + *pos, sizeof(jbuf) - *pos, fmt, ap);
  va_end(ap);
  if (n > 0) *pos = min(*pos + (size_t)n, sizeof(jbuf) - 1);
}

// Appends a JSON string literal with escaping.
void jstr(size_t *pos, const char *s) {
  jcat(pos, "\"");
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') jcat(pos, "\\%c", c);
    else if (c < 0x20) jcat(pos, "\\u%04x", c);
    else jcat(pos, "%c", c);
  }
  jcat(pos, "\"");
}

void copyStr(char *dst, size_t n, const String &src) {
  strncpy(dst, src.c_str(), n - 1); dst[n - 1] = 0;
}

// ------------------------------------------------------------------ outputs: buzzer, LED, deep-sleep pin hold
void rgb(bool r, bool g, bool b) { digitalWrite(PIN_R, r ? LOW : HIGH); digitalWrite(PIN_G, g ? LOW : HIGH); digitalWrite(PIN_B, b ? LOW : HIGH); }

void beep(uint16_t ms) { digitalWrite(PIN_BUZ, HIGH); delay(ms); digitalWrite(PIN_BUZ, LOW); }

static const uint8_t HELD_PINS[] = {PIN_BUZ, PIN_GAS_EN, PIN_R, PIN_G, PIN_B};

// Drives the outputs to their off level and latches them through deep sleep, so the LED, buzzer and
// gas heater stay firmly off (R12/R8 already pull BUZ/GAS_EN low; the latch also covers the LED pins).
void holdOutputsOff() {
  for (uint8_t p : HELD_PINS) pinMode(p, OUTPUT);
  digitalWrite(PIN_BUZ, LOW); digitalWrite(PIN_GAS_EN, LOW); rgb(0, 0, 0);
  for (uint8_t p : HELD_PINS) gpio_hold_en((gpio_num_t)p);
  gpio_deep_sleep_hold_en();
}

void releaseOutputs() {                                      // levels are written first, so no glitch
  for (uint8_t p : HELD_PINS) pinMode(p, OUTPUT);
  digitalWrite(PIN_BUZ, LOW); digitalWrite(PIN_GAS_EN, LOW); rgb(0, 0, 0);
  gpio_deep_sleep_hold_dis();
  for (uint8_t p : HELD_PINS) gpio_hold_dis((gpio_num_t)p);
}

// Deep sleep until SW1 pulls GPIO35 LOW. Never returns (wake = reset through setup()).
void sleepNow() {
  holdOutputsOff();
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_35, 0);
  Serial.flush();
  esp_deep_sleep_start();
}

// ------------------------------------------------------------------ alarm config (NVS)
void cfgDefaults() { memset(&cfg, 0, sizeof(cfg)); cfg.en = 1; cfg.snd = 1; cfg.n = 0; }

void cfgLoad() {
  cfgDefaults();
  if (!prefs.isKey("en")) return;
  cfg.en = prefs.getUChar("en", 1) ? 1 : 0;
  cfg.snd = prefs.getUChar("snd", 1);
  uint8_t n = prefs.getUChar("n", 0);
  if (cfg.snd > 3) cfg.snd = 1;
  if (n > MAX_RANGES || prefs.getBytesLength("r") != sizeof(cfg.r)) { cfg.n = 0; return; }
  prefs.getBytes("r", cfg.r, sizeof(cfg.r));
  cfg.n = n;
  for (uint8_t i = 0; i < cfg.n; i++)                         // reject a corrupt row set as a whole
    if (cfg.r[i].a1 > cfg.r[i].a2 || cfg.r[i].b1 > cfg.r[i].b2) { cfg.n = 0; return; }
}

void cfgSave() {                                            // NVS write: a few ms, hooks keep running
  prefs.putUChar("en", cfg.en);
  prefs.putUChar("snd", cfg.snd);
  prefs.putUChar("n", cfg.n);
  prefs.putBytes("r", cfg.r, sizeof(cfg.r));
}

// ------------------------------------------------------------------ hook sensing (touch)
void sortU16(uint16_t *v, uint8_t n) {                      // insertion sort, n = 40
  for (uint8_t i = 1; i < n; i++) {
    uint16_t k = v[i]; int8_t j = i - 1;
    while (j >= 0 && v[j] > k) { v[j + 1] = v[j]; j--; }
    v[j + 1] = k;
  }
}

int32_t trimmedTenths(const uint16_t *s) {                  // sorted input
  uint32_t sum = 0;
  for (uint8_t i = TRIM_LO; i <= TRIM_HI; i++) sum += s[i];
  const uint32_t n = TRIM_HI - TRIM_LO + 1;
  return (int32_t)((sum * 10 + n / 2) / n);
}

void stats5(const uint16_t *s, uint16_t *out) {             // min, p25, median, p75, max of 40 sorted
  out[0] = s[0]; out[1] = s[10]; out[2] = s[20]; out[3] = s[30]; out[4] = s[TOUCH_SAMPLES - 1];
}

// One read per hook when the gap has passed. Returns true when a frame has just completed.
bool touchPump() {
  uint32_t now = millis();
  if ((int32_t)(now - tsNext) < 0) return false;
  if (!tsN) tsFrameMs = now;
  tsA[tsN] = (uint16_t)touchRead(PIN_TOUCH_A);
  tsB[tsN] = (uint16_t)touchRead(PIN_TOUCH_B);
  tsN++;
  tsNext = now + (uint32_t)random(GAP_MIN_MS, GAP_MAX_MS + 1);
  if (tsN < TOUCH_SAMPLES) return false;
  tsN = 0;
  sortU16(tsA, TOUCH_SAMPLES); sortU16(tsB, TOUCH_SAMPLES);
  Frame &f = ring[seqNow % RING];
  f.seq = ++seqNow; f.ms = tsFrameMs;
  f.a = trimmedTenths(tsA); f.b = trimmedTenths(tsB);
  stats5(tsA, f.da); stats5(tsB, f.db);
  hookA10 = f.a; hookB10 = f.b; haveFrame = true;
  return true;
}

// ------------------------------------------------------------------ alarm logic (unchanged from the STM32 sketch)
bool inRange(const HookRange &r, int32_t a, int32_t b) { return a >= r.a1 && a <= r.a2 && b >= r.b1 && b <= r.b2; }

bool rangesUnsafe(int32_t a, int32_t b) {
  bool anySafe = false;
  for (uint8_t i = 0; i < cfg.n; i++) if (cfg.r[i].t && inRange(cfg.r[i], a, b)) return true;
  for (uint8_t i = 0; i < cfg.n; i++) if (!cfg.r[i].t) { anySafe = true; if (inRange(cfg.r[i], a, b)) return false; }
  return anySafe;
}

void evaluate() {
  uint32_t now = millis();
  if (manualOn && (int32_t)(now - manualEnd) >= 0) manualOn = false;
  if (testOn && (int32_t)(now - testEnd) >= 0) testOn = false;
  if (!haveFrame) {                                          // first ~220 ms after power-on
    mode = M_SENSOR; sounding = manualOn || testOn; return;
  }
  bool fault = hookA10 < 0 || hookB10 < 0;
  if (fault || rangesUnsafe(hookA10, hookB10)) { lastUnsafeMs = now; unsafeSeen = true; lastFault = fault; }
  bool unsafe = unsafeSeen && now - lastUnsafeMs < CLEAR_MS;
  mode = unsafe ? (lastFault ? M_SENSOR : M_HOOK) : manualOn ? M_MANUAL : M_NONE;
  sounding = (unsafe && cfg.en) || manualOn || testOn;
}

bool patternOn(uint8_t snd, uint32_t t) {
  switch (snd) {
    case 0: return true;                                      // continuous
    case 1: return t % 200 < 100;                             // fast beep
    case 2: return t % 1000 < 500;                            // slow beep
    default: { uint32_t m = t % 1000; return m < 250 && m % 100 < 50; }   // chirp: 3 short, pause
  }
}

void buzzerUpdate() {
  bool on = sounding && patternOn(testOn ? testSnd : cfg.snd, millis());
  digitalWrite(PIN_BUZ, on ? HIGH : LOW);
}

// ------------------------------------------------------------------ battery + LED
void battRead() {
  static uint32_t acc = 0; static uint8_t cnt = 0;
  acc += 2UL * analogReadMilliVolts(PIN_VBAT);              // R3/R4 halve VBAT
  if (++cnt < 8) return;
  battMv = (uint16_t)(acc / 8); acc = 0; cnt = 0;
  const uint8_t n = sizeof(BATT_MV) / sizeof(BATT_MV[0]);
  if (battMv <= BATT_MV[0]) battPct = 0;
  else if (battMv >= BATT_MV[n - 1]) battPct = 100;
  else for (uint8_t i = 1; i < n; i++) if (battMv < BATT_MV[i]) {
    battPct = BATT_PCT[i - 1] + (uint32_t)(battMv - BATT_MV[i - 1]) * (BATT_PCT[i] - BATT_PCT[i - 1]) / (BATT_MV[i] - BATT_MV[i - 1]);
    break;
  }
}

void ledUpdate() {
  if (battShowUntil && (int32_t)(millis() - battShowUntil) < 0) {
    if (battPct < 20) rgb(1, 0, 0); else if (battPct < 60) rgb(1, 1, 0); else rgb(0, 1, 0);
  } else { battShowUntil = 0; rgb(0, 0, 0); }
}

// ------------------------------------------------------------------ power button
void goOff() {                                               // ON -> OFF, always allowed (Ankit, 26 Nov)
  logMsg("power off (button)");
  digitalWrite(PIN_BUZ, LOW);
  rgb(1, 0, 0); beep(400); rgb(0, 0, 0);
  server.stop();
  WiFi.disconnect(true); WiFi.mode(WIFI_OFF);
  while (digitalRead(PIN_BTN) == LOW) { wdtFeed(); delay(10); }   // sleeping while held would wake at once
  delay(50);
  sleepNow();
}

// Tap (30 ms to under 1 s, acted on at release) = battery colour. Hold 3 s = OFF. 1-3 s then release = nothing.
void buttonUpdate() {
  static uint32_t downMs = 0; static bool wasDown = false;
  bool down = digitalRead(PIN_BTN) == LOW;
  uint32_t now = millis();
  if (down && !wasDown) downMs = now;
  if (down && now - downMs >= HOLD_OFF_MS) goOff();
  if (!down && wasDown) {
    uint32_t held = now - downMs;
    if (held >= TAP_MIN_MS && held < TAP_MAX_MS) battShowUntil = now + BATT_SHOW_MS;
  }
  wasDown = down;
}

// Runs first in setup(). Returns true if the box was switched ON by a 3 s hold, false if it was already ON.
// Cell connected / RESET button / brownout: straight to OFF (deep sleep), OFF is the default (Ankit, 26 Nov).
// Software reset, OTA reboot, panic, watchdog: the box was running, so it stays ON.
// Deep-sleep wake: the press must last 3 s, else straight back to sleep.
bool powerDecision() {
  pinMode(PIN_BTN, INPUT);                                   // R17 is the pull-up (GPIO35 has none)
  esp_reset_reason_t r = esp_reset_reason();
  if (r == ESP_RST_SW || r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT) return false;
  if (r != ESP_RST_DEEPSLEEP) sleepNow();                    // power-on, EN, brownout, unknown -> OFF
  uint32_t t0 = millis();
  while (digitalRead(PIN_BTN) == LOW && millis() - t0 < HOLD_ON_MS) delay(10);
  if (millis() - t0 < HOLD_ON_MS) sleepNow();                // short press or bounce
  return true;                                               // woke by a 3 s hold
}

// ------------------------------------------------------------------ storage (LittleFS)
void loadNets() {
  netCount = 0;
  if (!LittleFS.exists(NET_PATH)) return;
  File f = LittleFS.open(NET_PATH, "r");
  while (f && f.available() && netCount < MAX_NETS) {
    String l = f.readStringUntil('\n');
    int a = l.indexOf('\t'), b = l.indexOf('\t', a + 1);
    if (a < 0 || b < 0) continue;
    SavedNet &n = nets[netCount++];
    n.d = l.substring(0, a) == "1";
    copyStr(n.s, sizeof(n.s), l.substring(a + 1, b));
    copyStr(n.p, sizeof(n.p), l.substring(b + 1));
  }
  if (f) f.close();
}

void saveNets() {
  File f = LittleFS.open(NET_PATH, "w");
  if (!f) return;
  for (uint8_t i = 0; i < netCount; i++) f.printf("%d\t%s\t%s\n", nets[i].d ? 1 : 0, nets[i].s, nets[i].p);
  f.close();
}

int8_t findNet(const char *s) {
  for (uint8_t i = 0; i < netCount; i++) if (!strcmp(nets[i].s, s)) return i;
  return -1;
}

void defaultFields() {
  fieldCount = sizeof(DEF_FIELDS) / sizeof(DEF_FIELDS[0]);
  for (uint8_t i = 0; i < fieldCount; i++) {
    strcpy(fields[i].k, DEF_FIELDS[i][0]); strcpy(fields[i].src, DEF_FIELDS[i][1]); fields[i].t[0] = 0;
  }
}

// "k:src:text;k:src:text" -> fields. Returns false if nothing valid.
bool parseFields(const String &spec) {
  OutField tmp[MAX_FIELDS]; uint8_t n = 0;
  int start = 0;
  while (start < (int)spec.length() && n < MAX_FIELDS) {
    int end = spec.indexOf(';', start); if (end < 0) end = spec.length();
    String item = spec.substring(start, end); start = end + 1;
    int a = item.indexOf(':'); if (a < 1) continue;
    int b = item.indexOf(':', a + 1);
    String k = item.substring(0, a), s = item.substring(a + 1, b < 0 ? item.length() : b), t = b < 0 ? "" : item.substring(b + 1);
    String kk; for (char c : k) if (isalnum((unsigned char)c) || c == '_') kk += c;
    if (!kk.length()) continue;
    copyStr(tmp[n].k, sizeof(tmp[n].k), kk); copyStr(tmp[n].src, sizeof(tmp[n].src), s); copyStr(tmp[n].t, sizeof(tmp[n].t), t);
    n++;
  }
  if (!n) return false;
  memcpy(fields, tmp, sizeof(tmp)); fieldCount = n;
  return true;
}

void loadOut() {
  uint8_t m[6]; esp_read_mac(m, ESP_MAC_WIFI_STA);
  snprintf(boxId, sizeof(boxId), "SBOX-%02X%02X%02X", m[3], m[4], m[5]);
  defaultFields();
  if (!LittleFS.exists(OUT_PATH)) return;
  File f = LittleFS.open(OUT_PATH, "r");
  if (!f) return;
  String id = f.readStringUntil('\n'), spec = f.readStringUntil('\n');
  f.close();
  id.trim(); spec.trim();
  if (id.length()) copyStr(boxId, sizeof(boxId), id);
  if (spec.length()) parseFields(spec);
}

void saveOut() {
  File f = LittleFS.open(OUT_PATH, "w");
  if (!f) return;
  f.println(boxId);
  for (uint8_t i = 0; i < fieldCount; i++) f.printf("%s%s:%s:%s", i ? ";" : "", fields[i].k, fields[i].src, fields[i].t);
  f.println();
  f.close();
}

void loadRadio() {
  radioCh = 0; radio11b = 1;
  if (!LittleFS.exists(RADIO_PATH)) return;
  File f = LittleFS.open(RADIO_PATH, "r");
  if (!f) return;
  String l = f.readStringUntil('\n'); f.close();
  int sp = l.indexOf(' ');
  if (sp < 0) return;
  radioCh = (uint8_t)constrain((int)l.substring(0, sp).toInt(), 0, 13);
  radio11b = l.substring(sp + 1).toInt() ? 1 : 0;
}

void saveRadio() {
  File f = LittleFS.open(RADIO_PATH, "w");
  if (!f) return;
  f.printf("%u %u\n", radioCh, radio11b);
  f.close();
}

// ------------------------------------------------------------------ Wi-Fi
// Auto channel (as v0.1.2 pickChannel): one blocking scan (about 2 s), radio already in AP_STA mode.
// Score per candidate 1/6/11 = sum over heard networks within 4 channels of (RSSI + 100) x (5 - distance).
// Lowest score wins.
uint8_t pickAutoChannel() {
  wdtFeed();
  int n = WiFi.scanNetworks(false, true);
  const uint8_t cand[3] = {1, 6, 11};
  uint32_t score[3] = {0, 0, 0};
  for (int i = 0; i < n; i++) {
    int c = WiFi.channel(i), w = WiFi.RSSI(i) + 100;
    if (w < 0) w = 0;
    for (uint8_t k = 0; k < 3; k++) { int d = abs(c - cand[k]); if (d <= 4) score[k] += (uint32_t)w * (5 - d); }
  }
  uint8_t best = 0;
  for (uint8_t k = 1; k < 3; k++) if (score[k] < score[best]) best = k;
  WiFi.scanDelete();
  wdtFeed();
  logMsg("channel scan: %d networks, hotspot on %u", n < 0 ? 0 : n, cand[best]);
  return cand[best];
}

void applyProtocol() {                                       // 802.11b on = 11b only (range); off = b/g/n
  uint8_t p = radio11b ? WIFI_PROTOCOL_11B : (WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
  esp_wifi_set_protocol(WIFI_IF_STA, p);
  esp_wifi_set_protocol(WIFI_IF_AP, p);
}

void staBegin(int8_t i) {
  staTry = i; staStartMs = millis();
  WiFi.begin(nets[i].s, nets[i].p);
  logMsg("joining %s", nets[i].s);
}

void startWifi() {
  WiFi.persistent(false);
  WiFi.setHostname(hostName);
  WiFi.mode(WIFI_AP_STA);
  applyProtocol();
  if (!apChan) apChan = radioCh ? radioCh : pickAutoChannel();  // auto scan once per power-up
  WiFi.softAP(hostName, nullptr, apChan);                    // open hotspot, 192.168.4.1
  WiFi.setAutoReconnect(true);
  staTry = -1;
  for (uint8_t i = 0; i < netCount; i++) if (nets[i].d) { staBegin(i); return; }
  if (netCount) staBegin(0);
}

// Radio change (as v0.1.2 applyRadio): new protocol, re-pick or set the channel, move the hotspot.
// The site Wi-Fi link is kept; while joined, the radio stays on the router's channel.
void applyRadio() {
  applyProtocol();
  apChan = radioCh ? radioCh : pickAutoChannel();
  WiFi.softAP(hostName, nullptr, apChan);
}

// Default network first, then the other saved ones in turn, 15 s each, until one connects.
void wifiManage() {
  static bool reported = false;
  if (WiFi.status() == WL_CONNECTED) {
    if (!reported) { reported = true; logMsg("Wi-Fi %s, IP %s", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str()); }
    staStartMs = millis();
    return;
  }
  reported = false;
  if (!netCount || millis() - staStartMs < 15000) return;
  if (WiFi.scanComplete() == WIFI_SCAN_RUNNING) return;
  staBegin((staTry + 1) % netCount);
}

// ------------------------------------------------------------------ web: hooks + status
void sendJson() { server.send(200, "application/json", jbuf); }
void sendText(int code, const char *t) { server.send(code, "text/plain", t); }

void handleStatus() {                                        // GET /s?q=<last seq seen>
  uint32_t q = server.arg("q").toInt();
  uint32_t cap = dbgOn ? 25 : 40;                            // fewer samples per reply in debug (longer rows), as v0.1.2
  if (seqNow - q > cap || q > seqNow) q = seqNow > cap ? seqNow - cap : 0;
  bool sta = WiFi.status() == WL_CONNECTED;
  size_t p = 0;
  jcat(&p, "{\"q\":%lu,\"v\":[", (unsigned long)seqNow);
  for (uint32_t s = q + 1; s <= seqNow; s++) {
    const Frame &x = ring[(s - 1) % RING];
    jcat(&p, "%s[%ld,%ld,%lu", s == q + 1 ? "" : ",", (long)x.a, (long)x.b, (unsigned long)x.ms);
    if (dbgOn) for (uint8_t i = 0; i < 10; i++) jcat(&p, ",%u", i < 5 ? x.da[i] : x.db[i - 5]);
    jcat(&p, "]");
  }
  jcat(&p, "],\"dg\":%d,\"bp\":%u,\"m\":\"%s\",\"al\":%d,\"en\":%d,\"lk\":1,\"ss\":", dbgOn, battPct, MODE_NAME[mode],
       sounding ? 1 : 0, cfg.en);
  jstr(&p, sta ? WiFi.SSID().c_str() : "");
  jcat(&p, ",\"ip\":\"%s\"}", sta ? WiFi.localIP().toString().c_str() : "");
  sendJson();
}

void handleDebug() {                                         // POST /debug en=0|1 (off at power-up)
  dbgOn = server.arg("en").toInt() != 0;
  sendText(200, dbgOn ? "Debug on" : "Debug off");
}

// Hosted website (https, e.g. cPanel) on a phone/laptop on this Wi-Fi reads /data straight from the box:
// CORS lets that page read the reply, and the private-network header answers Chrome's local-network preflight.
// Any web page open on this Wi-Fi can read /data (as anyone on the Wi-Fi already can).
void corsHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Private-Network", "true");
}

void handleDataPreflight() {                                 // OPTIONS /data
  corsHeaders();
  server.sendHeader("Access-Control-Allow-Methods", "GET");
  server.sendHeader("Access-Control-Max-Age", "600");
  server.send(204);
}

void handleData() {                                          // GET /data, legacy JSON for the backend
  size_t p = 0;
  jcat(&p, "{");
  for (uint8_t i = 0; i < fieldCount; i++) {
    const OutField &f = fields[i];
    jcat(&p, "%s\"%s\":", i ? "," : "", f.k);
    if (!strcmp(f.src, "id")) jstr(&p, boxId);
    else if (!strcmp(f.src, "a")) jcat(&p, "%ld", (long)(haveFrame ? hookA10 : -1));
    else if (!strcmp(f.src, "b")) jcat(&p, "%ld", (long)(haveFrame ? hookB10 : -1));
    else if (!strcmp(f.src, "mode")) jcat(&p, "\"%s\"", MODE_NAME[mode]);
    else if (!strcmp(f.src, "alarm")) jcat(&p, "%s", sounding ? "true" : "false");
    else if (!strcmp(f.src, "bp")) jcat(&p, "%u", battPct);
    else if (!strcmp(f.src, "bv")) jcat(&p, "%u.%02u", (unsigned)(battMv / 1000), (unsigned)((battMv % 1000) / 10));
    else if (!strcmp(f.src, "on")) jcat(&p, "true");
    else jstr(&p, f.t);
  }
  jcat(&p, "}");
  corsHeaders();
  sendJson();
}

void handleTrigger() { manualOn = true; manualEnd = millis() + MANUAL_MS; sendText(200, "ACK"); }
void handleStop()    { manualOn = false; sendText(200, "ACK"); }

// ------------------------------------------------------------------ web: Wi-Fi + radio
void handleWifiGet() {
  bool sta = WiFi.status() == WL_CONNECTED;
  size_t p = 0;
  jcat(&p, "{\"s\":[");
  for (uint8_t i = 0; i < netCount; i++) { jcat(&p, "%s{\"s\":", i ? "," : ""); jstr(&p, nets[i].s); jcat(&p, ",\"d\":%d}", nets[i].d); }
  jcat(&p, "],\"c\":");
  jstr(&p, sta ? WiFi.SSID().c_str() : "");
  jcat(&p, ",\"ip\":\"%s\",\"cm\":%u,\"b\":%u,\"ch\":%u}", sta ? WiFi.localIP().toString().c_str() : "", radioCh, radio11b,
       (unsigned)WiFi.channel());
  sendJson();
}

void handleWifiPost() {                                      // a = c (connect) | d (default) | x (delete)
  String a = server.arg("a"), s = server.arg("s"), pw = server.arg("p");
  s.trim();
  if (!s.length() || s.length() > 32 || pw.length() > 64) { sendText(400, "Bad SSID or password"); return; }
  int8_t i = findNet(s.c_str());
  if (a == "c") {
    if (i < 0) {
      if (netCount >= MAX_NETS) { sendText(400, "5 networks saved. Delete one first."); return; }
      i = netCount++; copyStr(nets[i].s, sizeof(nets[i].s), s); nets[i].p[0] = 0; nets[i].d = netCount == 1;
    }
    if (pw.length()) copyStr(nets[i].p, sizeof(nets[i].p), pw);
    saveNets();
    WiFi.disconnect();
    staBegin(i);
    snprintf(jbuf, sizeof(jbuf), "Connecting to %s…", nets[i].s);
    sendText(200, jbuf);
  } else if (i < 0) {
    sendText(400, "Not saved");
  } else if (a == "d") {
    for (uint8_t k = 0; k < netCount; k++) nets[k].d = k == i;
    saveNets();
    sendText(200, "Default set");
  } else if (a == "x") {
    if (WiFi.status() == WL_CONNECTED && WiFi.SSID() == s) WiFi.disconnect();
    for (uint8_t k = i; k + 1 < netCount; k++) nets[k] = nets[k + 1];
    netCount--;
    saveNets();
    sendText(200, "Deleted");
  } else sendText(400, "Bad action");
}

void handleScan() {                                          // async scan; page polls until done
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) { server.send(200, "application/json", "{\"busy\":1}"); return; }
  if (n < 0) { WiFi.scanNetworks(true, true); server.send(200, "application/json", "{\"busy\":1}"); return; }
  size_t p = 0; bool first = true;
  jcat(&p, "{\"n\":[");
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool dup = false;                                        // keep the strongest entry per SSID
    for (int k = 0; k < n && !dup; k++) if (k != i && WiFi.SSID(k) == s && (WiFi.RSSI(k) > WiFi.RSSI(i) || (WiFi.RSSI(k) == WiFi.RSSI(i) && k < i))) dup = true;
    if (dup) continue;
    jcat(&p, "%s{\"s\":", first ? "" : ","); jstr(&p, s.c_str()); jcat(&p, ",\"r\":%d,\"c\":%d}", WiFi.RSSI(i), (int)WiFi.channel(i));
    first = false;
  }
  jcat(&p, "]}");
  WiFi.scanDelete();
  sendJson();
}

void handleRadio() {                                         // POST /radio ch=0..13 b=0|1, applied 0.5 s later
  radioCh = (uint8_t)constrain((int)server.arg("ch").toInt(), 0, 13);
  radio11b = server.arg("b").toInt() ? 1 : 0;
  saveRadio();
  bool sta = WiFi.status() == WL_CONNECTED;
  sendText(200, sta ? "Saved. On site Wi-Fi the channel follows the router." : "Saved. Hotspot restarting, reconnect if the page stalls.");
  radioApplyAt = millis() + 500;                             // reply first, then move the hotspot
}

// ------------------------------------------------------------------ web: /data output config
void handleOutGet() {
  size_t p = 0;
  jcat(&p, "{\"id\":"); jstr(&p, boxId); jcat(&p, ",\"f\":[");
  for (uint8_t i = 0; i < fieldCount; i++) {
    jcat(&p, "%s[", i ? "," : ""); jstr(&p, fields[i].k); jcat(&p, ","); jstr(&p, fields[i].src); jcat(&p, ","); jstr(&p, fields[i].t); jcat(&p, "]");
  }
  jcat(&p, "]}");
  sendJson();
}

void handleOutPost() {
  if (server.hasArg("reset")) { defaultFields(); saveOut(); sendText(200, "Default format restored"); return; }
  String id = server.arg("id"); id.trim();
  if (id.length()) copyStr(boxId, sizeof(boxId), id);
  if (!parseFields(server.arg("f"))) { sendText(400, "No valid fields"); return; }
  saveOut();
  sendText(200, "Saved");
}

// ------------------------------------------------------------------ web: alarm + ranges
void handleCfg() {
  size_t p = 0;
  jcat(&p, "{\"ok\":1,\"en\":%u,\"snd\":%u,\"r\":[", cfg.en, cfg.snd);
  for (uint8_t i = 0; i < cfg.n; i++) {
    const HookRange &r = cfg.r[i];
    jcat(&p, "%s[%u,%ld,%ld,%ld,%ld]", i ? "," : "", r.t, (long)r.a1, (long)r.a2, (long)r.b1, (long)r.b2);
  }
  jcat(&p, "]}");
  sendJson();
}

void handleAlarm() {
  cfg.en = server.arg("en").toInt() ? 1 : 0;
  cfg.snd = (uint8_t)constrain((int)server.arg("snd").toInt(), 0, 3);
  cfgSave();
  sendText(200, "OK");
}

void handleTest() {
  testSnd = (uint8_t)constrain((int)server.arg("snd").toInt(), 0, 3);
  testOn = true; testEnd = millis() + TEST_MS;
  sendText(200, "OK");
}

void handleRanges() {                                        // r = "t,a1,a2,b1,b2;..." in counts x10
  String spec = server.arg("r");
  uint8_t n = 0;
  int32_t vals[MAX_RANGES][5];
  int start = 0;
  while (start < (int)spec.length()) {
    int end = spec.indexOf(';', start); if (end < 0) end = spec.length();
    String item = spec.substring(start, end); start = end + 1;
    if (!item.length()) continue;
    if (n >= MAX_RANGES) { sendText(400, "Max 8 ranges"); return; }
    int32_t *v = vals[n]; uint8_t k = 0; int s = 0;
    while (k < 5) {
      int c = item.indexOf(',', s);
      v[k++] = item.substring(s, c < 0 ? item.length() : c).toInt();
      if (c < 0) break;
      s = c + 1;
    }
    if (k != 5 || v[1] > v[2] || v[3] > v[4] || v[1] < 0 || v[3] < 0 || v[2] > 1000000 || v[4] > 1000000) {
      sendText(400, "Bad range row"); return;
    }
    n++;
  }
  memset(cfg.r, 0, sizeof(cfg.r));
  for (uint8_t i = 0; i < n; i++) cfg.r[i] = {(uint8_t)(vals[i][0] ? 1 : 0), vals[i][1], vals[i][2], vals[i][3], vals[i][4]};
  cfg.n = n;
  cfgSave();
  snprintf(jbuf, sizeof(jbuf), "Saved %u ranges", n);
  sendText(200, jbuf);
}

// ------------------------------------------------------------------ web: ESP32 self-update (no login)
void handleUpdateDone() {
  bool ok = !Update.hasError();
  server.sendHeader("Connection", "close");
  if (ok) {
    sendText(200, "Update Success! Rebooting...");
    delay(300);
    ESP.restart();
  }
  snprintf(jbuf, sizeof(jbuf), "Update failed: %s", Update.errorString());
  sendText(500, jbuf);
}

void handleUpdateData() {                                    // runs per chunk inside handleClient()
  HTTPUpload &up = server.upload();
  wdtFeed();
  if (up.status == UPLOAD_FILE_START) {
    digitalWrite(PIN_BUZ, LOW);                              // the loop is blocked for the whole upload
    logMsg("update: %s", up.filename.c_str());
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) logMsg("update begin failed");
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (Update.write(up.buf, up.currentSize) != up.currentSize) logMsg("update write failed");
  } else if (up.status == UPLOAD_FILE_END) {
    if (Update.end(true)) logMsg("update ok, %u bytes", (unsigned)up.totalSize);
    else logMsg("update end failed");
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    logMsg("update aborted");
  }
}

// ------------------------------------------------------------------ setup / loop
void setup() {
  bool wokeByHold = powerDecision();                         // may go straight back to deep sleep

  releaseOutputs();                                          // buzzer, LED, GAS_EN driven off, sleep latch cleared
  Serial.begin(115200);
  logMsg("Elevox ESP32 Hook Monitor v%s, reset %d%s", FW_VERSION, (int)esp_reset_reason(), wokeByHold ? ", woke by button" : "");

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_VBAT, ADC_11db);
  for (uint8_t i = 0; i < 8; i++) battRead();
  touchRead(PIN_TOUCH_A); touchRead(PIN_TOUCH_B);            // first call configures the pads

  prefs.begin("hookmon", false);
  cfgLoad();
  if (!LittleFS.begin(true)) logMsg("LittleFS failed");
  loadNets();
  loadOut();
  loadRadio();

  beep(60); delay(80); beep(60);                             // ON confirmed
  if (wokeByHold) while (digitalRead(PIN_BTN) == LOW) delay(10);   // don't count this hold toward OFF

  uint8_t m[6]; esp_read_mac(m, ESP_MAC_WIFI_STA);
  snprintf(hostName, sizeof(hostName), "Elevox-%02X%02X%02X", m[3], m[4], m[5]);
  startWifi();
  logMsg("hotspot %s at %s, channel %u", hostName, WiFi.softAPIP().toString().c_str(), (unsigned)WiFi.channel());

  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", PAGE_HTML); });
  server.on("/s", HTTP_GET, handleStatus);
  server.on("/debug", HTTP_POST, handleDebug);
  server.on("/data", HTTP_GET, handleData);
  server.on("/data", HTTP_OPTIONS, handleDataPreflight);
  server.on("/trigger", HTTP_GET, handleTrigger);
  server.on("/stop", HTTP_GET, handleStop);
  server.on("/wifi", HTTP_GET, handleWifiGet);
  server.on("/wifi", HTTP_POST, handleWifiPost);
  server.on("/scan", HTTP_GET, handleScan);
  server.on("/radio", HTTP_POST, handleRadio);
  server.on("/out", HTTP_GET, handleOutGet);
  server.on("/out", HTTP_POST, handleOutPost);
  server.on("/cfg", HTTP_GET, handleCfg);
  server.on("/alarm", HTTP_POST, handleAlarm);
  server.on("/test", HTTP_POST, handleTest);
  server.on("/ranges", HTTP_POST, handleRanges);
  server.on("/update", HTTP_POST, handleUpdateDone, handleUpdateData);
  server.onNotFound([]() { sendText(404, "Not found"); });
  server.begin();

  esp_task_wdt_config_t wc = {};
  wc.timeout_ms = WDT_MS; wc.idle_core_mask = 1;     // keep the core default: idle task of core 0 watched wc.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&wc) != ESP_OK) esp_task_wdt_init(&wc);
  wdtOn = esp_task_wdt_add(NULL) == ESP_OK;

  battShowUntil = millis() + 2000;                           // power-on: battery colour for 2 s
}

void loop() {
  static uint32_t lastBatt = 0;
  uint32_t now = millis();
  wdtFeed();
  touchPump();
  buttonUpdate();
  if (now - lastBatt >= 250) { lastBatt = now; battRead(); }
  evaluate();
  buzzerUpdate();
  ledUpdate();
  server.handleClient();
  wifiManage();
  if (radioApplyAt && (int32_t)(now - radioApplyAt) >= 0) { radioApplyAt = 0; applyRadio(); }
}

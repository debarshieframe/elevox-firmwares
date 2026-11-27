/*
  Elevox SBox MkIV  |  ESP-07S firmware: Hook Monitor  |  v0.1.2  (2026-11-25)
  Eframe Infomedia Pvt. Ltd.   BENCH FIRMWARE. Not EN362 certified. Not for boxes on workers.

  WHAT IT DOES
  - Open hotspot "Elevox-XXXXXX" (no password), web page at http://192.168.4.1 (4 tabs: Hooks,
    Connectivity, Alarm, Update). Optional site Wi-Fi (up to 5 saved networks, one default).
  - GET /data   legacy JSON for the backend poller (elevox-repo telemetry_parser, no "protocol" field).
                Field names are editable on the page. Default:
                {"id":..,"raw1":int,"raw2":int,"b1":true,"b2":true,"b3":true,"mode":..,"alarm":bool,
                 "batt_pct":int,"batt_v":float}   raw = hook capacitance in 0.1 pF, -1 = fault.
  - GET /trigger (10 s backend alarm, mode MANUAL) and GET /stop (clears MANUAL only). Reply "ACK".
  - Relays settings to the STM32 (alarm on/off, sound, ranges). The STM32 owns the alarm logic.
  - STM32 OTA over its ROM bootloader (from v1.0, ST AN3155) and ESP self-update at /update.
    No login on anything (Ankit, 21 Nov 2026).

  HARDWARE (SBox MkIV Rev A1, as drawn)
  - UART0 swapped: GPIO15 TX -> STM32 PA10, GPIO13 RX <- STM32 PA9. 115200 8E1 for both the
    link and the STM32 bootloader, so no baud/parity switch is needed.
  - GPIO14 -> SW5 -> NRST, GPIO12 -> SW5 -> BOOT0 (both left as inputs except while flashing).
  - Debug log: Serial1 TX on GPIO2, 115200 8N1.

  LINK FRAMES (ASCII, "$...*HH\n", HH = XOR of the bytes between $ and *)
    STM32 -> ESP:  $H,ver   $V,a10,b10,mode,batt_pct,batt_mv,flags   $K,en,snd,n,{t,a1,a2,b1,b2}xn   $P,0|1
                   mode 0 NONE 1 HOOK 2 MANUAL 3 SENSOR; flags bit0 buzzer sounding, bit1 alarm enabled
    ESP -> STM32:  $G   $A,en,snd   $T,snd   $R,n,{t,a1,a2,b1,b2}xn   $M,0|1   $D,0|1 (v0.1.1 debug)
    v0.1.1: STM32 -> ESP $W,a1..a5,b1..b5 (per-circuit median ticks) just before $V while debug is on.
    POST /debug en=0|1 toggles it (off at power-up). /s then adds the 10 values to each sample.
  v0.1.2 RADIO: hotspot channel Auto (quietest of 1/6/11, picked by a scan at power-up) or fixed 1..13, and an
    802.11b option (better range, on by default). POST /radio ch=0..13 b=0|1, saved in /radio.txt.
    While joined to a site Wi-Fi the radio must use the router's channel, so the hotspot follows it.

  ARDUINO IDE (ESP8266 core 3.1.x): Generic ESP8266 Module, Flash 4MB (FS:2MB OTA:~1019KB),
  CPU 80 MHz, Crystal 26 MHz, Reset method no dtr (aka ck).
*/

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPUpdateServer.h>
#include <LittleFS.h>
#include <stdarg.h>
#include "page.h"

// ------------------------------------------------------------------ types (declared before use)
enum JobState : uint8_t { JOB_IDLE = 0, JOB_PROBE, JOB_START, JOB_WRITE, JOB_VERIFY, JOB_FINISH, JOB_DONE, JOB_FAILED };

struct ImageInfo { bool ok; uint32_t size; uint32_t crc; uint32_t sp; uint32_t resetVector; char reason[64]; };
struct Net       { char s[33]; char p[65]; bool d; };
struct Field     { char k[17]; char src[6]; char t[25]; };
struct Sample    { uint32_t seq; int32_t a; int32_t b; bool hasW; uint32_t w[10]; };
struct Range     { uint8_t t; int32_t a1, a2, b1, b2; };

// ------------------------------------------------------------------ constants
static const char *FW_VERSION = "0.1.3";
static const uint8_t PIN_STM_NRST = 14, PIN_STM_BOOT0 = 12;
static const uint8_t MAX_NETS = 5, MAX_FIELDS = 12, MAX_RANGES = 8, RING = 64;
static const uint32_t LINK_TIMEOUT_MS = 1000;   // no $V for 1 s -> hooks reported as fault (SENSOR)
static const char *NET_PATH = "/wifi.txt", *OUT_PATH = "/out.txt", *IMG_PATH = "/stm.bin", *TMP_PATH = "/stm_upload.bin", *RADIO_PATH = "/radio.txt";

// STM32 target (ST AN2606 / AN3155)
static const uint16_t EXPECTED_PID = 0x0431;
static const uint32_t FLASH_BASE = 0x08000000UL, FLASH_MAX = 512UL * 1024UL, RAM_BASE = 0x20000000UL, RAM_END = 0x20020000UL;
static const uint32_t SECTOR_KB[8] = {16, 16, 16, 16, 64, 128, 128, 128};
static const uint8_t BL_SYNC = 0x7F, BL_ACK = 0x79, BL_NACK = 0x1F;
static const uint8_t CMD_GET = 0x00, CMD_GET_ID = 0x02, CMD_READ = 0x11, CMD_WRITE = 0x31, CMD_ERASE = 0x43, CMD_EXT_ERASE = 0x44;
#define ACK_OK 0
#define ACK_NACK 1
#define ACK_TIMEOUT 2
static const uint16_t CHUNK = 256;
static const uint8_t CHUNKS_PER_LOOP = 4;

static const char *DEF_FIELDS[][2] = {{"id", "id"}, {"raw1", "a"}, {"raw2", "b"}, {"b1", "on"}, {"b2", "on"}, {"b3", "on"},
                                      {"mode", "mode"}, {"alarm", "alarm"}, {"batt_pct", "bp"}, {"batt_v", "bv"}};
static const char *MODE_NAME[4] = {"NONE", "HOOK", "MANUAL", "SENSOR"};

// ------------------------------------------------------------------ globals
ESP8266WebServer server(80);
ESP8266HTTPUpdateServer httpUpdater;
char hostName[24], boxId[33];

Net nets[MAX_NETS];   uint8_t netCount = 0;
Field fields[MAX_FIELDS]; uint8_t fieldCount = 0;
int8_t staTry = -1;   uint32_t staStartMs = 0;
uint8_t chanMode = 0, apChan = 0;     // v0.1.2: chanMode 0 = auto, else fixed 1..13; apChan = channel in use for the hotspot
bool phyB = true;                     // v0.1.2: force 802.11b
uint32_t radioApplyAt = 0;

// live state from the STM32
Sample ring[RING];    uint32_t seqNow = 0;
bool dbg = false, pendValid = false;   // v0.1.1 debug mode
uint32_t pendW[10];
int32_t lastA = -1, lastB = -1;
uint8_t stmMode = 3, battPct = 0, stmFlags = 0;
uint16_t battMv = 0;
uint32_t lastVMs = 0;
bool cfgValid = false, cfgFresh = false, powerOff = false;
uint8_t cfgEn = 1, cfgSnd = 1, rangeCount = 0;
Range ranges[MAX_RANGES];
char linkLine[320]; uint16_t linkLen = 0;

// STM32 flasher (v1.0)
JobState jobState = JOB_IDLE;
File jobFile;
uint32_t jobOffset = 0, jobSize = 0, jobStartMs = 0;
uint16_t lastPid = 0;
uint8_t blVersion = 0, eraseCmd = 0;
String lastResult = "none";
ImageInfo image = {false, 0, 0, 0, 0, "no image"};
bool flashTouched = false, uploadRejected = false;
File uploadFile;
uint32_t uploadSize = 0;

char jbuf[3072];      // shared JSON/text reply buffer (no String churn on the hot paths)

// ------------------------------------------------------------------ helpers
void logMsg(const char *fmt, ...) {
  char line[160];
  va_list ap; va_start(ap, fmt); vsnprintf(line, sizeof(line), fmt, ap); va_end(ap);
  Serial1.printf("[%6lu] %s\n", (unsigned long)(millis() / 100), line);
}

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

bool linkUp() { return lastVMs && millis() - lastVMs < LINK_TIMEOUT_MS && !powerOff; }

// ------------------------------------------------------------------ link to STM32
void linkSend(const char *fmt, ...) {
  char body[300];
  va_list ap; va_start(ap, fmt); vsnprintf(body, sizeof(body), fmt, ap); va_end(ap);
  uint8_t x = 0;
  for (const char *p = body; *p; p++) x ^= (uint8_t)*p;
  char out[312];
  snprintf(out, sizeof(out), "$%s*%02X\n", body, x);
  Serial.write((const uint8_t *)out, strlen(out));
}

// Splits a frame body into integer fields after the type letter. Returns count.
uint8_t splitInts(char *s, int32_t *v, uint8_t maxN) {
  uint8_t n = 0;
  char *p = strchr(s, ',');
  while (p && n < maxN) { v[n++] = strtol(p + 1, nullptr, 10); p = strchr(p + 1, ','); }
  return n;
}

void startWifi();

void linkHandle(char *line) {
  // line = "$X,...*HH"
  char *star = strrchr(line, '*');
  if (line[0] != '$' || !star) return;
  uint8_t x = 0;
  for (char *p = line + 1; p < star; p++) x ^= (uint8_t)*p;
  if (strtol(star + 1, nullptr, 16) != x) return;           // bad checksum: drop
  *star = 0;
  char type = line[1];
  int32_t v[3 + 5 * MAX_RANGES];
  uint8_t n = splitInts(line + 1, v, sizeof(v) / sizeof(v[0]));
  if (type == 'W' && n >= 10) {
    for (uint8_t i = 0; i < 10; i++) pendW[i] = (uint32_t)v[i];
    pendValid = true;
  } else if (type == 'V' && n >= 6) {
    lastA = v[0]; lastB = v[1]; stmMode = (uint8_t)constrain((int)v[2], 0, 3);
    battPct = (uint8_t)constrain((int)v[3], 0, 100); battMv = (uint16_t)v[4]; stmFlags = (uint8_t)v[5];
    Sample &s = ring[seqNow % RING];
    s.seq = ++seqNow; s.a = lastA; s.b = lastB;
    s.hasW = pendValid && dbg;
    if (s.hasW) memcpy(s.w, pendW, sizeof(pendW));
    pendValid = false;
    lastVMs = millis();
    if (powerOff) { powerOff = false; startWifi(); }
  } else if (type == 'K' && n >= 3) {
    cfgEn = v[0] ? 1 : 0; cfgSnd = (uint8_t)v[1];
    rangeCount = (uint8_t)min<int32_t>(v[2], MAX_RANGES);
    if (n < 3 + 5 * rangeCount) rangeCount = (n - 3) / 5;
    for (uint8_t i = 0; i < rangeCount; i++) {
      int32_t *r = v + 3 + 5 * i;
      ranges[i] = {(uint8_t)(r[0] ? 1 : 0), r[1], r[2], r[3], r[4]};
    }
    cfgValid = cfgFresh = true;
  } else if (type == 'H') {
    logMsg("STM32 hello: %s", line);
    linkSend("G");
    linkSend("D,%d", dbg ? 1 : 0);
  } else if (type == 'P' && n >= 1) {
    if (v[0] == 0 && !powerOff) {
      logMsg("STM32 soft-off: Wi-Fi off");
      powerOff = true;
      WiFi.mode(WIFI_OFF);
      WiFi.forceSleepBegin();
    } else if (v[0] == 1 && powerOff) {
      powerOff = false;
      startWifi();
    }
  }
}

void linkPump() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '$') linkLen = 0;
    if (c == '\n' || c == '\r') {
      if (linkLen) { linkLine[linkLen] = 0; linkHandle(linkLine); linkLen = 0; }
    } else if (linkLen < sizeof(linkLine) - 1) {
      linkLine[linkLen++] = c;
    } else {
      linkLen = 0;                                           // overlong: resync on next '$'
    }
  }
}

// Waits for a fresh $K after a settings change (STM32 echoes its stored config).
bool waitCfg(uint32_t ms) {
  cfgFresh = false;
  uint32_t t0 = millis();
  while (millis() - t0 < ms) { linkPump(); if (cfgFresh) return true; delay(2); }
  return false;
}

// ------------------------------------------------------------------ storage (LittleFS)
void loadNets() {
  netCount = 0;
  File f = LittleFS.open(NET_PATH, "r");
  while (f && f.available() && netCount < MAX_NETS) {
    String l = f.readStringUntil('\n');
    int a = l.indexOf('\t'), b = l.indexOf('\t', a + 1);
    if (a < 0 || b < 0) continue;
    Net &n = nets[netCount++];
    n.d = l.substring(0, a) == "1";
    copyStr(n.s, sizeof(n.s), l.substring(a + 1, b));
    copyStr(n.p, sizeof(n.p), l.substring(b + 1));
  }
  if (f) f.close();
}

void saveNets() {
  File f = LittleFS.open(NET_PATH, "w");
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
  Field tmp[MAX_FIELDS]; uint8_t n = 0;
  int start = 0;
  while (start < (int)spec.length() && n < MAX_FIELDS) {
    int end = spec.indexOf(';', start); if (end < 0) end = spec.length();
    String item = spec.substring(start, end); start = end + 1;
    int a = item.indexOf(':'); if (a < 1) continue;
    int b = item.indexOf(':', a + 1);
    String k = item.substring(0, a), s = item.substring(a + 1, b < 0 ? item.length() : b), t = b < 0 ? "" : item.substring(b + 1);
    String kk; for (char c : k) if (isalnum(c) || c == '_') kk += c;
    if (!kk.length()) continue;
    copyStr(tmp[n].k, sizeof(tmp[n].k), kk); copyStr(tmp[n].src, sizeof(tmp[n].src), s); copyStr(tmp[n].t, sizeof(tmp[n].t), t);
    n++;
  }
  if (!n) return false;
  memcpy(fields, tmp, sizeof(tmp)); fieldCount = n;
  return true;
}

void loadOut() {
  snprintf(boxId, sizeof(boxId), "SBOX-%06X", ESP.getChipId());
  defaultFields();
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
  f.println(boxId);
  for (uint8_t i = 0; i < fieldCount; i++) f.printf("%s%s:%s:%s", i ? ";" : "", fields[i].k, fields[i].src, fields[i].t);
  f.println();
  f.close();
}

// ------------------------------------------------------------------ Wi-Fi
void staBegin(int8_t i) {
  staTry = i; staStartMs = millis();
  WiFi.begin(nets[i].s, nets[i].p);
  logMsg("joining %s", nets[i].s);
}

// v0.1.2: score channels 1/6/11 by the networks heard on or next to them (stronger = worse), pick the lowest.
uint8_t pickChannel() {
  int n = WiFi.scanNetworks(false, true);
  const uint8_t cand[3] = {1, 6, 11};
  long best = 0x7FFFFFFFL; uint8_t pick = 1;
  for (uint8_t k = 0; k < 3; k++) {
    long score = 0;
    for (int i = 0; i < n; i++) {
      int d = abs((int)WiFi.channel(i) - (int)cand[k]);
      if (d < 5) score += (long)(WiFi.RSSI(i) + 100) * (5 - d);
    }
    if (score < best) { best = score; pick = cand[k]; }
  }
  WiFi.scanDelete();
  logMsg("channel scan: %d networks, hotspot on %u", n, pick);
  return pick;
}

void loadRadio() {
  File f = LittleFS.open(RADIO_PATH, "r");
  if (!f) return;
  String l = f.readStringUntil('\n'); f.close();
  int sp = l.indexOf(' ');
  if (sp < 0) return;
  int c = l.substring(0, sp).toInt();
  chanMode = (c >= 1 && c <= 13) ? c : 0;
  phyB = l.substring(sp + 1).toInt() != 0;
}

void saveRadio() { File f = LittleFS.open(RADIO_PATH, "w"); f.printf("%u %u\n", chanMode, phyB ? 1 : 0); f.close(); }

void startWifi() {
  WiFi.forceSleepWake();
  delay(1);
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.setPhyMode(phyB ? WIFI_PHY_MODE_11B : WIFI_PHY_MODE_11N);
  if (!apChan) apChan = chanMode ? chanMode : pickChannel();  // auto scan once per power-up, reused after soft-off
  WiFi.softAP(hostName, nullptr, apChan);                    // open hotspot, 192.168.4.1
  WiFi.hostname(hostName);
  WiFi.setAutoReconnect(true);
  staTry = -1;
  for (uint8_t i = 0; i < netCount; i++) if (nets[i].d) { staBegin(i); return; }
  if (netCount) staBegin(0);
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

// ------------------------------------------------------------------ STM32 image check + control pins (v1.0)
uint32_t crc32Update(uint32_t crc, const uint8_t *data, size_t len) {
  crc = ~crc;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1UL)));
  }
  return ~crc;
}

uint32_t readLE32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void checkImage() {
  image.ok = false; image.size = 0; image.crc = 0; image.sp = 0; image.resetVector = 0;
  if (!LittleFS.exists(IMG_PATH)) { strcpy(image.reason, "no image uploaded"); return; }
  File f = LittleFS.open(IMG_PATH, "r");
  if (!f) { strcpy(image.reason, "cannot open image"); return; }
  image.size = f.size();
  uint8_t buf[256]; uint32_t crc = 0; bool first = true;
  while (f.available()) {
    int n = f.read(buf, sizeof(buf));
    if (n <= 0) break;
    if (first && n >= 8) { image.sp = readLE32(buf); image.resetVector = readLE32(buf + 4); }
    first = false;
    crc = crc32Update(crc, buf, n);
    yield();
  }
  f.close();
  image.crc = crc;
  if (image.size < 64)          { strcpy(image.reason, "file too small"); return; }
  if (image.size > FLASH_MAX)   { strcpy(image.reason, "larger than 512 KB flash"); return; }
  if (image.sp < RAM_BASE || image.sp > RAM_END) { strcpy(image.reason, "not an STM32F411 .bin"); return; }
  if ((image.resetVector & 1UL) == 0 || image.resetVector < FLASH_BASE || image.resetVector >= FLASH_BASE + image.size) {
    strcpy(image.reason, "wrong base address (must be 0x08000000)"); return;
  }
  image.ok = true; strcpy(image.reason, "ok");
}

void stmPinsIdle() { pinMode(PIN_STM_NRST, INPUT); pinMode(PIN_STM_BOOT0, INPUT); }

// Pulse NRST low (never drive it high). bootloader=true holds BOOT0 high through reset.
void stmReset(bool bootloader) {
  pinMode(PIN_STM_BOOT0, OUTPUT); digitalWrite(PIN_STM_BOOT0, bootloader ? HIGH : LOW);
  delay(2);
  pinMode(PIN_STM_NRST, OUTPUT); digitalWrite(PIN_STM_NRST, LOW);
  delay(20);
  pinMode(PIN_STM_NRST, INPUT);
  delay(bootloader ? 150 : 30);
  if (!bootloader) pinMode(PIN_STM_BOOT0, INPUT);
}

// ------------------------------------------------------------------ AN3155 bootloader master (v1.0)
void blFlushRx() { while (Serial.available()) Serial.read(); }

int blRead(uint32_t timeoutMs) {
  uint32_t t0 = millis();
  while (!Serial.available()) { if (millis() - t0 > timeoutMs) return -1; yield(); }
  return Serial.read();
}

uint8_t blWaitAck(uint32_t timeoutMs) {
  int b = blRead(timeoutMs);
  if (b == BL_ACK) return ACK_OK;
  if (b == BL_NACK) return ACK_NACK;
  return ACK_TIMEOUT;
}

const char *ackName(uint8_t a) { return a == ACK_OK ? "ACK" : a == ACK_NACK ? "NACK" : "timeout"; }

bool blCommand(uint8_t cmd) {
  blFlushRx();
  Serial.write(cmd); Serial.write((uint8_t)(cmd ^ 0xFF));
  uint8_t a = blWaitAck(500);
  if (a != ACK_OK) { logMsg("cmd 0x%02X: %s", cmd, ackName(a)); return false; }
  return true;
}

bool blSendAddress(uint32_t addr) {
  uint8_t b[5] = {(uint8_t)(addr >> 24), (uint8_t)(addr >> 16), (uint8_t)(addr >> 8), (uint8_t)addr, 0};
  b[4] = b[0] ^ b[1] ^ b[2] ^ b[3];
  Serial.write(b, 5);
  uint8_t a = blWaitAck(500);
  if (a != ACK_OK) { logMsg("address 0x%08lX: %s", (unsigned long)addr, ackName(a)); return false; }
  return true;
}

bool blSync() {
  for (uint8_t attempt = 1; attempt <= 4; attempt++) {
    stmReset(true);
    blFlushRx();
    Serial.write(BL_SYNC);
    uint8_t a = blWaitAck(400);
    if (a == ACK_OK) { logMsg("bootloader sync OK (attempt %u)", attempt); return true; }
    logMsg("sync attempt %u: %s", attempt, ackName(a));
  }
  return false;
}

bool blGet() {
  if (!blCommand(CMD_GET)) return false;
  int n = blRead(200), ver = blRead(200);
  if (n < 0 || ver < 0) return false;
  blVersion = (uint8_t)ver; eraseCmd = 0;
  for (int i = 0; i < n; i++) {
    int c = blRead(200);
    if (c < 0) return false;
    if (c == CMD_EXT_ERASE || (c == CMD_ERASE && eraseCmd == 0)) eraseCmd = (uint8_t)c;
  }
  if (blWaitAck(200) != ACK_OK) return false;
  return eraseCmd != 0;
}

bool blGetId() {
  if (!blCommand(CMD_GET_ID)) return false;
  int n = blRead(200);
  if (n != 1) return false;
  int hi = blRead(200), lo = blRead(200);
  if (hi < 0 || lo < 0 || blWaitAck(200) != ACK_OK) return false;
  lastPid = (uint16_t)((hi << 8) | lo);
  logMsg("STM32 PID 0x%03X", lastPid);
  return true;
}

uint8_t sectorsFor(uint32_t size) {
  uint32_t covered = 0;
  for (uint8_t s = 0; s < 8; s++) { covered += SECTOR_KB[s] * 1024UL; if (covered >= size) return s + 1; }
  return 8;
}

bool blEraseSectors(uint8_t count) {
  if (!blCommand(eraseCmd)) return false;
  uint8_t x = 0;
  if (eraseCmd == CMD_EXT_ERASE) {
    uint8_t hdr[2] = {0x00, (uint8_t)(count - 1)};
    Serial.write(hdr, 2); x ^= hdr[0] ^ hdr[1];
    for (uint8_t s = 0; s < count; s++) { uint8_t sec[2] = {0x00, s}; Serial.write(sec, 2); x ^= sec[0] ^ sec[1]; }
  } else {
    Serial.write((uint8_t)(count - 1)); x ^= (uint8_t)(count - 1);
    for (uint8_t s = 0; s < count; s++) { Serial.write(s); x ^= s; }
  }
  Serial.write(x);
  return blWaitAck(40000) == ACK_OK;
}

bool blWrite(uint32_t addr, const uint8_t *data, uint16_t len) {
  if (!blCommand(CMD_WRITE) || !blSendAddress(addr)) return false;
  uint8_t n1 = (uint8_t)(len - 1), x = n1;
  Serial.write(n1);
  for (uint16_t i = 0; i < len; i++) x ^= data[i];
  Serial.write(data, len); Serial.write(x);
  return blWaitAck(1500) == ACK_OK;
}

bool blReadMem(uint32_t addr, uint8_t *data, uint16_t len) {
  if (!blCommand(CMD_READ) || !blSendAddress(addr)) return false;
  uint8_t n1 = (uint8_t)(len - 1);
  Serial.write(n1); Serial.write((uint8_t)(n1 ^ 0xFF));
  if (blWaitAck(500) != ACK_OK) return false;
  for (uint16_t i = 0; i < len; i++) { int b = blRead(200); if (b < 0) return false; data[i] = (uint8_t)b; }
  return true;
}

// ------------------------------------------------------------------ flash job (v1.0)
void jobFail(const char *why) {
  if (jobFile) jobFile.close();
  lastResult = String("FAILED: ") + why;
  logMsg("FAILED: %s", why);
  if (flashTouched) logMsg("STM32 left in bootloader (BOOT0 high). Flash again or recover by USB DFU.");
  else { stmReset(false); stmPinsIdle(); }
  jobState = JOB_FAILED;
}

uint16_t readChunk(uint8_t *buf) {
  uint32_t remain = jobSize - jobOffset;
  uint16_t len = remain > CHUNK ? CHUNK : (uint16_t)remain;
  jobFile.seek(jobOffset, SeekSet);
  if (jobFile.read(buf, len) != (int)len) return 0;
  uint16_t padded = (len + 3) & ~3;                         // write length must be a multiple of 4
  for (uint16_t i = len; i < padded; i++) buf[i] = 0xFF;
  return padded;
}

void jobStep() {
  static uint8_t buf[CHUNK], rb[CHUNK];
  switch (jobState) {
    case JOB_PROBE: {
      bool ok = blSync() && blGet() && blGetId();
      stmReset(false); stmPinsIdle();
      lastResult = ok ? String("probe OK, PID 0x") + String(lastPid, HEX) : String("probe FAILED (SW5 ON? power?)");
      jobState = ok ? JOB_DONE : JOB_FAILED;
      break;
    }
    case JOB_START: {
      jobStartMs = millis(); jobOffset = 0; flashTouched = false;
      checkImage();
      if (!image.ok) { jobFail(image.reason); return; }
      jobSize = image.size;
      jobFile = LittleFS.open(IMG_PATH, "r");
      if (!jobFile) { jobFail("cannot open image"); return; }
      if (!blSync())  { jobFail("bootloader did not answer (SW5 ON? power?)"); return; }
      if (!blGet())   { jobFail("GET failed"); return; }
      if (!blGetId()) { jobFail("GET_ID failed"); return; }
      if (lastPid != EXPECTED_PID) { jobFail("wrong MCU (PID mismatch)"); return; }
      flashTouched = true;
      if (!blEraseSectors(sectorsFor(jobSize))) { jobFail("erase failed (read/write protected?)"); return; }
      jobState = JOB_WRITE;
      break;
    }
    case JOB_WRITE: {
      for (uint8_t k = 0; k < CHUNKS_PER_LOOP && jobOffset < jobSize; k++) {
        uint16_t len = readChunk(buf);
        if (!len) { jobFail("file read error"); return; }
        if (!blWrite(FLASH_BASE + jobOffset, buf, len)) { jobFail("write failed"); return; }
        jobOffset += CHUNK;
      }
      if (jobOffset >= jobSize) { jobOffset = 0; jobState = JOB_VERIFY; }
      break;
    }
    case JOB_VERIFY: {
      for (uint8_t k = 0; k < CHUNKS_PER_LOOP && jobOffset < jobSize; k++) {
        uint16_t len = readChunk(buf);
        if (!len) { jobFail("file read error"); return; }
        if (!blReadMem(FLASH_BASE + jobOffset, rb, len)) { jobFail("read-back failed"); return; }
        if (memcmp(buf, rb, len)) {
          char why[48]; snprintf(why, sizeof(why), "verify mismatch at 0x%08lX", (unsigned long)(FLASH_BASE + jobOffset));
          jobFail(why); return;
        }
        jobOffset += CHUNK;
      }
      if (jobOffset >= jobSize) jobState = JOB_FINISH;
      break;
    }
    case JOB_FINISH: {
      jobFile.close(); flashTouched = false;
      stmReset(false); stmPinsIdle();                       // BOOT0 low + reset: run the new firmware
      lastResult = String("OK: ") + jobSize + " bytes flashed and verified in " + ((millis() - jobStartMs) / 1000) + " s";
      logMsg("%s", lastResult.c_str());
      jobState = JOB_DONE;
      break;
    }
    default: break;
  }
}

bool jobBusy() { return jobState >= JOB_PROBE && jobState <= JOB_FINISH; }

const char *jobName() {
  static const char *n[] = {"idle", "probing", "erasing", "writing", "verifying", "finishing", "done", "failed"};
  return n[jobState];
}

// ------------------------------------------------------------------ web: hooks + status
void sendJson() { server.send(200, "application/json", jbuf); }
void sendText(int code, const char *t) { server.send(code, "text/plain", t); }

void handleStatus() {                                         // GET /s?q=<last seq seen>
  uint32_t q = server.arg("q").toInt();
  uint32_t cap = dbg ? 25 : 40;                              // fewer samples per reply in debug (longer rows)
  if (seqNow - q > cap || q > seqNow) q = seqNow > cap ? seqNow - cap : 0;
  bool up = linkUp(), sta = WiFi.status() == WL_CONNECTED;
  size_t p = 0;
  jcat(&p, "{\"q\":%lu,\"v\":[", (unsigned long)seqNow);
  for (uint32_t s = q + 1; s <= seqNow; s++) {
    const Sample &x = ring[(s - 1) % RING];
    jcat(&p, "%s[%ld,%ld", s == q + 1 ? "" : ",", (long)x.a, (long)x.b);
    if (x.hasW) for (uint8_t i = 0; i < 10; i++) jcat(&p, ",%lu", (unsigned long)x.w[i]);
    jcat(&p, "]");
  }
  jcat(&p, "],\"dg\":%d,\"bp\":%u,\"m\":\"%s\",\"al\":%d,\"en\":%d,\"lk\":%d,\"ss\":", dbg ? 1 : 0, battPct, MODE_NAME[up ? stmMode : 3],
       up && (stmFlags & 1), cfgEn, up);
  jstr(&p, sta ? WiFi.SSID().c_str() : "");
  jcat(&p, ",\"ip\":\"%s\"}", sta ? WiFi.localIP().toString().c_str() : "");
  sendJson();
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

void handleData() {                                           // GET /data, legacy JSON for the backend
  bool up = linkUp();
  int32_t a = up ? lastA : -1, b = up ? lastB : -1;
  uint8_t m = up ? stmMode : 3;                              // no link = hook fault, never "NONE"
  size_t p = 0;
  jcat(&p, "{");
  for (uint8_t i = 0; i < fieldCount; i++) {
    const Field &f = fields[i];
    jcat(&p, "%s\"%s\":", i ? "," : "", f.k);
    if (!strcmp(f.src, "id")) jstr(&p, boxId);
    else if (!strcmp(f.src, "a")) jcat(&p, "%ld", (long)a);
    else if (!strcmp(f.src, "b")) jcat(&p, "%ld", (long)b);
    else if (!strcmp(f.src, "mode")) jcat(&p, "\"%s\"", MODE_NAME[m]);
    else if (!strcmp(f.src, "alarm")) jcat(&p, "%s", up && (stmFlags & 1) ? "true" : "false");
    else if (!strcmp(f.src, "bp")) jcat(&p, "%u", battPct);
    else if (!strcmp(f.src, "bv")) jcat(&p, "%u.%02u", (unsigned)(battMv / 1000), (unsigned)((battMv % 1000) / 10));
    else if (!strcmp(f.src, "on")) jcat(&p, "true");
    else jstr(&p, f.t);
  }
  jcat(&p, "}");
  corsHeaders();
  sendJson();
}

void handleTrigger() { linkSend("M,1"); sendText(200, "ACK"); }
void handleStop()    { linkSend("M,0"); sendText(200, "ACK"); }

// ------------------------------------------------------------------ web: Wi-Fi
void handleWifiGet() {
  bool sta = WiFi.status() == WL_CONNECTED;
  size_t p = 0;
  jcat(&p, "{\"s\":[");
  for (uint8_t i = 0; i < netCount; i++) { jcat(&p, "%s{\"s\":", i ? "," : ""); jstr(&p, nets[i].s); jcat(&p, ",\"d\":%d}", nets[i].d); }
  jcat(&p, "],\"c\":");
  jstr(&p, sta ? WiFi.SSID().c_str() : "");
  jcat(&p, ",\"ip\":\"%s\",\"cm\":%u,\"b\":%d,\"ch\":%d}", sta ? WiFi.localIP().toString().c_str() : "",
       chanMode, phyB ? 1 : 0, (int)WiFi.channel());
  sendJson();
}

void handleWifiPost() {                                       // a = c (connect) | d (default) | x (delete)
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

void handleScan() {                                           // async scan; page polls until done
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
    jcat(&p, "%s{\"s\":", first ? "" : ","); jstr(&p, s.c_str()); jcat(&p, ",\"r\":%d,\"c\":%d}", WiFi.RSSI(i), WiFi.channel(i));
    first = false;
  }
  jcat(&p, "]}");
  WiFi.scanDelete();
  sendJson();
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

// ------------------------------------------------------------------ web: alarm + ranges (owned by the STM32)
void handleCfg() {
  if (!cfgValid && linkUp()) { linkSend("G"); waitCfg(400); }
  size_t p = 0;
  jcat(&p, "{\"ok\":%d,\"en\":%u,\"snd\":%u,\"r\":[", cfgValid, cfgEn, cfgSnd);
  for (uint8_t i = 0; i < rangeCount; i++) {
    const Range &r = ranges[i];
    jcat(&p, "%s[%u,%ld,%ld,%ld,%ld]", i ? "," : "", r.t, (long)r.a1, (long)r.a2, (long)r.b1, (long)r.b2);
  }
  jcat(&p, "]}");
  sendJson();
}

void handleAlarm() {
  linkSend("A,%d,%d", server.arg("en").toInt() ? 1 : 0, constrain((int)server.arg("snd").toInt(), 0, 3));
  bool ok = waitCfg(800);
  sendText(ok ? 200 : 504, ok ? "OK" : "No reply from STM32");
}

void handleDebug() {                                          // v0.1.1: POST /debug en=0|1
  dbg = server.arg("en").toInt() != 0;
  linkSend("D,%d", dbg ? 1 : 0);
  sendText(200, dbg ? "Debug on" : "Debug off");
}

void handleRadio() {                                          // v0.1.2: POST /radio ch=0..13 b=0|1
  int c = server.arg("ch").toInt();
  chanMode = (c >= 1 && c <= 13) ? c : 0;
  phyB = server.arg("b").toInt() != 0;
  saveRadio();
  radioApplyAt = millis() + 500;                             // reply first, then move the hotspot
  sendText(200, WiFi.status() == WL_CONNECTED ? "Saved. On site Wi-Fi the channel follows the router."
                                             : "Saved. Hotspot restarting, reconnect if the page stalls.");
}

void applyRadio() {
  WiFi.setPhyMode(phyB ? WIFI_PHY_MODE_11B : WIFI_PHY_MODE_11N);
  apChan = chanMode ? chanMode : pickChannel();
  WiFi.softAP(hostName, nullptr, apChan);
}

void handleTest() { linkSend("T,%d", constrain((int)server.arg("snd").toInt(), 0, 3)); sendText(200, "OK"); }

void handleRanges() {                                         // r = "t,a1,a2,b1,b2;..." in 0.1 pF
  String spec = server.arg("r");
  char frame[300]; size_t p = 0; uint8_t n = 0;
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
    if (k != 5 || v[1] > v[2] || v[3] > v[4] || v[1] < 0 || v[3] < 0 || v[2] > 100000 || v[4] > 100000) {
      sendText(400, "Bad range row"); return;
    }
    n++;
  }
  p += snprintf(frame + p, sizeof(frame) - p, "R,%u", n);
  for (uint8_t i = 0; i < n; i++)
    p += snprintf(frame + p, sizeof(frame) - p, ",%ld,%ld,%ld,%ld,%ld", (long)(vals[i][0] ? 1 : 0), (long)vals[i][1], (long)vals[i][2], (long)vals[i][3], (long)vals[i][4]);
  linkSend("%s", frame);
  bool ok = waitCfg(4000) && rangeCount == n;                // STM32 saves to flash (sector erase ~1-2 s), then echoes
  snprintf(jbuf, sizeof(jbuf), ok ? "Saved %u ranges" : "STM32 did not confirm. Check the link.", n);
  sendText(ok ? 200 : 504, jbuf);
}

// ------------------------------------------------------------------ web: update (no login)
void handleStm() {
  uint8_t prog = 0;
  if (jobSize) {
    if (jobState == JOB_WRITE)  prog = 5 + 60UL * jobOffset / jobSize;
    if (jobState == JOB_VERIFY) prog = 65 + 34UL * jobOffset / jobSize;
  }
  size_t p = 0;
  jcat(&p, "{\"st\":\"%s\",\"p\":%u,\"busy\":%d,\"r\":", jobName(), prog, jobBusy());
  jstr(&p, lastResult.c_str());
  jcat(&p, "}");
  sendJson();
}

void handleStmProbe() { if (jobBusy()) { sendText(409, "Busy"); return; } jobState = JOB_PROBE; sendText(200, "Probing…"); }

void handleStmRun() {
  if (jobBusy()) { sendText(409, "Busy"); return; }
  stmReset(false); stmPinsIdle();
  lastResult = "STM32 restarted";
  sendText(200, "STM32 restarted");
}

void handleStmFlash() {
  if (jobBusy()) { sendText(409, "Busy"); return; }
  checkImage();
  if (!image.ok) { snprintf(jbuf, sizeof(jbuf), "Image rejected: %s", image.reason); sendText(400, jbuf); return; }
  jobState = JOB_START; jobSize = image.size; jobOffset = 0;
  sendText(200, "Flashing. Do not power off.");
}

void handleUploadData() {
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    uploadRejected = jobBusy(); uploadSize = 0;
    if (uploadRejected) return;
    LittleFS.remove(TMP_PATH);
    uploadFile = LittleFS.open(TMP_PATH, "w");
    if (!uploadFile) uploadRejected = true;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (uploadRejected) return;
    if (uploadSize + up.currentSize > FLASH_MAX || uploadFile.write(up.buf, up.currentSize) != up.currentSize) {
      uploadRejected = true; uploadFile.close(); LittleFS.remove(TMP_PATH); return;
    }
    uploadSize += up.currentSize;
  } else if (up.status == UPLOAD_FILE_END) {
    if (uploadRejected) return;
    uploadFile.close();
    LittleFS.remove(IMG_PATH);
    LittleFS.rename(TMP_PATH, IMG_PATH);
    checkImage();
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (uploadFile) uploadFile.close();
    LittleFS.remove(TMP_PATH);
    uploadRejected = true;
  }
}

void handleUploadDone() {
  if (uploadRejected) { sendText(400, "Upload rejected (busy, over 512 KB, or storage error)"); return; }
  snprintf(jbuf, sizeof(jbuf), "Stored %lu bytes, CRC32 %08lX. Image check: %s", (unsigned long)image.size, (unsigned long)image.crc, image.reason);
  sendText(image.ok ? 200 : 400, jbuf);
}

// ------------------------------------------------------------------ setup / loop
void setup() {
  stmPinsIdle();                                             // never touch NRST/BOOT0 at boot
  Serial1.begin(115200);
  Serial.setRxBufferSize(1024);
  Serial.begin(115200, SERIAL_8E1);
  Serial.swap();                                             // TX GPIO15, RX GPIO13
  logMsg("Elevox ESP-07S Hook Monitor v%s", FW_VERSION);

  if (!LittleFS.begin()) { LittleFS.format(); LittleFS.begin(); }
  loadNets();
  loadOut();
  loadRadio();
  checkImage();

  snprintf(hostName, sizeof(hostName), "Elevox-%06X", ESP.getChipId());
  startWifi();
  logMsg("hotspot %s at %s", hostName, WiFi.softAPIP().toString().c_str());

  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", PAGE_HTML); });
  server.on("/s", HTTP_GET, handleStatus);
  server.on("/data", HTTP_GET, handleData);
  server.on("/data", HTTP_OPTIONS, handleDataPreflight);
  server.on("/trigger", HTTP_GET, handleTrigger);
  server.on("/stop", HTTP_GET, handleStop);
  server.on("/wifi", HTTP_GET, handleWifiGet);
  server.on("/wifi", HTTP_POST, handleWifiPost);
  server.on("/scan", HTTP_GET, handleScan);
  server.on("/out", HTTP_GET, handleOutGet);
  server.on("/out", HTTP_POST, handleOutPost);
  server.on("/cfg", HTTP_GET, handleCfg);
  server.on("/alarm", HTTP_POST, handleAlarm);
  server.on("/test", HTTP_POST, handleTest);
  server.on("/debug", HTTP_POST, handleDebug);
  server.on("/radio", HTTP_POST, handleRadio);
  server.on("/ranges", HTTP_POST, handleRanges);
  server.on("/stm", HTTP_GET, handleStm);
  server.on("/stm/probe", HTTP_POST, handleStmProbe);
  server.on("/stm/run", HTTP_POST, handleStmRun);
  server.on("/stm/flash", HTTP_POST, handleStmFlash);
  server.on("/stm/upload", HTTP_POST, handleUploadDone, handleUploadData);
  httpUpdater.setup(&server, "/update");                     // ESP self-update, no login
  server.onNotFound([]() { sendText(404, "Not found"); });
  server.begin();
  linkSend("G");                                             // ask the STM32 for its stored settings
  linkSend("D,0");                                           // v0.1.1: debug starts off on both sides
}

void loop() {
  if (jobBusy()) { server.handleClient(); jobStep(); return; }   // UART belongs to the bootloader
  linkPump();
  if (powerOff) { delay(5); return; }                        // soft-off: Wi-Fi asleep, wait for $P,1 or $V
  server.handleClient();
  wifiManage();
  if (radioApplyAt && (int32_t)(millis() - radioApplyAt) >= 0) { radioApplyAt = 0; applyRadio(); }
}

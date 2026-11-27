// SoftAP + HTTP. Kept deliberately simple: no captive DNS, no mDNS, no OTA at boot.
// Those features have all broken SoftAP page loads on ESP8266 in the field.
#include "api.h"
#include "mux_app.h"
#include "index_html.h"

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPUpdateServer.h>

namespace {

ESP8266WebServer server(80);
ESP8266HTTPUpdateServer httpUpdater;
const IPAddress AP_IP(192, 168, 4, 1);
const IPAddress AP_MASK(255, 255, 255, 0);
char apSsid[32];
bool apUp = false;
bool browserReady = false;   // true after first successful /data
uint8_t lastStations = 0;

// Tiny page in RAM — if this fails, the problem is Wi-Fi/IP, not the big UI.
const char BOOT_HTML[] =
    "<!DOCTYPE html><html><head><meta charset=utf-8>"
    "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
    "<title>RC Sense Test</title></head><body style=\"font:16px sans-serif;padding:24px\">"
    "<h1>mux-test-v1.17</h1>"
    "<p>SoftAP web server is alive. Pins: CH0=D1, CH1=D2, CH2=D5, CH3=D7 (no mux, no A0).</p>"
    "<p><a href=/app>Open live sense page</a></p>"
    "<p><a href=/ping>ping</a> · <a href=/data>data JSON</a> · <a href=/update>OTA update</a></p>"
    "</body></html>";

void logReq(const char* tag) {
  Serial.printf("[HTTP] %s %s host=%s from %s heap=%u\n", tag, server.uri().c_str(),
                server.hostHeader().c_str(), server.client().remoteIP().toString().c_str(),
                ESP.getFreeHeap());
}

bool startHotspot() {
  // Classic ESP8266 SoftAP bring-up (matches Espressif / Arduino examples).
  WiFi.persistent(false);
  WiFi.softAPdisconnect(true);
  delay(50);
  WiFi.mode(WIFI_AP);
  delay(50);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);

  // Config BEFORE softAP — documented order for a stable 192.168.4.1.
  if (!WiFi.softAPConfig(AP_IP, AP_IP, AP_MASK)) {
    Serial.println("[NET] softAPConfig FAILED");
  }

  for (uint8_t attempt = 1; attempt <= 3; attempt++) {
    // Open network, channel 6 (1 is often crowded), max 4 stations.
    if (WiFi.softAP(apSsid, nullptr, 6, false, 4)) {
      delay(500);  // DHCP server needs a moment (examples use ~500 ms)
      IPAddress ip = WiFi.softAPIP();
      Serial.printf("[NET] softAP OK ssid=%s ip=%s ch=6\n", apSsid, ip.toString().c_str());
      if (ip != AP_IP) {
        Serial.println("[NET] WARNING: IP is not 192.168.4.1 — use the IP printed above");
      }
      return true;
    }
    Serial.printf("[NET] softAP failed attempt %u\n", attempt);
    delay(300);
  }
  return false;
}

void handleData() {
  browserReady = true;
  logReq("GET");
  uint32_t since = server.hasArg("ev") ? (uint32_t)server.arg("ev").toInt() : 0;
  String j;
  j.reserve(2600);
  j = "{\"fw\":\"";
  j += FIRMWARE_VERSION;
  j += "\",\"up\":";
  j += millis();
  j += ",\"heap\":";
  j += ESP.getFreeHeap();
  j += ",\"sps\":";
  j += samplesPerSec;
  j += ",\"rev\":";
  j += settingsRev;
  j += ",\"mhz\":";
  j += CYCLES_PER_US;
  j += ",\"cfg\":{\"mode\":";
  j += cfg.mode;
  j += ",\"ceil\":";
  j += cfg.ceilUs;
  j += ",\"samples\":";
  j += cfg.samples;
  j += ",\"window\":";
  j += cfg.windowMs;
  j += ",\"median\":";
  j += cfg.median ? "true" : "false";
  j += ",\"ema\":";
  j += cfg.emaOn ? "true" : "false";
  j += ",\"alpha\":";
  j += cfg.alphaPct;
  j += ",\"band\":";
  j += cfg.bandPct;
  j += ",\"contact\":";
  j += cfg.contactPct;
  j += ",\"lock\":";
  j += cfg.lockCh;
  j += "},\"pins\":[\"D1\",\"D2\",\"D5\",\"D7\"],\"ch\":[";
  for (uint8_t i = 0; i < MUX_CHANNELS; i++) {
    Channel& c = chans[i];
    if (i) j += ',';
    j += "{\"valid\":";
    j += c.valid ? "true" : "false";
    j += ",\"pin\":\"";
    j += SENSE_PIN_NAMES[i];
    j += "\",\"v\":";
    j += String(c.value, 3);
    j += ",\"f\":";
    j += String(c.frameValue, 3);
    j += ",\"b\":";
    j += String(baseline[i], 3);
    j += ",\"p2p\":";
    j += c.p2p;
    j += ",\"af\":";
    j += c.aggFrames;
    j += ",\"as\":";
    j += c.aggSamples;
    j += ",\"at\":";
    j += c.aggTimeouts;
    j += ",\"mn\":";
    j += String(c.aggMin, 3);
    j += ",\"mx\":";
    j += String(c.aggMax, 3);
    j += ",\"avg\":";
    j += String(c.aggFrames ? c.aggSum / c.aggFrames : 0, 3);
    j += '}';
    c.aggFrames = c.aggSamples = c.aggTimeouts = 0;
    c.aggSum = 0;
    c.aggMin = c.aggMax = 0;
  }
  j += "],\"ev\":[";
  uint32_t first = eventCount > EVENT_SLOTS ? eventCount - EVENT_SLOTS + 1 : 1;
  if (since + 1 > first) first = since + 1;
  for (uint32_t id = first; id <= eventCount; id++) {
    const Event& e = events[(id - 1) % EVENT_SLOTS];
    if (id != first) j += ',';
    j += '[';
    j += e.id;
    j += ',';
    j += e.ms;
    j += ",\"";
    j += e.text;
    j += "\"]";
  }
  j += "]}";
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", j);
}

bool argInRange(const char* name, long lo, long hi, long& out) {
  String s = server.arg(name);
  if (!s.length() || s.length() > 6) return false;
  for (unsigned i = 0; i < s.length(); i++)
    if (s[i] < '0' || s[i] > '9') return false;
  out = s.toInt();
  return out >= lo && out <= hi;
}

void handleSettings() {
  logReq("POST");
  Settings next = cfg;
  long v;
  const char* bad = nullptr;
  if (server.hasArg("mode")) {
    if (argInRange("mode", 0, 1, v)) {
      if (v != next.mode) {
        next.mode = (uint8_t)v;
        next.ceilUs = v == MODE_FALL ? FALL_CEIL_US_DEFAULT : RISE_CEIL_US_DEFAULT;
      }
    } else
      bad = "mode must be 0 (fall) or 1 (rise)";
  }
  if (server.hasArg("ceil")) {
    long lo = next.mode == MODE_RISE ? 10 : 1000, hi = next.mode == MODE_RISE ? 500 : 20000;
    if (argInRange("ceil", lo, hi, v))
      next.ceilUs = (uint16_t)v;
    else
      bad = next.mode == MODE_RISE ? "rise timeout must be 10-500 us" : "fall timeout must be 1000-20000 us";
  }
  if (server.hasArg("n")) {
    if (argInRange("n", 1, MAX_SAMPLES, v))
      next.samples = (uint8_t)v;
    else
      bad = "n must be 1-64";
  }
  if (server.hasArg("window")) {
    if (argInRange("window", 0, 200, v))
      next.windowMs = (uint8_t)v;
    else
      bad = "window must be 0-200 ms";
  }
  if (server.hasArg("median")) {
    if (argInRange("median", 0, 1, v))
      next.median = v;
    else
      bad = "median must be 0 or 1";
  }
  if (server.hasArg("ema")) {
    if (argInRange("ema", 0, 1, v))
      next.emaOn = v;
    else
      bad = "ema must be 0 or 1";
  }
  if (server.hasArg("alpha")) {
    if (argInRange("alpha", 1, 100, v))
      next.alphaPct = (uint8_t)v;
    else
      bad = "alpha must be 1-100";
  }
  if (server.hasArg("band")) {
    if (argInRange("band", 1, 100, v))
      next.bandPct = (uint8_t)v;
    else
      bad = "band must be 1-100";
  }
  if (server.hasArg("contact")) {
    if (argInRange("contact", 5, 1000, v))
      next.contactPct = (uint16_t)v;
    else
      bad = "contact must be 5-1000";
  }
  if (server.hasArg("lock")) {
    if (argInRange("lock", 0, 255, v) && (v < MUX_CHANNELS || v == 255))
      next.lockCh = (uint8_t)v;
    else
      bad = "lock must be 0-3 or 255";
  }
  if (bad) {
    server.send(400, "text/plain", bad);
    return;
  }
  bool measurementChanged = next.mode != cfg.mode || next.ceilUs != cfg.ceilUs || next.samples != cfg.samples ||
                            next.windowMs != cfg.windowMs || next.median != cfg.median;
  cfg = next;
  settingsRev++;
  if (measurementChanged) {
    applyPinMode();
    resetReadings();
  }
  if (next.lockCh != 255 && server.hasArg("lock"))
    logEvent("locked on CH%u (%s/GPIO%u)", cfg.lockCh, SENSE_PIN_NAMES[cfg.lockCh], SENSE_PINS[cfg.lockCh]);
  else if (server.hasArg("lock"))
    logEvent("channel lock off, scanning all");
  logEvent("rev %u: %s n=%u win=%ums %s ema=%s/%u%%", settingsRev, cfg.mode == MODE_RISE ? "RISE" : "FALL",
           cfg.samples, cfg.windowMs, cfg.median ? "median" : "mean", cfg.emaOn ? "on" : "off", cfg.alphaPct);
  server.send(200, "application/json", String("{\"rev\":") + settingsRev + "}");
}

void handleBaseline() {
  logReq("POST");
  String a = server.arg("action");
  if (a == "clear") {
    for (uint8_t i = 0; i < MUX_CHANNELS; i++) baseline[i] = 0;
    logEvent("baseline cleared");
  } else if (a == "capture") {
    for (uint8_t i = 0; i < MUX_CHANNELS; i++)
      baseline[i] = chans[i].valid && chans[i].value > 0 ? chans[i].value : 0;
    logEvent("baseline: %.1f %.1f %.1f %.1f", baseline[0], baseline[1], baseline[2], baseline[3]);
  } else {
    server.send(400, "text/plain", "action must be capture or clear");
    return;
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

void serveBootPage() {
  logReq("GET");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/html", BOOT_HTML);
}

void serveAppPage() {
  logReq("GET");
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/html", INDEX_HTML);
}

void registerRoutes() {
  server.on("/ping", HTTP_ANY, []() {
    logReq("PING");
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "text/plain", "pong");
  });
  // / = tiny proof page (always works if TCP reaches the chip)
  server.on("/", HTTP_ANY, serveBootPage);
  // Full UI
  server.on("/app", HTTP_ANY, serveAppPage);
  // Also allow old bookmark
  server.on("/index.html", HTTP_ANY, serveAppPage);
  server.on("/data", HTTP_GET, handleData);
  server.on("/settings", HTTP_POST, handleSettings);
  server.on("/baseline", HTTP_POST, handleBaseline);
  server.on("/favicon.ico", []() { server.send(204, "text/plain", ""); });
  httpUpdater.setup(&server, "/update");
  server.onNotFound([]() {
    logReq("404→boot");
    serveBootPage();
  });
}

}  // namespace

void apiBegin(uint32_t chipId) {
  snprintf(apSsid, sizeof(apSsid), "SBox-MuxTest-%x", chipId);
  apUp = startHotspot();
  registerRoutes();
  server.begin();
  Serial.printf("[HTTP] listening on port 80, heap %u\n", ESP.getFreeHeap());

  if (apUp) {
    IPAddress ip = WiFi.softAPIP();
    Serial.println("--------------------------------------------------");
    Serial.printf("1) Join Wi-Fi:  %s  (open, no password)\n", apSsid);
    Serial.printf("2) On phone: turn OFF mobile data for this test\n");
    Serial.printf("3) Browser:   http://%s/     (expect proof page)\n", ip.toString().c_str());
    Serial.printf("4) Then:      http://%s/app  (live 4-channel UI)\n", ip.toString().c_str());
    Serial.printf("5) Or:        http://%s/ping (expect pong)\n", ip.toString().c_str());
    Serial.println("--------------------------------------------------");
  } else {
    Serial.println("[NET] hotspot FAILED — nothing will load until SoftAP starts");
  }
  logEvent(apUp ? "hotspot up: %s" : "hotspot FAILED: %s", apSsid);
}

void apiPumpNetwork(uint8_t passes) {
  if (passes < 1) passes = 1;
  for (uint8_t i = 0; i < passes; i++) {
    server.handleClient();
    yield();
  }
}

void apiLoop() { apiPumpNetwork(4); }

bool apiSensingAllowed() {
  // No stations → sense freely. With stations → wait until /data proves the page is up
  // so the first HTML fetch is not starved by sampling.
  if (WiFi.softAPgetStationNum() == 0) return true;
  return browserReady;
}

void apiOnStationCount(uint8_t clients) {
  if (clients != lastStations) {
    Serial.printf("[NET] stations %u → %u\n", lastStations, clients);
    if (clients == 0) browserReady = false;
    if (clients > lastStations) browserReady = false;  // new join: quiet until /data
    lastStations = clients;
  }
}

bool apiOtaBusy() { return false; }
bool apiApUp() { return apUp; }
const char* apiApSsid() { return apSsid; }

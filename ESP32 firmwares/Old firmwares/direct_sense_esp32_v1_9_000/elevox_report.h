// Elevox report-in and announcement: lets the Elevox server find this box without anyone typing its IP.
// Shared by elevox_touch_v1 and direct_sense_esp32 (copy this file next to the .ino; keep both copies the same).
//
// 1. mDNS: announces "_elevox._tcp" with TXT id / fw / sensing, next to the existing <hostname>.local name.
//    The Elevox server listens for it on the same Wi-Fi.
// 2. Report-in: when a server address is saved on http://<box>/report, a background task POSTs
//    {"id","ip","firmware","sensing","hostname","rssi"} to <server>/discovery/announce right after joining
//    Wi-Fi and then every 60 s. direct_sense_esp32 v1.9 adds "power" ("ON"/"OFF"; a last report with
//    "OFF" goes out before the power key puts the box to sleep). Other firmware leaves powerState unset.
//    Works through https (e.g. a Cloudflare Tunnel) as well as on the LAN.
//    The request runs on core 0 at the lowest priority, so sensing and the web server are never blocked.
//
// Use (after MDNS.begin and before server.begin):
//   reportBegin(deviceId, FIRMWARE_VERSION, hostName, sensingNameFn);
//   reportRoutes(server);
#pragma once
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <ESPmDNS.h>

#ifndef ELEVOX_REPORT_PERIOD_MS
#define ELEVOX_REPORT_PERIOD_MS 60000
#endif

namespace elevox_report {
struct Config { char url[100]; char key[49]; };
Config cfg = {"", ""};
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
volatile bool kick = true;
volatile int lastStatus = 0;        // HTTP status of the last report, or a negative HTTPClient error
volatile uint32_t lastAtMs = 0;
volatile uint32_t reports = 0;
const char *devId = "";
const char *firmware = "";
const char *host = "";
const char *(*sensingName)() = nullptr;
const char *volatile powerState = nullptr;   // v1.9: "ON" / "OFF" sent as "power" when set (nullptr: field left out)

inline bool validUrl(const String &u) {
  if (!(u.startsWith("http://") || u.startsWith("https://")) || u.length() >= sizeof(cfg.url) || u.length() < 10) return false;
  for (size_t i = 0; i < u.length(); i++) {
    char c = u[i];
    if (c <= ' ' || c == '"' || c == '\\' || c == '<' || c == '>' || c == 127) return false;
  }
  return true;
}

inline void load() {
  Preferences p;
  p.begin("report", true);
  String u = p.getString("url", ""), k = p.getString("key", "");
  p.end();
  portENTER_CRITICAL(&mux);
  strlcpy(cfg.url, u.c_str(), sizeof(cfg.url));
  strlcpy(cfg.key, k.c_str(), sizeof(cfg.key));
  portEXIT_CRITICAL(&mux);
}

inline void save(const String &u, const String &k) {
  Preferences p;
  p.begin("report", false);
  p.putString("url", u);
  p.putString("key", k);
  p.end();
  portENTER_CRITICAL(&mux);
  strlcpy(cfg.url, u.c_str(), sizeof(cfg.url));
  strlcpy(cfg.key, k.c_str(), sizeof(cfg.key));
  portEXIT_CRITICAL(&mux);
  kick = true;
}

inline void jsonEscape(String &out, const char *s) {
  out += '"';
  for (; *s; s++) {
    if (*s == '"' || *s == '\\') { out += '\\'; out += *s; }
    else if ((uint8_t)*s >= 0x20) out += *s;
  }
  out += '"';
}

inline void reportOnce(const Config &c) {
  String target = c.url;
  while (target.endsWith("/")) target.remove(target.length() - 1);
  target += "/discovery/announce";
  IPAddress ip = WiFi.localIP();
  char ipText[16];
  snprintf(ipText, sizeof(ipText), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  String body;
  body.reserve(220);
  body = "{\"id\":"; jsonEscape(body, devId);
  body += ",\"ip\":"; jsonEscape(body, ipText);
  body += ",\"firmware\":"; jsonEscape(body, firmware);
  body += ",\"hostname\":"; jsonEscape(body, host);
  if (sensingName) { body += ",\"sensing\":"; jsonEscape(body, sensingName()); }
  const char *pw = powerState;
  if (pw) { body += ",\"power\":"; jsonEscape(body, pw); }
  int rssi = WiFi.RSSI();
  if (rssi < 0 && rssi > -120) { body += ",\"rssi\":"; body += rssi; }
  body += '}';

  HTTPClient http;
  WiFiClient plain;
  WiFiClientSecure secure;
  bool ok;
  if (target.startsWith("https://")) {
    secure.setInsecure();   // no CA bundle on the box; the key, not the certificate, authorises the report
    ok = http.begin(secure, target);
  } else {
    ok = http.begin(plain, target);
  }
  if (!ok) { lastStatus = -100; return; }
  http.setTimeout(5000);
  http.setConnectTimeout(5000);
  http.addHeader("Content-Type", "application/json");
  if (c.key[0]) http.addHeader("X-Elevox-Key", c.key);
  lastStatus = http.POST(body);
  http.end();
  reports++;
}

inline void task(void *) {
  uint32_t last = 0;
  IPAddress lastIp;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    if (WiFi.status() != WL_CONNECTED) continue;
    IPAddress now = WiFi.localIP();
    if (now != lastIp) { lastIp = now; kick = true; }   // new Wi-Fi or new address: report at once
    if (!kick && millis() - last < ELEVOX_REPORT_PERIOD_MS) continue;
    Config c;
    portENTER_CRITICAL(&mux);
    c = cfg;
    portEXIT_CRITICAL(&mux);
    kick = false;
    last = millis();
    if (!c.url[0]) continue;
    reportOnce(c);
    lastAtMs = millis();
  }
}

const char PAGE[] = R"rawliteral(<!DOCTYPE html><html><head><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Elevox server report</title><style>body{margin:0;padding:12px;font-family:sans-serif;background:#111;color:#eee;max-width:640px}
input,button{background:#222;color:#eee;border:1px solid #555;padding:6px 8px;margin:3px 0;width:100%;box-sizing:border-box}
button{width:auto}.m{color:#aaa;font-size:13px}a{color:#4af}</style></head><body>
<a href="/">&larr; Back</a><h2>Report to the Elevox server</h2>
<p class="m">When this box joins Wi-Fi it tells the Elevox server its address, so the box shows up under
<b>Register Elevox &rarr; Scan Wi-Fi</b>. Leave the address empty to turn this off; the box still announces itself
on the local network.</p>
<form id="f"><label class="m">Server address</label>
<input id="url" name="url" placeholder="https://api.example.com or http://192.168.100.10:8001" maxlength="99">
<label class="m">Key (DISCOVERY_ANNOUNCE_KEY in the server's .env; needed through a tunnel)</label>
<input id="key" name="key" type="password" maxlength="48" placeholder="unchanged">
<label class="m"><input type="checkbox" id="clear" style="width:auto"> remove the saved key</label><br>
<button>Save</button></form><p class="m" id="st">Loading...</p>
<script>
const $=id=>document.getElementById(id);
async function load(){try{const r=await(await fetch('/report.json')).json();$('url').value=r.url;
$('st').textContent=(r.key_set?'Key saved. ':'No key. ')+(r.url?(r.last_status?'Last report: HTTP '+r.last_status+', '+r.last_ago_s+' s ago.':'Not reported yet (needs Wi-Fi).'):'Report-in is off.');}
catch(e){$('st').textContent='Could not read settings';}}
$('f').onsubmit=async e=>{e.preventDefault();const b=new URLSearchParams({url:$('url').value.trim()});
if($('key').value)b.append('key',$('key').value);if($('clear').checked)b.append('clear_key','1');
const r=await fetch('/report',{method:'POST',body:b});if(!r.ok)alert(await r.text());$('key').value='';$('clear').checked=false;setTimeout(load,1500);};
load();setInterval(load,5000);
</script></body></html>)rawliteral";
}  // namespace elevox_report

// Announce "_elevox._tcp" (call after MDNS.begin) and start the report-in task.
inline void reportBegin(const char *deviceId, const char *firmware, const char *hostName,
                        const char *(*sensingName)() = nullptr) {
  using namespace elevox_report;
  devId = deviceId;
  elevox_report::firmware = firmware;
  host = hostName;
  elevox_report::sensingName = sensingName;
  load();
  if (MDNS.addService("elevox", "tcp", 80)) {
    MDNS.addServiceTxt("elevox", "tcp", "id", deviceId);
    MDNS.addServiceTxt("elevox", "tcp", "fw", firmware);
    if (sensingName) MDNS.addServiceTxt("elevox", "tcp", "sensing", sensingName());
  }
  xTaskCreatePinnedToCore(task, "elevox_report", 12288, nullptr, 1, nullptr, 0);
}

// GET /report (settings page), GET /report.json, POST /report url=&key=&clear_key=1
inline void reportRoutes(WebServer &server) {
  using namespace elevox_report;
  server.on("/report", HTTP_GET, [&server]() {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "text/html", PAGE);
  });
  server.on("/report.json", HTTP_GET, [&server]() {
    Config c;
    portENTER_CRITICAL(&mux);
    c = cfg;
    portEXIT_CRITICAL(&mux);
    String j = "{\"url\":";
    jsonEscape(j, c.url);
    j += ",\"key_set\":";
    j += c.key[0] ? "true" : "false";
    j += ",\"last_status\":";
    j += lastStatus;
    j += ",\"last_ago_s\":";
    j += lastAtMs ? (millis() - lastAtMs) / 1000 : 0;
    j += ",\"reports\":";
    j += reports;
    j += '}';
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", j);
  });
  server.on("/report", HTTP_POST, [&server]() {
    String u = server.arg("url");
    u.trim();
    if (u.length() && !validUrl(u)) {
      server.send(400, "text/plain", "Use an http:// or https:// address up to 99 characters, without spaces");
      return;
    }
    Config c;
    portENTER_CRITICAL(&mux);
    c = cfg;
    portEXIT_CRITICAL(&mux);
    String k = server.hasArg("key") ? server.arg("key") : String(c.key);
    if (server.arg("clear_key") == "1") k = "";
    if (k.length() > 48) { server.send(400, "text/plain", "Key is at most 48 characters"); return; }
    save(u, k);
    server.send(200, "application/json", "{\"ok\":true}");
  });
}

#pragma once
// v1.7 hotspot + saved networks, with a v8.0.1-shaped GET /wifi that never returns a password.
// POST /wifi: the bench page sends action plus `pass`. The Elevox website sends action plus
// `password`, `make_default` and `index`. No action means the v8.0.1 save.

inline int8_t wifiFind(const char* ssid) {
  if (!ssid || !ssid[0]) return -1;
  for (uint8_t i = 0; i < wifiCount; i++) if (strcmp(wifiNets[i].ssid, ssid) == 0) return (int8_t)i;
  return -1;
}
inline void wifiPersist() {
  wifiPrefs.begin("wifi", false);
  wifiPrefs.clear();
  wifiPrefs.putUChar("n", wifiCount);
  wifiPrefs.putChar("def", wifiDefault);
  wifiPrefs.putBool("apKeep", apKeepOn);
  wifiPrefs.putBool("auto", wifiAutoConnect);
  for (uint8_t i = 0; i < wifiCount; i++) {
    char ks[8], kp[8];
    snprintf(ks, sizeof(ks), "s%u", i);
    snprintf(kp, sizeof(kp), "p%u", i);
    wifiPrefs.putString(ks, wifiNets[i].ssid);
    wifiPrefs.putString(kp, wifiNets[i].pass);
  }
  wifiPrefs.end();
}
inline void wifiLoad() {
  wifiPrefs.begin("wifi", true);
  wifiCount = wifiPrefs.getUChar("n", 0);
  if (wifiCount > WIFI_SLOTS) wifiCount = WIFI_SLOTS;
  wifiDefault = wifiPrefs.getChar("def", (char)-1);
  apKeepOn = wifiPrefs.getBool("apKeep", true);
  wifiAutoConnect = wifiPrefs.getBool("auto", true);
  for (uint8_t i = 0; i < wifiCount; i++) {
    char ks[8], kp[8];
    snprintf(ks, sizeof(ks), "s%u", i);
    snprintf(kp, sizeof(kp), "p%u", i);
    String s = wifiPrefs.getString(ks, "");
    String p = wifiPrefs.getString(kp, "");
    strncpy(wifiNets[i].ssid, s.c_str(), sizeof(wifiNets[i].ssid) - 1);
    wifiNets[i].ssid[sizeof(wifiNets[i].ssid) - 1] = 0;
    strncpy(wifiNets[i].pass, p.c_str(), sizeof(wifiNets[i].pass) - 1);
    wifiNets[i].pass[sizeof(wifiNets[i].pass) - 1] = 0;
  }
  wifiPrefs.end();
  if (wifiDefault >= (int8_t)wifiCount) wifiDefault = -1;
}
inline void wifiCacheIps() {
  IPAddress ap = WiFi.softAPIP();
  snprintf(cachedApIp, sizeof(cachedApIp), "%u.%u.%u.%u", ap[0], ap[1], ap[2], ap[3]);
  cachedStaOk = WiFi.status() == WL_CONNECTED;
  if (cachedStaOk) {
    IPAddress ip = WiFi.localIP();
    snprintf(cachedStaIp, sizeof(cachedStaIp), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    strncpy(cachedStaSsid, WiFi.SSID().c_str(), sizeof(cachedStaSsid) - 1);
    cachedStaSsid[sizeof(cachedStaSsid) - 1] = 0;
  } else { cachedStaIp[0] = 0; cachedStaSsid[0] = 0; }
}
inline void wifiStartAp() {
  if (apRunning) return;
  IPAddress address(192, 168, 4, 1), mask(255, 255, 255, 0);
  WiFi.softAPConfig(address, address, mask);
  WiFi.softAP(apSsid);
  apRunning = true;
  hotspotStartCount++;
  dnsServer.stop();
  dnsServer.start(53, "*", address);
  wifiCacheIps();
  logEvent("hotspot on: %s", apSsid);
}
inline void wifiStopAp() {
  if (!apRunning) return;
  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  apRunning = false;
  if (WiFi.status() == WL_CONNECTED) WiFi.mode(WIFI_STA);
  logEvent("hotspot off (STA connected)");
}
inline void wifiBeginSta(const char* ssid, const char* pass, int8_t slot) {
  if (!ssid || !ssid[0]) return;
  staTarget = slot;
  lastAttemptProfile = slot;
  staConnecting = true;
  staLastTryMs = millis();
  routerAttemptCount++;
  WiFi.mode(apRunning || apKeepOn ? WIFI_AP_STA : WIFI_STA);
  if (apRunning || apKeepOn) wifiStartAp();
  WiFi.begin(ssid, pass && pass[0] ? pass : nullptr);
  logEvent("joining Wi-Fi: %s", ssid);
}
inline void wifiConnectSlot(int8_t i) {
  if (i < 0 || i >= (int)wifiCount) return;
  wifiBeginSta(wifiNets[i].ssid, wifiNets[i].pass, i);
}
inline void wifiApplyApPolicy() {
  bool staOk = WiFi.status() == WL_CONNECTED;
  if (staOk && !apKeepOn) wifiStopAp();
  else {
    WiFi.mode(staOk || staConnecting ? WIFI_AP_STA : WIFI_AP);
    wifiStartAp();
  }
}
inline void wifiService() {
  wl_status_t st = WiFi.status();
  if (st != staLastStatus) {
    if (st == WL_CONNECTED) {
      staConnecting = false;
      wifiCacheIps();
      logEvent("Wi-Fi connected: %s, http://%s/", cachedStaSsid, cachedStaIp);
      wifiApplyApPolicy();
    } else if (staLastStatus == WL_CONNECTED) {
      logEvent("Wi-Fi disconnected");
      wifiCacheIps();
      wifiApplyApPolicy();
    } else if (staConnecting && (st == WL_CONNECT_FAILED || st == WL_NO_SSID_AVAIL || st == WL_CONNECTION_LOST)) {
      staConnecting = false;
      automaticAttemptCancelledCount++;
      logEvent("Wi-Fi join failed (%d)", (int)st);
      wifiApplyApPolicy();
    }
    staLastStatus = st;
  }
  if (wifiAutoConnect && wifiDefault >= 0 && WiFi.status() != WL_CONNECTED && !staConnecting && millis() - staLastTryMs >= 30000) {
    wifiConnectSlot(wifiDefault);
  }
}
inline bool wifiSaveNet(const char* ssid, const char* pass) {
  if (!ssid || !ssid[0] || strlen(ssid) > 32) return false;
  if (pass && strlen(pass) > 64) return false;
  if (pass && pass[0] && strlen(pass) < 8) return false;
  int8_t i = wifiFind(ssid);
  bool created = false;
  if (i < 0) {
    if (wifiCount >= WIFI_SLOTS) return false;
    i = (int8_t)wifiCount++;
    created = true;
    wifiNets[i].pass[0] = 0;
  }
  strncpy(wifiNets[i].ssid, ssid, sizeof(wifiNets[i].ssid) - 1);
  wifiNets[i].ssid[sizeof(wifiNets[i].ssid) - 1] = 0;
  if (created || (pass && pass[0])) {
    strncpy(wifiNets[i].pass, pass ? pass : "", sizeof(wifiNets[i].pass) - 1);
    wifiNets[i].pass[sizeof(wifiNets[i].pass) - 1] = 0;
  }
  wifiPersist();
  return true;
}
inline bool wifiArgIndex(int8_t& index) {
  String raw = server.arg("index");
  if (raw.length() != 1 || raw[0] < '0' || raw[0] > '4') return false;
  index = (int8_t)raw.toInt();
  return true;
}
inline void wifiSendSaved(int code) {
  server.send(code, "application/json", "{\"ok\":true,\"saved\":true}");
}
inline void wifiLegacySave() {
  if (staConnecting) { server.send(409, "text/plain", "Connection change queued; retry shortly"); return; }
  String ssid = server.arg("ssid"); ssid.trim();
  String pass = server.hasArg("password") ? server.arg("password") : server.arg("pass");
  if (!ssid.length()) { server.send(400, "text/plain", "SSID and password required"); return; }
  if (pass.length() && pass.length() < 8) { server.send(400, "text/plain", "password must be empty (open) or at least 8 characters"); return; }
  if (!wifiSaveNet(ssid.c_str(), pass.c_str())) { server.send(400, "text/plain", "Use an SSID up to 32 bytes and an open or valid WPA password; maximum five profiles."); return; }
  int8_t i = wifiFind(ssid.c_str());
  // v8.0.1 connects on save, and moves the default only when make_default=1.
  bool makeDefault = server.hasArg("make_default") && server.arg("make_default") == "1";
  wifiAutoConnect = true;
  if (makeDefault) wifiDefault = i;
  wifiPersist();
  logEvent("Wi-Fi network saved: %s", ssid.c_str());
  wifiConnectSlot(i);
  wifiSendSaved(202);
}
inline void wifiLegacyIndex(const String& action) {
  int8_t index = -1;
  if (!wifiArgIndex(index) || index >= (int8_t)wifiCount) { server.send(400, "text/plain", "Invalid profile"); return; }
  if (action == "delete") {
    for (uint8_t k = index; k + 1 < wifiCount; k++) wifiNets[k] = wifiNets[k + 1];
    wifiCount--;
    if (wifiDefault == index) wifiDefault = -1;
    else if (wifiDefault > index) wifiDefault--;
    if (staTarget == index) staTarget = -1;
    else if (staTarget > index) staTarget--;
    wifiPersist();
    logEvent("Wi-Fi network deleted");
    wifiSendSaved(202);
    return;
  }
  wifiAutoConnect = true;
  if (action == "default") wifiDefault = index;
  wifiPersist();
  logEvent(action == "default" ? "default Wi-Fi set" : "Wi-Fi connect");
  wifiConnectSlot(action == "default" ? wifiDefault : index);
  wifiSendSaved(202);
}
inline void handleWifiPost() {
  String action = server.arg("action");
  if (!action.length()) { wifiLegacySave(); return; }
  if (action == "apkeep") {
    long v;
    if (!argInRange("keep", 0, 1, v)) { server.send(400, "text/plain", "keep must be 0 or 1"); return; }
    apKeepOn = v != 0;
    wifiPersist();
    wifiApplyApPolicy();
    logEvent("hotspot setting: %s", apKeepOn ? "keep on always" : "turn off when connected to Wi-Fi");
    server.send(200, "application/json", "{\"ok\":true}");
    return;
  }
  if (action == "disconnect") {
    wifiAutoConnect = false;
    staConnecting = false;
    staTarget = -1;
    wifiPersist();
    WiFi.disconnect(true, false);
    automaticAttemptCancelledCount++;
    wifiApplyApPolicy();
    logEvent("Wi-Fi auto-connect off");
    wifiSendSaved(202);
    return;
  }
  bool hasSsid = server.hasArg("ssid") && server.arg("ssid").length();
  if (server.hasArg("index") && !hasSsid && (action == "delete" || action == "connect" || action == "default")) {
    wifiLegacyIndex(action);
    return;
  }
  if (action == "save" && server.hasArg("password") && !server.hasArg("pass")) { wifiLegacySave(); return; }
  String ssid = server.arg("ssid"); ssid.trim();
  String pass = server.hasArg("pass") ? server.arg("pass") : server.arg("password");
  if (action == "save") {
    if (!ssid.length()) { server.send(400, "text/plain", "ssid required"); return; }
    if (pass.length() && pass.length() < 8) { server.send(400, "text/plain", "password must be empty (open) or at least 8 characters"); return; }
    if (!wifiSaveNet(ssid.c_str(), pass.c_str())) { server.send(400, "text/plain", "could not save (need SSID, max 5 networks, password rules)"); return; }
    logEvent("Wi-Fi network saved: %s", ssid.c_str());
    server.send(200, "application/json", "{\"ok\":true}");
    return;
  }
  if (action == "delete") {
    int8_t i = wifiFind(ssid.c_str());
    if (i < 0) { server.send(400, "text/plain", "network not found"); return; }
    for (uint8_t k = i; k + 1 < wifiCount; k++) wifiNets[k] = wifiNets[k + 1];
    wifiCount--;
    if (wifiDefault == i) wifiDefault = -1;
    else if (wifiDefault > i) wifiDefault--;
    wifiPersist();
    logEvent("Wi-Fi network deleted: %s", ssid.c_str());
    server.send(200, "application/json", "{\"ok\":true}");
    return;
  }
  if (action == "default" || action == "connect") {
    if (!ssid.length()) { server.send(400, "text/plain", "ssid required"); return; }
    int8_t i = wifiFind(ssid.c_str());
    if (pass.length()) {
      if (pass.length() < 8) { server.send(400, "text/plain", "password must be empty (open) or at least 8 characters"); return; }
      if (!wifiSaveNet(ssid.c_str(), pass.c_str())) { server.send(400, "text/plain", "could not save network"); return; }
      i = wifiFind(ssid.c_str());
    } else if (i < 0) { server.send(400, "text/plain", "unknown network: enter the password, or save it first"); return; }
    if (action == "default") { wifiDefault = i; wifiAutoConnect = true; wifiPersist(); logEvent("default Wi-Fi: %s", ssid.c_str()); }
    wifiConnectSlot(i);
    server.send(200, "application/json", "{\"ok\":true}");
    return;
  }
  server.send(400, "text/plain", "action must be save, delete, default, connect, disconnect or apkeep");
}
inline void showWifiStatus() {
  bool connected = WiFi.status() == WL_CONNECTED && !staConnecting;
  const char* state = (!wifiAutoConnect || !wifiCount) ? "hotspot-only" : connected ? "connected" : staConnecting ? "connecting" : "retry-wait";
  uint32_t elapsed = (uint32_t)(millis() - staLastTryMs);
  uint32_t retryIn = (staConnecting || connected || !wifiAutoConnect || !wifiCount || wifiDefault < 0) ? 0 : (elapsed < 30000 ? 30000 - elapsed : 0);
  uint32_t freeSpace = ESP.getFreeSketchSpace();
  uint32_t otaMax = freeSpace > 4096 ? (freeSpace - 4096) & 0xFFFFF000 : 0;
  jClear();
  jAdd("{\"status\":"); jQuoted(state);
  jAdd(",\"active\":"); jAddi((int)(connected || staConnecting ? staTarget : -1));
  jAdd(",\"default\":"); jAddi((int)wifiDefault);
  jAdd(",\"auto_connect\":"); jAddb(wifiAutoConnect);
  jAdd(",\"ap_ssid\":"); jQuoted(apSsid);
  jAdd(",\"ap_ip\":"); jQuoted(cachedApIp);
  jAdd(",\"sta_ip\":"); jQuoted(connected ? cachedStaIp : "");
  jAdd(",\"channel\":"); jAddi((int)WiFi.channel());
  jAdd(",\"hotspot_start_count\":"); jAddu(hotspotStartCount);
  jAdd(",\"router_attempt_count\":"); jAddu(routerAttemptCount);
  jAdd(",\"automatic_attempt_cancelled_count\":"); jAddu(automaticAttemptCancelledCount);
  jAdd(",\"retry_in_ms\":"); jAddu(retryIn);
  jAdd(",\"last_attempt_profile\":"); jAddi((int)lastAttemptProfile);
  jAdd(",\"profiles\":[");
  for (uint8_t i = 0; i < wifiCount; i++) {
    if (i) jAddc(',');
    jAdd("{\"ssid\":"); jQuoted(wifiNets[i].ssid); jAdd(",\"password\":\"\",\"saved\":");
    jAddb(wifiNets[i].pass[0] != 0); jAddc('}');
  }
  jAdd("],\"sketch_bytes\":"); jAddu(ESP.getSketchSize());
  jAdd(",\"ota_max_bytes\":"); jAddu(otaMax);
  jAdd(",\"heap\":"); jAddu(ESP.getFreeHeap()); jAddc('}');
  jDone();
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", jsonBuf);
}

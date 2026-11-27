#pragma once
// HTTP routes the Elevox website already calls. Behaviour matches v8.0.1 except where the
// v1.8 plan changes it (buckle alarm is not loaded at boot; passwords are never returned).

inline void setBuckleAlarm() {
  String raw = server.arg("enabled");
  if (raw != "0" && raw != "1") { server.send(400, "text/plain", "Buckle alarms must be 0 or 1"); return; }
  bool enabled = raw == "1";
  if (!saveBuckleAlarm(nvs, enabled)) {
    server.send(500, "text/plain", "Could not save buckle alarms; previous setting retained");
    return;
  }
  buckleAlarmEnabled = enabled;
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", enabled ? "{\"saved\":true,\"enabled\":true}" : "{\"saved\":true,\"enabled\":false}");
}
inline void saveSensingSelection() {
  String raw = server.arg("mode");
  if (raw.length() != 1 || raw[0] < '0' || raw[0] > '3') {
    server.send(400, "text/plain", "Choose sensing mode 0, 1, 2 or 3");
    return;
  }
  if (calibrationSession.running()) {
    server.send(409, "text/plain", "Finish or cancel calibration before changing sensing mode");
    return;
  }
  uint8_t requested = (uint8_t)(raw[0] - '0');
  if (requested != (uint8_t)sensingMode || !hasSavedSensingMode()) {
    if (!saveSensingMode(nvs, requested)) {
      server.send(500, "text/plain", "Sensing mode could not be saved; previous mode retained");
      return;
    }
  }
  if (requested != (uint8_t)sensingMode) applySensingMode(requested);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", String("{\"saved\":true,\"mode\":") + (unsigned)sensingMode + "}");
}
inline void saveDevicePreferences() {
  if (!server.hasArg("name") && !server.hasArg("light")) { server.send(400, "text/plain", "Name or theme required"); return; }
  String name = server.hasArg("name") ? server.arg("name") : String(preferences.name);
  if (name.length() != strlen(name.c_str()) || !validDeviceName(name.c_str())) {
    server.send(400, "text/plain", "Name: 1-32 letters, digits, spaces, hyphens or underscores; no leading/trailing spaces");
    return;
  }
  bool light = preferences.light;
  if (server.hasArg("light")) {
    String value = server.arg("light");
    if (value != "0" && value != "1") { server.send(400, "text/plain", "Theme must be 0 or 1"); return; }
    light = value == "1";
  }
  DevicePreferences candidate = makePreferences(name.c_str(), light), previous;
  nvs.get(1024, previous);
  if (memcmp(&candidate, &preferences, sizeof(candidate)) != 0) {
    nvs.put(1024, candidate);
    if (!nvs.commit()) {
      nvs.put(1024, previous);
      server.send(500, "text/plain", "Could not save device settings; previous settings retained");
      return;
    }
  }
  bool rename = strcmp(preferences.name, candidate.name) != 0;
  preferences = candidate;
  if (rename) { nameApplyPending = true; nameQueuedAt = millis(); }
  String json = "{\"saved\":true,\"reconnect\":" + String(rename ? "true" : "false") + ",\"name\":" + jsonString(preferences.name) + ",\"light\":" + String(light ? "true" : "false") + "}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}
inline bool persistCalibration(const prediction_calibration::PredictionCalibration& candidate) {
  prediction_calibration::PredictionCalibration previous;
  nvs.get(calibrationOffset((uint8_t)sensingMode), previous);
  nvs.put(calibrationOffset((uint8_t)sensingMode), candidate);
  if (!nvs.commit()) { nvs.put(calibrationOffset((uint8_t)sensingMode), previous); return false; }
  calibration = candidate;
  clearPrediction();
  return true;
}
inline void handleCalibration() {
  String action = server.arg("action");
  if (action == "cancel") {
    calibrationSession.cancel();
    calibrationHandled = false;
    calibrationSaveError = "";
  } else if (action == "clear") {
    if (sensingMode == TOUCH) { server.send(409, "text/plain", "Touch mode does not use discharge calibration"); return; }
    prediction_calibration::PredictionCalibration empty = {};
    if (!persistCalibration(empty)) { server.send(500, "text/plain", "Could not clear saved calibration"); return; }
    calibrationSession.cancel();
    calibrationHandled = false;
    calibrationSaveError = "";
  } else if (action == "step") {
    if (sensingMode == TOUCH) { server.send(409, "text/plain", "Touch mode does not use discharge calibration"); return; }
    String step = server.arg("step"), mode = server.arg("mode");
    if (step.length() != 1 || step[0] < '1' || step[0] > '3' || (mode != "1" && mode != "2")) {
      server.send(400, "text/plain", "Valid calibration step and reference mode required");
      return;
    }
    if (!calibrationSession.beginStep(step[0] - '0', millis(), mode[0] - '0')) {
      server.send(409, "text/plain", "Finish the current step and follow Free, A, then B");
      return;
    }
    calibrationHandled = false;
    calibrationSaveError = "";
  } else { server.send(400, "text/plain", "Unknown calibration action"); return; }
  server.send(200, "application/json", "{\"saved\":true}");
}
inline void serviceCalibration() {
  calibrationSession.poll(millis());
  if (calibrationSession.ready() && !calibrationHandled) {
    calibrationHandled = true;
    prediction_calibration::PredictionCalibration candidate;
    if (calibrationSession.candidate(candidate) && !persistCalibration(candidate))
      calibrationSaveError = "Could not save calibration; previous profile retained. Restart wizard to retry";
  }
}
inline void serviceDeviceSettings() {
  if (nameApplyPending && (uint32_t)(millis() - nameQueuedAt) >= 2000 && !otaBusy) {
    nameApplyPending = false;
    strncpy(apSsid, preferences.name, sizeof(apSsid) - 1);
    apSsid[sizeof(apSsid) - 1] = 0;
    if (apRunning) {
      WiFi.softAPdisconnect(true);
      apRunning = false;
    }
    wifiStartAp();
  }
}
inline void showDiagnostics() {
  char rangeFields[240];
  rangeJson(rangeFields, sizeof(rangeFields), hookRanges);
  uint32_t freeHeap = ESP.getFreeHeap();
  uint32_t maxBlock = ESP.getMaxAllocHeap();
  uint32_t frag = freeHeap ? (uint32_t)((1.0f - (float)maxBlock / (float)freeHeap) * 100.0f) : 0;
  String json;
  json.reserve(1600);
  json = "{\"firmware\":" + jsonString(FIRMWARE_VERSION) + ",\"device_id\":" + jsonString(deviceId) + ",\"device_name\":" + jsonString(preferences.name);
  json += ",\"sensing_mode\":" + String((unsigned)sensingMode) + ",\"sensing_name\":" + jsonString(sensingModeName(sensingMode)) + ",\"sensing_revision\":" + String(sensingRevision);
  json += ",\"uptime_ms\":" + String((uint32_t)millis()) + ",\"sample_seq\":" + String(sampleSequence);
  json += ",\"sample_age_ms\":" + String(sampleSequence ? (uint32_t)(millis() - sampleStamp) : UINT32_MAX);
  json += "," + String(rangeFields);
  json += ",\"hook_raw_a\":" + String(hookA.valid ? (int)hookA.med : -1) + ",\"hook_raw_b\":" + String(hookB.valid ? (int)hookB.med : -1);
  json += ",\"buckle_alarm_enabled\":" + String(buckleAlarmEnabled ? "true" : "false");
  json += ",\"wifi_mode\":" + String((unsigned)WiFi.getMode()) + ",\"wifi_channel\":" + String((int)WiFi.channel());
  json += ",\"hotspot_starts\":" + String(hotspotStartCount) + ",\"router_attempts\":" + String(routerAttemptCount) + ",\"auto_attempts_cancelled\":" + String(automaticAttemptCancelledCount);
  json += ",\"frame_ms\":" + String(frameDuration) + ",\"heap\":" + String(freeHeap) + ",\"max_free_block\":" + String(maxBlock) + ",\"heap_fragmentation\":" + String(frag);
  json += ",\"reset_reason\":" + jsonString(resetReasonText()) + ",\"wifi_status\":" + String((int)WiFi.status());
  json += ",\"rssi\":" + String(WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0);
  json += ",\"ap_clients\":" + String(WiFi.softAPgetStationNum());
  json += ",\"ap_ip\":" + jsonString(WiFi.softAPIP().toString().c_str());
  json += ",\"router_ip\":" + jsonString(WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "");
  json += ",\"hook_a_valid\":" + String(hookA.valid ? "true" : "false") + ",\"hook_b_valid\":" + String(hookB.valid ? "true" : "false");
  json += ",\"a_timeouts\":" + String(hookA.timeouts) + ",\"b_timeouts\":" + String(hookB.timeouts);
  json += ",\"mutual_valid\":" + String(mutualValid ? "true" : "false");
  json += ",\"prediction_calibrated\":" + String(prediction_calibration::validCalibration(calibration) ? "true" : "false");
  json += ",\"calibration_error\":" + jsonString(calibrationSaveError[0] ? calibrationSaveError : calibrationSession.error()) + "}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}
inline void handleLimits() {
  HookCaseLimits next = activeHookLimits();
  long v;
  if (server.hasArg("short")) { if (!argInRange("short", 1, 100000, v)) { server.send(400, "text/plain", "short out of range"); return; } next.shortMax = (int32_t)v; }
  if (server.hasArg("metal")) { if (!argInRange("metal", 1, 1000000, v)) { server.send(400, "text/plain", "metal out of range"); return; } next.metalMin = (int32_t)v; }
  if (server.hasArg("mixed")) { if (!argInRange("mixed", 1, 1000000, v)) { server.send(400, "text/plain", "mixed out of range"); return; } next.mixedMin = (int32_t)v; }
  if (server.hasArg("bridge")) { if (!argInRange("bridge", 1, 1000000, v)) { server.send(400, "text/plain", "bridge out of range"); return; } next.bridgeMin = (int32_t)v; }
  if (server.hasArg("held")) { if (!argInRange("held", 0, 1000000, v)) { server.send(400, "text/plain", "held out of range"); return; } next.heldMin = (int32_t)v; }
  if (server.hasArg("mdiff")) { if (!argInRange("mdiff", 1, 100000, v)) { server.send(400, "text/plain", "mdiff out of range"); return; } next.metalDiff = (int32_t)v; }
  if (server.hasArg("handa")) { if (!argInRange("handa", 1, 100000, v)) { server.send(400, "text/plain", "handa out of range"); return; } next.handDiffA = (int32_t)v; }
  if (server.hasArg("handb")) { if (!argInRangeSigned("handb", -100000, -1, v)) { server.send(400, "text/plain", "handb out of range"); return; } next.handDiffB = (int32_t)v; }
  if (server.hasArg("body")) { if (!argInRange("body", 1, 100000, v)) { server.send(400, "text/plain", "body out of range"); return; } next.bodyDrop = (int32_t)v; }
  if (!validHookLimitValues(next)) { server.send(400, "text/plain", "Limits must stay in order"); return; }
  if (!saveHookLimits(nvs, next)) { server.send(500, "text/plain", "Could not save classifier limits"); return; }
  hookCase.reset();
  server.send(200, "application/json", "{\"saved\":true}");
}
inline void handleConfig() {
  TuningSnapshot previous = captureTuning();
  bool ch = false;
  if (server.hasArg("thresh")) { server.send(409, "text/plain", "Hook limits are managed by the Elevox website"); return; }
  if (server.hasArg("guard")) { server.send(409, "text/plain", "Use the sensing mode selector"); return; }
  if (server.hasArg("settle")) { settleUs = constrain(server.arg("settle").toInt(), 0, 20000); ch = true; }
  if (server.hasArg("gap")) { gapMs = constrain(server.arg("gap").toInt(), 0, 200); ch = true; }
  if (server.hasArg("ema")) { emaOn = server.arg("ema").toInt() != 0; emaA = emaB = -1; ch = true; }
  if (server.hasArg("alpha")) { emaAlphaPct = constrain(server.arg("alpha").toInt(), 1, 100); ch = true; }
  if (server.hasArg("predict")) { predictOn = server.arg("predict").toInt() != 0; ch = true; }
  if (server.hasArg("msh")) { mutShortMax = constrain(server.arg("msh").toInt(), 1, 36000); ch = true; }
  if (server.hasArg("mbr")) { mutBridgeMax = constrain(server.arg("mbr").toInt(), 1, 36000); ch = true; }
  if (server.hasArg("pb")) { patBuckle = constrain(server.arg("pb").toInt(), 0, BUZZ_NPATS - 1); ch = true; }
  if (server.hasArg("ph")) { patHook = constrain(server.arg("ph").toInt(), 0, BUZZ_NPATS - 1); ch = true; }
  if (server.hasArg("pm")) { patManual = constrain(server.arg("pm").toInt(), 0, BUZZ_NPATS - 1); ch = true; }
  if (server.hasArg("baseA")) { baseA = constrain(server.arg("baseA").toInt(), 1, 1000000); ch = true; }
  if (server.hasArg("baseB")) { baseB = constrain(server.arg("baseB").toInt(), 1, 1000000); ch = true; }
  if (server.hasArg("buzz")) { buzzEnabled = server.arg("buzz").toInt() != 0; ch = true; }
  if (server.hasArg("vol")) { buzzVol = constrain(server.arg("vol").toInt(), 0, 100); ch = true; }
  if (server.hasArg("gain")) { gain = constrain(server.arg("gain").toInt(), 1, 10); ch = true; }
  if (server.hasArg("hd")) { hookDelta = constrain(server.arg("hd").toInt(), 20, 100000); ch = true; }
  if (server.hasArg("fb")) { freqBuckle = constrain(server.arg("fb").toInt(), 100, 8000); ch = true; }
  if (server.hasArg("fh")) { freqHook = constrain(server.arg("fh").toInt(), 100, 8000); ch = true; }
  if (server.hasArg("fm")) { freqManual = constrain(server.arg("fm").toInt(), 100, 8000); ch = true; }
  if (ch && !commitTuning(previous)) { server.send(500, "text/plain", "Configuration could not be persisted; previous settings retained"); return; }
  if (ch && (!buzzEnabled || buzzVol == 0)) buzzOff();
  if (ch && !predictOn) clearPrediction();
  server.send(200, "text/plain", "ok");
}
inline void setupEndpoints() {
  server.on("/", []() { server.sendHeader("Cache-Control", "no-store"); server.send_P(200, "text/html", INDEX_HTML); });
  server.on("/data", HTTP_GET, handleData);
  server.on("/bench", HTTP_GET, handleBench);
  server.on("/settings", HTTP_POST, handleSettings);
  server.on("/baseline", HTTP_POST, handleBaseline);
  server.on("/motion", HTTP_POST, handleMotion);
  server.on("/check", HTTP_POST, []() { wiringCheck(); server.send(200, "application/json", "{\"ok\":true}"); });
  server.on("/wifi", HTTP_GET, showWifiStatus);
  server.on("/wifi", HTTP_POST, handleWifiPost);
  server.on("/config", handleConfig);
  server.on("/trigger", []() {
    if (!alarmActive) { alarmActive = true; alarmStartTime = millis(); }
    server.send(200, "text/plain", "ACK");
  });
  server.on("/hook-ranges", HTTP_POST, saveHookRangeRequest);
  server.on("/buckle-alarm", HTTP_POST, setBuckleAlarm);
  server.on("/sensing", HTTP_POST, saveSensingSelection);
  server.on("/device", HTTP_POST, saveDevicePreferences);
  server.on("/calibration", HTTP_POST, handleCalibration);
  server.on("/diagnostics", HTTP_GET, showDiagnostics);
  server.on("/limits", HTTP_POST, handleLimits);
  server.on("/case-baseline", HTTP_POST, []() {
    hookCase.relearnBaseline();
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", "{\"relearning\":true}");
  });
  server.on("/thresholds", HTTP_POST, []() { server.send(409, "text/plain", "This firmware uses /hook-ranges; update the website"); });
  server.on("/generate_204", []() { server.send(204, "text/plain", ""); });
  server.on("/gen_204", []() { server.send(204, "text/plain", ""); });
  server.on("/hotspot-detect.html", []() { server.send(200, "text/html", "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>"); });
  server.on("/library/test/success.html", []() { server.send(200, "text/html", "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>"); });
  server.on("/connecttest.txt", []() { server.send(200, "text/plain", "Microsoft Connect Test"); });
  server.on("/ncsi.txt", []() { server.send(200, "text/plain", "Microsoft NCSI"); });
  server.on("/favicon.ico", []() { server.send(204, "text/plain", ""); });
  server.on("/connect", []() { server.sendHeader("Cache-Control", "no-store"); server.send_P(200, "text/html", INDEX_HTML); });
  server.onNotFound([]() { server.send(404, "text/plain", "Open http://192.168.4.1/ for Elevox settings"); });
}

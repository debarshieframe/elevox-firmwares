#pragma once
#include <Arduino.h>

void apiBegin(uint32_t chipId);
void apiLoop();
void apiPumpNetwork(uint8_t passes);

// Skip sensing until the browser has reached /data (keeps SoftAP TCP responsive).
bool apiSensingAllowed();
void apiOnStationCount(uint8_t clients);

bool apiOtaBusy();
bool apiApUp();
const char* apiApSsid();

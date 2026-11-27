// v8.0.1-esp32: v8.0.1 (v7.3.2-revised hook classifier + v8.0.0 Wi-Fi reconnect) ported from ESP8266 to ESP32-WROOM-32U.
// Board: "ESP32 Dev Module", arduino-esp32 core 3.x, CPU 240 MHz. Lanyard hooks on GPIO12 (A) and GPIO14 (B).
// Experimental electrical classification; not proof of mechanical fastening.
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <HTTPUpdateServer.h>
#include <esp_mac.h>
#include <ArduinoOTA.h>
#include <EEPROM.h>

#include <DNSServer.h>
#include "config.h"
#include "alarm_logic.h"
#include "buckle_alarm_settings.h"
#include "wifi_settings.h"
#include "network_profiles.h"
#include "threshold_settings.h"
#include "hook_ranges.h"
#include "device_preferences.h"
#include "prediction_calibration.h"
#include "hook_case.h"
using namespace prediction_calibration;
const char* FIRMWARE_VERSION="v8.0.1-esp32";
DevicePreferences preferences;
PredictionCalibration calibration={};
CalibrationSession calibrationSession;
bool calibrationHandled=false,nameApplyPending=false;
uint32_t nameQueuedAt=0;
const char* calibrationSaveError="";

const char* sboxID = SBOX_DEVICE_ID;
char MDNS_NAME[32];
String apName;
DNSServer dnsServer;
NetworkStore netStore={};
NetworkRetry wifiRetry;
int activeNetwork=-1,queuedNetwork=-1;
bool wasStationConnected=false;
bool wifiApplyPending=false;
unsigned long wifiQueuedAt=0;

// Passwordless development firmware, including the existing update interfaces.
#define ENABLE_ARDUINO_OTA 1
// Pin map lives in config.h (override in config.local.h).
const int HOOK_A_PIN = HOOK_A_PIN_CFG, HOOK_B_PIN = HOOK_B_PIN_CFG;
static_assert(HOOK_A_PIN_CFG>=0 && HOOK_A_PIN_CFG<32 && HOOK_B_PIN_CFG>=0 && HOOK_B_PIN_CFG<32 && HOOK_A_PIN_CFG!=HOOK_B_PIN_CFG,"Hook pins must be two different GPIOs below 32");
static_assert(!(HOOK_A_PIN_CFG>=6 && HOOK_A_PIN_CFG<=11) && !(HOOK_B_PIN_CFG>=6 && HOOK_B_PIN_CFG<=11),"GPIO6-11 are the module flash pins");
#define PASSIVE_PIEZO 0

enum HookState {
  ST_FREE,
  ST_CONTACT,
  ST_HUMAN,
  ST_SHORT
};

WebServer server(80);
HTTPUpdateServer httpUpdater;

#include "hook_sensing.h"
#include "sensing_settings.h"
const unsigned long SENSE_PERIOD_MS = 50;
bool mutualValid=false;
HookFrameSampler hookSampler;
SensingMode sensingMode=LOW_BATCH;
uint32_t sensingRevision=0;
bool sensingFrameActive=false;
uint32_t sampleSequence=0,sampleStamp=0,frameStarted=0,frameDuration=0;
CapStat hookA={0,0,0,false,0}, hookB={0,0,0,false,0};
float emaA=-1, emaB=-1;
uint32_t dispA=0, dispB=0, mutualAB=MUTUAL_CEIL;
int32_t loadA=0, loadB=0, linkIdx=0;
bool bridged=false;
HookCaseTracker hookCase;

float battVoltage=0.0; int battPercent=0; unsigned long lastBatteryRead=0;
bool buckleState[3]={true,true,true}, lastReading[3]={true,true,true};
unsigned long debounceTime[3]={0,0,0};
const int DEBOUNCE_MS=50;

bool buckleAlarmEnabled=true;
AlarmMode curMode=ALARM_NONE;
uint8_t patIdx=0;
unsigned long patStamp=0, lastBuzzerToggle=0, buckleAlarmStart=0;
bool buzzerState=false, alarmActive=false, hookViolation=false;
unsigned long alarmStartTime=0;
const unsigned long ALARM_DURATION=10000;

const uint16_t P_DOUBLE[]={120,120,120,600};
const uint16_t P_LONG[]={700,300};
const uint16_t P_CHIRP[]={60,60};
const uint16_t P_TRIPLE[]={90,90,90,90,90,550};
const uint16_t P_SLOW[]={200,900};
const uint16_t P_SOS[]={120,120,120,120,120,300,350,120,350,120,350,300,120,120,120,120,120,800};
const uint16_t P_URGENT[]={70,70,70,70,70,400};
struct Pat { const uint16_t* d; uint8_t n; };
const Pat PATS[]={ {NULL,0},{P_DOUBLE,4},{P_LONG,2},{P_CHIRP,2},{P_TRIPLE,6},{P_SLOW,2},{P_SOS,18},{P_URGENT,6} };
const uint8_t NPATS=8;

HookRanges hookRanges=defaultHookRanges();
ThresholdState thresholdState;
uint32_t& thresholdA=thresholdState.a;
uint32_t& thresholdB=thresholdState.b;
uint8_t& hookAlarmEnabled=thresholdState.enabled;
bool guardFloat=false; // EEPROM compatibility only; mode selects guard polarity
uint16_t settleUs=3000, gapMs=5;
bool emaOn=true; uint8_t emaAlphaPct=20; // old_code always EMA-smoothed (alpha 0.2)
uint8_t patBuckle=0, patHook=1, patManual=2;
uint16_t freqBuckle=4000, freqHook=2200, freqManual=3000;
bool predictOn=true, buzzEnabled=true;
uint8_t buzzVol=100;
uint16_t mutShortMax=380, mutBridgeMax=1000;
uint16_t baseA=3870, baseB=3870; // old UI default idle-ish scale; recalibrate with CAPTURE BASELINE
uint16_t hookDelta=250;
uint8_t gain=1;

const uint32_t EE_MAGIC=0x5B0C0023; // Retain v6 settings; calibration is isolated per sensing mode.
void loadConfig(){
  EEPROM.begin(2048); // first 96 bytes retain the existing alarm settings
  uint32_t m; EEPROM.get(0,m);
  if(m!=EE_MAGIC) return;
  EEPROM.get(44,thresholdA); EEPROM.get(48,thresholdB);
  uint8_t enabled; EEPROM.get(52,enabled); hookAlarmEnabled=(enabled==1);
  uint32_t metadataMagic,checksum;EEPROM.get(84,metadataMagic);EEPROM.get(80,checksum);
  if(metadataMagic==0x54485236){
    ThresholdState saved;EEPROM.get(56,saved);
    if(saved.a<=100000 && saved.b<=100000 && saved.baseA<=100000 && saved.baseB<=100000 &&
       saved.enabled<=1 && saved.pending<=1 && saved.baseValid<=1 && checksum==thresholdChecksum(saved))thresholdState=saved;
  }
  uint8_t g; EEPROM.get(8,g); guardFloat=g;
  EEPROM.get(10,settleUs); EEPROM.get(12,gapMs);
  uint8_t e; EEPROM.get(14,e); emaOn=e;
  EEPROM.get(15,emaAlphaPct);
  EEPROM.get(16,patBuckle); EEPROM.get(17,patHook); EEPROM.get(18,patManual);
  EEPROM.get(20,freqBuckle); EEPROM.get(22,freqHook); EEPROM.get(24,freqManual);
  uint8_t p; EEPROM.get(26,p); predictOn=p;
  EEPROM.get(28,mutShortMax); EEPROM.get(30,mutBridgeMax);
  EEPROM.get(32,baseA); EEPROM.get(34,baseB);
  uint8_t b; EEPROM.get(36,b); buzzEnabled=b;
  EEPROM.get(37,buzzVol); EEPROM.get(38,hookDelta); EEPROM.get(40,gain);
  if(thresholdA>100000 || thresholdB>100000){ thresholdA=0; thresholdB=0; hookAlarmEnabled=false; }
  if(emaAlphaPct<1||emaAlphaPct>100) emaAlphaPct=20;
  if(patBuckle>=NPATS) patBuckle=0;
  if(patHook>=NPATS) patHook=1;
  if(patManual>=NPATS) patManual=2;
  if(buzzVol>100) buzzVol=100;
  if(gain<1||gain>10) gain=1;
  if(hookDelta<20||hookDelta>3000) hookDelta=250;
}
bool saveConfig(){
  EEPROM.put(0,EE_MAGIC);
  EEPROM.put(44,thresholdA); EEPROM.put(48,thresholdB); EEPROM.put(52,(uint8_t)hookAlarmEnabled);
  EEPROM.put(8,(uint8_t)guardFloat); EEPROM.put(10,settleUs); EEPROM.put(12,gapMs);
  EEPROM.put(14,(uint8_t)emaOn); EEPROM.put(15,emaAlphaPct);
  EEPROM.put(16,patBuckle); EEPROM.put(17,patHook); EEPROM.put(18,patManual);
  EEPROM.put(20,freqBuckle); EEPROM.put(22,freqHook); EEPROM.put(24,freqManual);
  EEPROM.put(26,(uint8_t)predictOn); EEPROM.put(28,mutShortMax); EEPROM.put(30,mutBridgeMax);
  EEPROM.put(32,baseA); EEPROM.put(34,baseB);
  EEPROM.put(36,(uint8_t)buzzEnabled); EEPROM.put(37,buzzVol);
  EEPROM.put(38,hookDelta); EEPROM.put(40,gain);
  EEPROM.put(56,thresholdState);EEPROM.put(80,thresholdChecksum(thresholdState));EEPROM.put(84,(uint32_t)0x54485236);
  return EEPROM.commit();
}

volatile bool otaBusy=false;

// ESP32 buzzer drive: LEDC for PWM, plain GPIO for full-on/off. 10-bit duty (0-1023) as on ESP8266.
uint32_t buzzPwmFreq=0; // 0 = pin is a plain GPIO output
void buzzerLevel(bool high){
  if(buzzPwmFreq){
#if ESP_ARDUINO_VERSION_MAJOR>=3
    ledcDetach(BUZZER_PIN);
#else
    ledcDetachPin(BUZZER_PIN);
#endif
    buzzPwmFreq=0; pinMode(BUZZER_PIN,OUTPUT);
  }
  digitalWrite(BUZZER_PIN,high?HIGH:LOW);
}
void buzzerPwm(uint32_t freq,uint32_t duty){
  if(buzzPwmFreq!=freq){
    if(buzzPwmFreq)buzzerLevel(false);
#if ESP_ARDUINO_VERSION_MAJOR>=3
    if(!ledcAttach(BUZZER_PIN,freq,10)){ buzzerLevel(true); return; }
#else
    ledcSetup(0,freq,10); ledcAttachPin(BUZZER_PIN,0);
#endif
    buzzPwmFreq=freq;
  }
#if ESP_ARDUINO_VERSION_MAJOR>=3
  ledcWrite(BUZZER_PIN,duty);
#else
  ledcWrite(0,duty);
#endif
}
void buzzOn(uint16_t f){
  (void)f; // Active buzzers do not use the passive-piezo frequency parameter.
  if(!buzzEnabled||buzzVol==0){ buzzerState=false; return; }
#if PASSIVE_PIEZO
  buzzerPwm(f,(uint32_t)(buzzVol*5.11));
#else
  if(buzzVol>=100) buzzerLevel(true);
  else buzzerPwm(20000,(uint32_t)(buzzVol*10.23));
#endif
  buzzerState=true;
}
void buzzOff(){
  buzzerLevel(false);
  buzzerState=false;
}
uint8_t patFor(AlarmMode m){ return m==ALARM_BUCKLE?patBuckle:m==ALARM_HOOK?patHook:patManual; }
uint16_t freqFor(AlarmMode m){ return m==ALARM_BUCKLE?freqBuckle:m==ALARM_HOOK?freqHook:freqManual; }

HookState rawState=ST_FREE;
HookState stableState=ST_FREE;
uint8_t hist[7]={0,0,0,0,0,0,0}, histI=0;
const char* stName(HookState s){ return s==ST_SHORT?"STRONG LINK":s==ST_HUMAN?"WEAK LINK":s==ST_CONTACT?"CONTACT":"FREE"; }
uint8_t hkA=0, hkB=0;
const char* hkName(uint8_t h){
  if(validCalibration(calibration))return h==3?"UNCERTAIN":h==1?(calibration.mode==1?"HAND-LIKE":"METAL-LIKE"):"BASELINE";
  return h==2?"BELOW BASE":h==1?"ABOVE BASE":"NEAR BASE";
}
bool predictionValid(){return mutualValid && hookA.valid && hookB.valid && hkA!=3 && hkB!=3;}
const char* predictionName(){return !predictOn?"OFF":predictionValid()?stName(stableState):"UNKNOWN";}

HookState classify(){
  if(!mutualValid || !hookA.valid || !hookB.valid) return ST_FREE;
  if(mutualAB<mutShortMax) return ST_SHORT;
  if(mutualAB<mutBridgeMax) return ST_HUMAN;
  if((hkA&&hkA!=3)||(hkB&&hkB!=3)) return ST_CONTACT;
  return ST_FREE;
}
void updateState(){
  bool calibrated=validCalibration(calibration);
  uint32_t referenceBaseA=calibrated?calibration.baselineA:baseA;
  uint32_t referenceBaseB=calibrated?calibration.baselineB:baseB;
  loadA=((int32_t)dispA-(int32_t)referenceBaseA)*gain;
  loadB=((int32_t)dispB-(int32_t)referenceBaseB)*gain;
  int32_t dA=(int32_t)dispA-(int32_t)referenceBaseA,dB=(int32_t)dispB-(int32_t)referenceBaseB;
  if(calibrated){
    HookMatch a=calibratedHook(dispA,calibration.baselineA,calibration.deltaA,calibration.directionA);
    HookMatch b=calibratedHook(dispB,calibration.baselineB,calibration.deltaB,calibration.directionB);
    hkA=a==REFERENCE?1:a==BASELINE?0:3;hkB=b==REFERENCE?1:b==BASELINE?0:3;
  }else{
    hkA=dA<-(int32_t)hookDelta?2:dA>(int32_t)hookDelta?1:0;
    hkB=dB<-(int32_t)hookDelta?2:dB>(int32_t)hookDelta?1:0;
  }
  rawState=classify();
  if(!predictionValid()){
    memset(hist,0,sizeof(hist)); stableState=ST_FREE; return;
  }
  hist[histI]=(uint8_t)rawState; histI=(histI+1)%7;
  uint8_t c[4]={0,0,0,0};
  for(int i=0;i<7;i++) c[hist[i]]++;
  if(c[ST_SHORT]>=2) stableState=ST_SHORT;
  else if(c[ST_HUMAN]>=2) stableState=ST_HUMAN;
  else if(c[ST_CONTACT]>=3) stableState=ST_CONTACT;
  else stableState=ST_FREE;
}

void updateBattery(){
#if BATT_PIN>=0
  uint32_t mv=0; for(int i=0;i<16;i++)mv+=analogReadMilliVolts(BATT_PIN);
  battVoltage=(mv/16.0f/1000.0f)*BATT_DIVIDER*BATT_CAL;
#else
  battVoltage=0;
#endif
  if(battVoltage>=4.2)battPercent=100; else if(battVoltage<=3.2)battPercent=0;
  else battPercent=(int)(((battVoltage-3.2)/(4.2-3.2))*100.0);
}
bool updateBuckles(){
  int pins[3]={BUCKLE1_PIN,BUCKLE2_PIN,BUCKLE3_PIN};unsigned long now=millis();bool anyOpen=false;
  for(int i=0;i<3;i++){bool rd=digitalRead(pins[i]);
    if(rd!=lastReading[i])debounceTime[i]=now;
    if((now-debounceTime[i])>DEBOUNCE_MS){if(rd!=buckleState[i])buckleState[i]=rd;}
    lastReading[i]=rd; if(buckleState[i])anyOpen=true;}
  return anyOpen;
}
const char* modeName(AlarmMode m){return m==ALARM_SENSOR?"SENSOR":m==ALARM_BUCKLE?"BUCKLE":m==ALARM_HOOK?"HOOK":m==ALARM_MANUAL?"MANUAL":"NONE";}

#include "device_dashboard.h"

void pump(){
#if ENABLE_ARDUINO_OTA
  ArduinoOTA.handle();
#endif
  dnsServer.processNextRequest(); server.handleClient(); yield();
}

// Serve exactly the same self-contained dashboard on both network interfaces.
void showSettingsPage(){
  server.sendHeader("Cache-Control","no-store");
  server.send_P(200,"text/html",INDEX_HTML);
}
String jsonString(const char* text){
  String result="\"";
  for(const unsigned char* p=(const unsigned char*)text;*p;p++){
    if(*p=='"'||*p=='\\'){ result+='\\'; result+=(char)*p; }
    else if(*p<32){ char escape[7]; snprintf(escape,sizeof(escape),"\\u%04x",*p); result+=escape; }
    else result+=(char)*p;
  }
  return result+"\"";
}
#include "network_runtime.h"
bool parseThresholdArg(const char* name, uint32_t& value){
  if(!server.hasArg(name)) return false;
  String raw=server.arg(name);
  if(raw.length()==0 || raw.length()>6) return false;
  for(unsigned i=0;i<raw.length();i++) if(raw[i]<'0'||raw[i]>'9') return false;
  value=(uint32_t)raw.toInt(); return value<=100000;
}

#include "tuning_transaction.h"
#include "hook_ranges_runtime.h"
#include "device_runtime.h"
#include "buckle_alarm_runtime.h"

void setupEndpoints(){
  server.on("/hook-ranges",HTTP_POST,saveHookRangeRequest);
  server.on("/buckle-alarm",HTTP_POST,setBuckleAlarm);
  server.on("/sensing",HTTP_POST,saveSensingSelection);
  server.on("/device",HTTP_POST,saveDevicePreferences);
  server.on("/calibration",HTTP_POST,handleCalibration);
  server.on("/diagnostics",HTTP_GET,showDiagnostics);
  // Relearn the free baseline used for BODY. Keep both hooks free for 5 s after this.
  server.on("/case-baseline",HTTP_POST,[](){hookCase.relearnBaseline();server.sendHeader("Cache-Control","no-store");server.send(200,"application/json","{\"relearning\":true}");});
  server.on("/connect", showSettingsPage);
  server.on("/wifi", HTTP_GET, showWifiStatus);
  server.on("/wifi", HTTP_POST, saveRouterWifi);
  // Manual-open portal: successful OS probes stop recurring captive-browser popups.
  server.on("/generate_204", [](){server.send(204,"text/plain","");});
  server.on("/gen_204", [](){server.send(204,"text/plain","");});
  server.on("/hotspot-detect.html", [](){server.send(200,"text/html","<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>");});
  server.on("/library/test/success.html", [](){server.send(200,"text/html","<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>");});
  server.on("/connecttest.txt", [](){server.send(200,"text/plain","Microsoft Connect Test");});
  server.on("/ncsi.txt", [](){server.send(200,"text/plain","Microsoft NCSI");});
  server.on("/favicon.ico", [](){server.send(204,"text/plain","");});
  server.onNotFound([](){server.send(404,"text/plain","Open http://192.168.4.1/ for SBox settings");});
  server.on("/thresholds", HTTP_POST, [](){server.send(409,"text/plain","This firmware uses /hook-ranges; update the website");});
  server.on("/", showSettingsPage);

  server.on("/config", [](){
    TuningSnapshot previous=captureTuning();
    bool ch=false;
    if(server.hasArg("thresh")){ server.send(409,"text/plain","Hook limits are managed by the Elevox website"); return; }
    if(server.hasArg("guard")){ server.send(409,"text/plain","Use the sensing mode selector"); return; }
    if(server.hasArg("settle")){ settleUs=constrain(server.arg("settle").toInt(),0,20000); ch=true; }
    if(server.hasArg("gap")){ gapMs=constrain(server.arg("gap").toInt(),0,200); ch=true; }
    if(server.hasArg("ema")){ emaOn=server.arg("ema").toInt()!=0; emaA=-1; emaB=-1; ch=true; }
    if(server.hasArg("alpha")){ emaAlphaPct=constrain(server.arg("alpha").toInt(),1,100); ch=true; }
    if(server.hasArg("predict")){ predictOn=server.arg("predict").toInt()!=0; ch=true; }
    if(server.hasArg("msh")){ mutShortMax=constrain(server.arg("msh").toInt(),1,11999); ch=true; }
    if(server.hasArg("mbr")){ mutBridgeMax=constrain(server.arg("mbr").toInt(),1,12000); ch=true; }
    if(server.hasArg("pb")){ patBuckle=constrain(server.arg("pb").toInt(),0,NPATS-1); ch=true; }
    if(server.hasArg("ph")){ patHook=constrain(server.arg("ph").toInt(),0,NPATS-1); ch=true; }
    if(server.hasArg("pm")){ patManual=constrain(server.arg("pm").toInt(),0,NPATS-1); ch=true; }
    if(server.hasArg("baseA")){ baseA=constrain(server.arg("baseA").toInt(),1,39999); ch=true; }
    if(server.hasArg("baseB")){ baseB=constrain(server.arg("baseB").toInt(),1,39999); ch=true; }
    if(server.hasArg("buzz")){ buzzEnabled=server.arg("buzz").toInt()!=0; ch=true; }
    if(server.hasArg("vol")){ buzzVol=constrain(server.arg("vol").toInt(),0,100); ch=true; }
    if(server.hasArg("gain")){ gain=constrain(server.arg("gain").toInt(),1,10); ch=true; }
    if(server.hasArg("hd")){ hookDelta=constrain(server.arg("hd").toInt(),20,3000); ch=true; }
    if(ch && !commitTuning(previous)){ server.send(500,"text/plain","Configuration could not be persisted; previous settings retained"); return; }
    if(ch && (!buzzEnabled || buzzVol==0))buzzOff();
    if(ch && !predictOn){memset(hist,0,sizeof(hist));stableState=rawState=ST_FREE;}
    server.send(200,"text/plain","ok");
  });

  server.on("/trigger", [](){
    if(!alarmActive){ alarmActive=true; alarmStartTime=millis(); }
    server.send(200,"text/plain","ACK");
  });

  server.on("/data", [](){
    if(!sampleSequence || (uint32_t)(millis()-sampleStamp)>3000 || sensingMode!=LOW_BATCH) hookCase.reset();
    bool up=(WiFi.status()==WL_CONNECTED);
    char sip[20]; if(up) strncpy(sip,WiFi.localIP().toString().c_str(),sizeof(sip)); else strcpy(sip,"-");
    sip[sizeof(sip)-1]=0;
    char aip[20]; strncpy(aip,WiFi.softAPIP().toString().c_str(),sizeof(aip)); aip[sizeof(aip)-1]=0;
    char ranges[240];rangeJson(ranges,sizeof(ranges),hookRanges);
    static char buf[3000];
    snprintf(buf,sizeof(buf),
      "{%s,\"hook_case\":\"%s\",\"hook_case_label\":\"%s\",\"hook_case_id\":%u,\"hook_case_anchored\":%s,\"hook_case_frame\":\"%s\",\"case_base_ready\":%s,\"case_base_a\":%d,\"case_base_b\":%d,\"hook_raw_a\":%d,\"hook_raw_b\":%d,\"sensing_mode\":%u,\"sensing_name\":\"%s\",\"sensing_revision\":%u,\"device_name\":\"%s\",\"light_mode\":%s,\"sample_seq\":%u,\"sample_uptime_ms\":%u,\"sample_age_ms\":%u,\"uptime_ms\":%u,"
      "\"prediction_calibrated\":%s,\"calibration_mode\":\"%s\",\"calibration_capture_mode\":\"%s\",\"calibration_running\":%s,\"calibration_step\":%u,\"calibration_completed\":%u,\"calibration_remaining_ms\":%u,\"calibration_error\":\"%s\","
      "\"threshold_edit_revision\":%u,\"threshold_edit_pending\":%s,\"threshold_base_a\":%u,\"threshold_base_b\":%u,\"threshold_base_valid\":%s,"
      "\"protocol\":\"elevox-v5/1\",\"firmware\":\"v8.0.1-esp32\",\"mutual_valid\":%s,\"a_timeouts\":%u,\"b_timeouts\":%u,\"id\":\"%s\",\"guard\":\"%s\",\"raw1\":%d,\"raw2\":%d,\"a_p2p\":%u,\"b_p2p\":%u,"
      "\"loadA\":%d,\"loadB\":%d,\"link\":%d,\"hkA\":%u,\"hkB\":%u,\"hkAn\":\"%s\",\"hkBn\":\"%s\","
      "\"batt_pct\":%d,\"batt_v\":%.2f,\"b1\":%s,\"b2\":%s,\"b3\":%s,"
      "\"threshold_a\":%u,\"threshold_b\":%u,\"hook_alarm_enabled\":%s,\"buckle_alarm_enabled\":%s,\"hook_a_valid\":%s,\"hook_b_valid\":%s,\"hookviol\":%s,\"mutual\":%u,\"state\":\"%s\","
      "\"ema\":%s,\"alpha\":%u,\"predict\":%s,\"msh\":%u,\"mbr\":%u,\"hd\":%u,\"gain\":%u,"
      "\"baseA\":%u,\"baseB\":%u,\"pb\":%u,\"ph\":%u,\"pm\":%u,"
      "\"buzz\":%s,\"vol\":%u,\"passive\":%s,"
      "\"alarm\":%s,\"mode\":\"%s\",\"sta_up\":%s,\"sta_ip\":\"%s\",\"ap_ip\":\"%s\","
      "\"rssi\":%d,\"heap\":%u,\"host\":\"%s.local\"}",
      ranges,hookCaseCode(hookCase.shown()),hookCaseLabel(hookCase.shown()),(unsigned)hookCase.shown(),hookCase.anchored()?"true":"false",hookCaseCode(hookCase.lastFrame()),hookCase.baselineReady()?"true":"false",(int)hookCase.baselineA(),(int)hookCase.baselineB(),
      hookA.valid?(int)hookA.mean:-1,hookB.valid?(int)hookB.mean:-1,
      (unsigned)sensingMode,sensingModeName(sensingMode),(unsigned)sensingRevision,preferences.name,preferences.light?"true":"false",(unsigned)sampleSequence,(unsigned)sampleStamp,(unsigned)(sampleSequence?(uint32_t)(millis()-sampleStamp):UINT32_MAX),(unsigned)millis(),
      validCalibration(calibration)?"true":"false",validCalibration(calibration)?(calibration.mode==1?"hand":"metal"):"none",
      calibrationSession.mode()==1?"hand":calibrationSession.mode()==2?"metal":"none",calibrationSession.running()?"true":"false",(unsigned)calibrationSession.step(),(unsigned)calibrationSession.completedSteps(),(unsigned)calibrationSession.remainingMs(millis()),
      calibrationSaveError[0]?calibrationSaveError:calibrationSession.error(),
      (unsigned)thresholdState.revision,thresholdState.pending?"true":"false",(unsigned)thresholdState.baseA,(unsigned)thresholdState.baseB,thresholdState.baseValid?"true":"false",
      mutualValid?"true":"false",(unsigned)hookA.timeouts,(unsigned)hookB.timeouts,
      sboxID, sensingMode==V6_HIGH?"HIGH":"LOW",
      hookA.valid?(int)dispA:-1,hookB.valid?(int)dispB:-1,(unsigned)hookA.p2p,(unsigned)hookB.p2p,
      (int)loadA,(int)loadB,(int)linkIdx,(unsigned)hkA,(unsigned)hkB,hkName(hkA),hkName(hkB),
      battPercent,battVoltage,
      (!buckleState[0])?"true":"false",(!buckleState[1])?"true":"false",(!buckleState[2])?"true":"false",
      (unsigned)thresholdA,(unsigned)thresholdB,hookAlarmEnabled?"true":"false",buckleAlarmEnabled?"true":"false",hookA.valid?"true":"false",hookB.valid?"true":"false", hookViolation?"true":"false",(unsigned)mutualAB, predictionName(),
      emaOn?"true":"false",(unsigned)emaAlphaPct,predictOn?"true":"false",
      (unsigned)mutShortMax,(unsigned)mutBridgeMax,(unsigned)hookDelta,(unsigned)gain,
      (unsigned)baseA,(unsigned)baseB,(unsigned)patBuckle,(unsigned)patHook,(unsigned)patManual,
      buzzEnabled?"true":"false",(unsigned)buzzVol, PASSIVE_PIEZO?"true":"false",
      curMode!=ALARM_NONE?"true":"false", modeName(curMode), up?"true":"false", sip, aip,
      up?WiFi.RSSI():0, (unsigned)ESP.getFreeHeap(), MDNS_NAME);
    server.sendHeader("Cache-Control","no-store");
    server.send(200,"application/json",buf);
  });
}

void setup(){
  Serial.begin(115200);
  int bucklePins[]={BUCKLE1_PIN,BUCKLE2_PIN,BUCKLE3_PIN};
  for(int i=0;i<3;i++){
    pinMode(bucklePins[i],INPUT_PULLUP); // all ESP32 GPIO below 34 have internal pull-ups
    buckleState[i]=lastReading[i]=digitalRead(bucklePins[i]);
  }
  pinMode(LED_PIN,OUTPUT); pinMode(BUZZER_PIN,OUTPUT);
  digitalWrite(LED_PIN,LED_ACTIVE_HIGH?LOW:HIGH); digitalWrite(BUZZER_PIN,LOW);
  hookPinsInit(HOOK_A_PIN,HOOK_B_PIN);
#if BATT_PIN>=0
  analogSetPinAttenuation(BATT_PIN,ADC_11db);
#endif
  loadConfig();
  hookRanges=loadHookRanges(EEPROM);
  hookAlarmEnabled=true;
  buckleAlarmEnabled=loadBuckleAlarm(EEPROM);
  loadRouterWifi();
  WiFi.persistent(false);
  // Same 24-bit ID the ESP8266 used: last three bytes of the station MAC.
  uint8_t mac[6]={0};esp_read_mac(mac,ESP_MAC_WIFI_STA);
  uint32_t chipId=((uint32_t)mac[3]<<16)|((uint32_t)mac[4]<<8)|mac[5];
  snprintf(MDNS_NAME,sizeof(MDNS_NAME),"sbox-%06x",(unsigned)chipId);
  apName=String("SBox-")+String(chipId,HEX);
  loadDevicePreferences();
  sensingMode=static_cast<SensingMode>(loadSensingMode(EEPROM));
  loadSensingCalibration();
  WiFi.mode(WIFI_AP); // Keep station scans off while the hotspot starts.
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(true,false); // Disable STA; preserve AP and credentials until a requested attempt.
  startHotspot();
  // Try the saved default shortly after boot, including while hotspot clients are connected.
  wifiRetry.stamp=millis();wifiRetry.waitMs=HotspotPolicy::STARTUP_QUIET_MS;
  // Do not wait for a router: hotspot and local alarms must work immediately.
  httpUpdater.setup(&server,"/update");
  setupEndpoints();
  server.begin();
#if ENABLE_ARDUINO_OTA
  ArduinoOTA.setHostname(MDNS_NAME);

  ArduinoOTA.onStart([](){ otaBusy=true; buzzOff(); digitalWrite(LED_PIN,LED_ACTIVE_HIGH?HIGH:LOW); });
  ArduinoOTA.onEnd([](){ otaBusy=false; });
  ArduinoOTA.onError([](ota_error_t e){ (void)e; otaBusy=false; });
  ArduinoOTA.begin();
  MDNS.addService("http","tcp",80);
#else
  if(MDNS.begin(MDNS_NAME)) MDNS.addService("http","tcp",80);
#endif
}

// Commit the whole A/B frame together; HTTP never observes half-updated readings.
void advanceSensing(uint32_t now){
  if(!sensingFrameActive){
    if(sampleSequence && (uint32_t)(now-frameStarted)<SENSE_PERIOD_MS)return;
    frameStarted=now;hookSampler.begin(HOOK_A_PIN,HOOK_B_PIN,sensingMode);sensingFrameActive=true;
  }
  if(hookSampler.step()){
    hookA=hookSampler.resultA();hookB=hookSampler.resultB();
    // Link Index is a measurement, independent of whether prediction is enabled.
    mutualAB=readMutual(HOOK_A_PIN,HOOK_B_PIN,mutualValid);
    bridged=mutualValid && mutualAB<MUTUAL_CEIL;
    linkIdx=mutualValid&&mutualAB?1000000UL/mutualAB:0;
    if(emaOn){
      emaA=smoothHook(emaA,hookA.valid?(int32_t)hookA.mean:-1,emaAlphaPct);
      emaB=smoothHook(emaB,hookB.valid?(int32_t)hookB.mean:-1,emaAlphaPct);
      dispA=hookA.valid?(uint32_t)emaA:0;dispB=hookB.valid?(uint32_t)emaB:0;
    }else{emaA=emaB=-1;dispA=hookA.mean;dispB=hookB.mean;}
    // Classifier thresholds were fitted to the recorded (smoothed) readings.
    hookCase.update(hookA.valid,hookB.valid,hookA.valid?(int32_t)dispA:-1,hookB.valid?(int32_t)dispB:-1,millis(),sensingMode==LOW_BATCH);
    if(predictOn)updateState();
    hookViolation=bothHooksInRanges(hookA.valid?(int32_t)hookA.mean:-1,hookB.valid?(int32_t)hookB.mean:-1,hookRanges);
    sampleSequence++;if(!sampleSequence)sampleSequence=1;
    sampleStamp=millis();frameDuration=sampleStamp-frameStarted;
    calibrationSession.observe(sampleStamp,hookA.mean,hookB.mean,hookA.valid,hookB.valid);
    sensingFrameActive=false;
    static uint32_t lastLog=0;
    if((uint32_t)(sampleStamp-lastLog)>=5000){
      lastLog=sampleStamp;
      Serial.printf("[STREAM] sample=%u frame=%ums A=%d B=%d case=%s heap=%u\n",(unsigned)sampleSequence,(unsigned)frameDuration,hookA.valid?(int)dispA:-1,hookB.valid?(int)dispB:-1,hookCaseCode(hookCase.shown()),(unsigned)ESP.getFreeHeap());
    }
  }
}

void loop(){
#if ENABLE_ARDUINO_OTA
  if(otaBusy){ ArduinoOTA.handle(); yield(); return; }
#endif
  pump();
  serviceWifi();
  unsigned long now=millis();

  serviceDeviceSettings();
  advanceSensing(now);
  serviceCalibration();

  now=millis(); // pump() may have accepted a manual trigger during sensing.
  if(now-lastBatteryRead>2000){ lastBatteryRead=now; updateBattery(); }
  bool anyOpen=updateBuckles();
  if(alarmActive && pulseExpired(now,alarmStartTime)) alarmActive=false;

  AlarmMode want=selectAlarmMode(anyOpen,buckleAlarmEnabled,hookA.valid&&hookB.valid,hookViolation,alarmActive);
  if(want!=curMode){
    curMode=want; patIdx=0; patStamp=now; lastBuzzerToggle=now; buckleAlarmStart=now;
    if(want==ALARM_NONE) buzzOff(); else buzzOn(freqFor(want));
  }
  if(curMode!=ALARM_NONE){
    uint8_t pi=patFor(curMode);
    if(pi==0){
      unsigned long el=now-buckleAlarmStart;
      long iv=constrain(map(el,0,10000,600,40),40,600);
      if(now-lastBuzzerToggle>=(unsigned long)iv){ lastBuzzerToggle=now; if(buzzerState)buzzOff(); else buzzOn(freqFor(curMode)); }
    } else {
      const Pat& p=PATS[pi];
      if(now-patStamp>=p.d[patIdx]){ patStamp=now; patIdx=(patIdx+1)%p.n; if(patIdx%2==0) buzzOn(freqFor(curMode)); else buzzOff(); }
    }
  }
  bool ledOn=curMode!=ALARM_NONE;
  digitalWrite(LED_PIN, ledOn==(bool)LED_ACTIVE_HIGH ? HIGH : LOW);

  serviceWifi();
}

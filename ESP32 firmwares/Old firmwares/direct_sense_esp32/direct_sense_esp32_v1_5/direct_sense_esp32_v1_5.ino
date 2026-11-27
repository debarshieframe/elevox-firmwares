// direct-esp32 v1.5: bench firmware for the lanyard inputs wired straight to ESP32 GPIO pins. No multiplexer.
// Target: ESP32-WROOM-32U (classic ESP32, external antenna). Arduino IDE board: "ESP32 Dev Module", 240 MHz.
// Replaces mux-test v1.9 (ESP8266 + 4051). The select lines, the channel lock and the A0/ADC mode are gone.
//
// v1.5 (13 Oct 2026 bench run fixes):
//  - Page link: the stock WebServer serves one socket at a time and waits up to 5 s for an idle socket to send its
//    request. Browsers open spare sockets, so one idle socket stalled every /data poll (page: "connection lost",
//    Wi-Fi still associated). FastWebServer below drops an idle socket after 300 ms, or at once when another
//    connection is waiting. The page now reports "connection lost" only after 3 failed polls in a row.
//  - HELD LOW removed. v1.4 held every idle input at 0 V. Two hooks on the same metal (or in one hand) then pulled each
//    other LOW through 22k + 47k (+ skin), so both read the timeout. Now, before every sample, ALL inputs are emptied
//    together and ALL are released together; only the selected one is timed. No input is ever a path to GND while
//    another is measured, so shared metal and hand read as ordinary rise times. The idle-input option is gone.
//    A reading at the timeout is shown as its number like any other (no HELD LOW tag).
//  - Battery voltage: GPIO34 (ADC1) through a 100k/100k divider. Shown in the page header, logged, in the CSV.
//  - Lanyard sampling rates that take fewer than 4 points per 20 ms mains cycle (25, 50, 100/s) are refused: at 50/s
//    every sample lands at the same mains phase and the hum shows as a slow 0.2 to 0.5 Hz swing (seen in the 13 Oct data).
//
// v1.4 (load reduction):
//  - Lanyard SAMPLING RATE is now set directly in samples/s per input (25-1600, default 400; v1.3 ran 800).
//    The frame is "samples per frame" at that rate (default 16 at 400/s = 40 ms, two 50 Hz cycles).
//    The old "frame time" setting is gone; frame time = samples / rate.
//  - Motion SAMPLING RATE is adjustable: 50, 100 or 200 samples/s (default 200). The MPU6050 low-pass follows it.
//    The FIFO is read every 50 ms instead of every 10 ms.
//  - Page POLLING RATE is adjustable (50 ms to 2 s, default 200 ms = 5 per second; v1.3 polled every 50 ms).
//    The setting lives on the device, so a reloaded page keeps it.
//  - loop() sleeps 1 ms per pass when nothing is due, so the sensing core is idle between samples instead of
//    spinning. Samples that came due during the sleep are taken in a short batch on wake.
//  - CPU load per core, the share spent on lanyard sampling, and RAM use are shown in small text in the header.
//    CPU load is measured from idle-task time (FreeRTOS idle hooks). It is an estimate, not a profiler.
//
// Circuit, one per input (all values are in the handoff note):
//
//            3V3
//             |
//          [470k]                        pull-up, same value on every input
//             |
//   GPIO -----+-----[ ID resistor ]----- hook wire
//             |
//          [200 pF]                      C0G / NP0
//             |
//            GND (board)
//
//   ID resistor: CH0 4.7k, CH1 10k, CH2 22k, CH3 47k.
//
// Three measurement modes. The value is always a time in CPU cycles (240 per microsecond):
//  RISE external (default): pin driven LOW (empties the 200 pF), then released. Count cycles until the 470k
//    pull-up lifts it to HIGH. More capacitance on the hook = longer. A metal path from the hook back to board
//    GND holds the pin LOW: the sample stops at the timeout and is counted as "at ceiling".
//  RISE internal: same, but with the ESP32's own pull-up (about 45k, differs pin to pin). Works with no 470k fitted.
//  FALL: pin driven HIGH for 50 us, then released. Count cycles until it reads LOW. A free hook never falls
//    (the 470k holds it HIGH) and stops at the timeout. With a metal return path the pin falls through the ID
//    resistor, so the time is about 0.8 x R x C and every ID resistor gives its own value.
// Channel equalising (v1.1, RISE modes only): CAPTURE BASELINE (all hooks free) also sets one gain per channel so that every
//  channel then reads the same value (the mean of the free readings), whatever its ID resistor, pull-up tolerance or pin.
//  The gain is a plain multiplier, so the percent change from baseline is unchanged. CLEAR BASELINE, or changing mode,
//  timeout, idle option, samples, sampling rate or filter, returns to raw readings. FALL is never scaled: there the
//  difference between channels is the ID resistor, which is the thing being measured.
// Interrupts are off on the sensing core for one sample only (at most the timeout). Wi-Fi runs on the other core.
// Samples rotate ch0..chN. Frame value = median (default) or mean, float; optional EMA. Only OTA (Arduino OTA + /update) is kept.
// Motion (v1.3): MPU6050 on I2C (SDA GPIO21, SCL GPIO22, address 0x68), accelerometer only, +/-16 g, read through the
//  sensor's FIFO, so no sample is lost while the lanyard timing or the web server is busy. Detects:
//  FREE FALL (|a| near 0 g), IMPACT (|a| spike), FALL (free fall followed by an impact, or a long free fall on its own;
//  latched until CLEAR FALL ALERT), RAPID CHANGE (the acceleration vector changes faster than a limit, in g/s) and
//  RASH MOVEMENT (dynamic acceleration, gravity removed, above a limit for a set time). All limits are bench starting
//  points, set on the page.
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPUpdateServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <Wire.h>
#include <stdarg.h>
#include "soc/gpio_reg.h"
#include "esp_system.h"
#include "esp_freertos_hooks.h"

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "This sketch is for the classic ESP32 (ESP32-WROOM-32U / 32E / 32D). Select board: ESP32 Dev Module."
#endif

// ---- types first (Arduino IDE writes its function prototypes above the first function) ----
enum Mode : uint8_t { MODE_FALL=0, MODE_RISE_EXT=1, MODE_RISE_INT=2 };
struct Settings {
  uint8_t mode=MODE_RISE_EXT, samples=16; bool median=true, emaOn=false;
  uint16_t sampleHz=400;  // lanyard samples per second, per input
  uint16_t pollMs=200;    // how often the page asks for /data
  uint8_t alphaPct=20, bandPct=3; uint16_t ceilUs=300;
  uint16_t contactPct=10; // RISE: change from baseline that counts as contact. Calculated starting point, not measured.
};
struct Event { uint32_t id, ms; char text[112]; };
const uint8_t MAX_SAMPLES=64;
struct Channel {
  uint32_t buf[MAX_SAMPLES]; uint8_t count=0, sat=0;
  bool valid=false, atCeiling=false; float frameValue=0, raw=0, value=0, ema=-1; uint32_t p2p=0; uint8_t timeouts=0, n=0;
  uint32_t seq=0; unsigned long lastFlip=0;
  // accumulated since the last /data request, so the page sees every frame
  uint32_t aggFrames=0, aggSamples=0, aggTimeouts=0; float aggMin=0, aggMax=0; double aggSum=0;
};
struct PinIo { volatile uint32_t *in, *outSet, *outClr, *enSet, *enClr; uint32_t mask; uint8_t bank; };
// Motion (MPU6050). Limits are bench starting points, not validated against real falls.
enum MotionState : uint8_t { MS_NO_SENSOR=0, MS_STILL, MS_ACTIVE, MS_RAPID, MS_RASH, MS_IMPACT, MS_FREE_FALL, MS_FALL };
struct MotionCfg {
  uint16_t ffMilliG=400;    // free fall: |a| below this (milli-g) ...
  uint16_t ffMs=300;        // ... for at least this long (300 ms = about 44 cm of drop). Twice this on its own = FALL
  uint16_t impactDeciG=30;  // impact: |a| above this (tenths of g)
  uint16_t jerkGps=50;      // rapid change: acceleration vector changing faster than this (g per second)
  uint16_t rashCentiG=50;   // rash: dynamic acceleration (gravity removed) above this rms (hundredths of g) ...
  uint16_t rashMs=2000;     // ... for at least this long
  uint16_t imuHz=200;       // accelerometer samples per second: 50, 100 or 200
};
struct ImuData {
  bool present=false; uint8_t who=0; uint32_t lastInitTry=0, lastRead=0, lastData=0, lastOvfLog=0;
  uint32_t overflows=0, rateCount=0, rate=0; bool backlog=false;
  bool first=true; float px=0, py=0, pz=0, gx=0, gy=0, gz=0, msq=0;   // previous sample, gravity estimate, mean square
  float ax=0, ay=0, az=0, mag=0, rms=0;                               // latest values
  uint32_t ffRun=0, ffEndMs=0, lastFfMs=0; bool inFf=false;           // free fall
  bool impactOpen=false; float impactPeak=0; uint32_t impactAt=0; bool impactIsFall=false;
  uint32_t rapidAt=0, rapidLogAt=0, rapidSinceLog=0; float rapidPeak=0;
  uint32_t rashSince=0; bool rash=false;
  bool fallLatched=false; uint32_t fallAt=0, fallFfMs=0; float fallPeak=0;
  uint32_t nFreeFall=0, nImpact=0, nFall=0, nRapid=0, nRash=0;
  uint32_t aggN=0; float aggMin=0, aggMax=0, aggJerk=0;             // since the last /data request
};

// ---- pins: one GPIO per lanyard input ----
// Usable (output-capable, not a boot strap, not flash): 4, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33.
// Do not use 34, 35, 36, 39 (input only), 6-11 (flash), 0, 2, 5, 12, 15 (boot straps), 1, 3 (USB serial).
// To add inputs, append pins here (for example 27, 14, 13, 4). Up to 8; the page follows the count.
const uint8_t LANYARD_PINS[]={32,33,25,26};
const uint8_t CHANNELS=sizeof(LANYARD_PINS)/sizeof(LANYARD_PINS[0]);
static_assert(CHANNELS>=1&&CHANNELS<=8,"1 to 8 lanyard inputs");

const char* FIRMWARE_VERSION="direct-esp32-v1.5";
const int CHARGE_US=50;            // FALL: time the pin is held HIGH before release
const int DISCHARGE_US=50;         // RISE: all inputs driven LOW together for this long before each sample
const uint16_t CEIL_DEFAULT_US[3]={100,300,200}; // FALL, RISE external, RISE internal
const uint32_t MAX_TOTAL_SPS=6400; // all inputs together; above this the sensing core has no time left
const uint8_t MAX_BATCH=16;        // samples taken back to back after a sleep before the loop serves the rest
const uint32_t RESYNC_US=20000;    // further behind than this (long web request): skip ahead instead of bursting
// Constants the page uses to turn a FALL time into an estimated return-path resistance: R = t / (C x k).
// k = 0.80 assumes the pin reads LOW at about 45% of 3.3 V. Calibrate on the bench (see handoff), then edit here.
const uint16_t NODE_PF=225;        // 200 pF plus about 25 pF of pin and wiring
const uint16_t FALL_K_PCT=80;
// MPU6050 wiring and fixed settings
const int IMU_SDA=21, IMU_SCL=22;
const uint8_t IMU_ADDR=0x68;           // AD0 to GND (0x69 if AD0 is tied to 3V3)
const uint32_t IMU_READ_MS=50;         // FIFO read interval (FIFO holds 170 samples, 850 ms at 200/s)
const float IMU_LSB_PER_G=2048.0f;     // +/-16 g range
const uint32_t FALL_WINDOW_MS=1500;    // an impact up to this long after a free fall makes it a FALL
const uint32_t IMPACT_SHOW_MS=3000, RAPID_SHOW_MS=1000;
// Battery: GPIO34 (ADC1, input only, free of Wi-Fi conflicts) through a divider from the battery +.
// Recommended: 100k from battery + to GPIO34, 100k from GPIO34 to GND, 100 nF from GPIO34 to GND. Set BATT_PIN to -1 if not fitted.
const int BATT_PIN=34;
const float BATT_DIVIDER=2.0f;         // (top + bottom) / bottom. 100k/100k = 2.0
const float BATT_CAL=1.000f;           // trim after checking against a multimeter: true V / shown V
const float BATT_LOW_V=3.50f, BATT_CRIT_V=3.30f; // 1-cell Li-ion. Starting points, not validated
const uint32_t BATT_READ_MS=1000;
// CPU load: a gap between two idle-hook calls shorter than this is idle time; a longer gap means other work ran.
#define IDLE_GAP_CYCLES (240u*20u)

#if ESP_ARDUINO_VERSION_MAJOR < 3
#error "v1.5 needs arduino-esp32 core 3.x (Boards Manager: esp32 by Espressif Systems 3.0.x)"
#endif
// The stock WebServer keeps one socket at a time and waits up to 5 s (HTTP_MAX_DATA_WAIT) for it to send a request.
// Browsers open spare sockets that never send one, so a single idle socket blocked every /data poll for seconds.
// This version gives an idle socket at most 300 ms, and drops it at once when another connection is queued.
class FastWebServer : public WebServer {
public:
  explicit FastWebServer(int port):WebServer(port){}
  static const uint32_t IDLE_SOCKET_MS=300;
  uint32_t droppedIdle=0;
  void handleClient() override {
    if(_currentStatus==HC_WAIT_READ&&_currentClient.connected()&&!_currentClient.available()){
      uint32_t waited=millis()-_statusChange;
      if(waited>IDLE_SOCKET_MS||(waited>5&&_server.hasClient())){
        _currentClient.stop();_currentClient=NetworkClient();_currentStatus=HC_NONE;droppedIdle++;
      }
    }
    WebServer::handleClient();
  }
};

Settings cfg;
uint32_t settingsRev=1;
uint32_t cyclesPerUs=240;
FastWebServer server(80);
HTTPUpdateServer httpUpdater;
char hostName[32];
volatile bool otaBusy=false;
MotionCfg mcfg;
uint32_t motionRev=1;
ImuData imu;

// ---- load statistics ----
volatile uint32_t idleAcc[2]={0,0};   // idle cycles per core, written by that core's idle hook
uint32_t idleLast[2]={0,0};
uint32_t senseCyc=0;                  // cycles spent in lanyard sampling since the last statistics update
uint8_t cpuPct[2]={0,0};
float sensePct=0;
bool idleHooksOk=false;

// ---- battery ----
float battV=0;          // filtered battery voltage, V
bool battOk=false;      // false: BATT_PIN disabled or the divider reads below 1 V (not connected)
uint8_t battLevel=0;    // 0 ok, 1 low, 2 critical (for one log line per change)

// ---- session event log (ring buffer; the page keeps the full history) ----
const uint8_t EVENT_SLOTS=48;
Event events[EVENT_SLOTS];
uint32_t eventCount=0;
void logEvent(const char* fmt,...){
  Event& e=events[eventCount%EVENT_SLOTS];
  va_list ap;va_start(ap,fmt);vsnprintf(e.text,sizeof(e.text),fmt,ap);va_end(ap);
  for(char* p=e.text;*p;p++)if(*p=='"'||*p=='\\'||(uint8_t)*p<32)*p='\'';
  e.ms=millis();e.id=++eventCount;
  Serial.printf("[EVENT %u] %u ms: %s\n",(unsigned)e.id,(unsigned)e.ms,e.text);
}

// ---- per-channel state ----
Channel chans[CHANNELS];
PinIo io[CHANNELS];
uint32_t allMask[2]={0,0}; // every lanyard input, per GPIO bank (0: GPIO0-31, 1: GPIO32-39)
float baseline[CHANNELS]; // 0 = not captured
float gain[CHANNELS];     // per-channel multiplier set at baseline capture (RISE only); 1 = raw reading
uint8_t nextChannel=0;
uint32_t nextTickUs=0;
uint32_t totalSamples=0, samplesPerSec=0; unsigned long rateStamp=0;

void initPinIo(){
  for(uint8_t i=0;i<CHANNELS;i++){
    uint8_t pin=LANYARD_PINS[i];PinIo& p=io[i];
    if(pin<32){
      p.in=(volatile uint32_t*)GPIO_IN_REG;p.outSet=(volatile uint32_t*)GPIO_OUT_W1TS_REG;p.outClr=(volatile uint32_t*)GPIO_OUT_W1TC_REG;
      p.enSet=(volatile uint32_t*)GPIO_ENABLE_W1TS_REG;p.enClr=(volatile uint32_t*)GPIO_ENABLE_W1TC_REG;p.mask=1u<<pin;p.bank=0;
    }else{
      p.in=(volatile uint32_t*)GPIO_IN1_REG;p.outSet=(volatile uint32_t*)GPIO_OUT1_W1TS_REG;p.outClr=(volatile uint32_t*)GPIO_OUT1_W1TC_REG;
      p.enSet=(volatile uint32_t*)GPIO_ENABLE1_W1TS_REG;p.enClr=(volatile uint32_t*)GPIO_ENABLE1_W1TC_REG;p.mask=1u<<(pin-32);p.bank=1;
    }
    allMask[p.bank]|=p.mask;
    baseline[i]=0;gain[i]=1.0f;
  }
}
bool pinUsable(uint8_t pin){
  const uint8_t ok[]={4,13,14,16,17,18,19,21,22,23,25,26,27,32,33};
  for(uint8_t k=0;k<sizeof(ok);k++)if(ok[k]==pin)return true;
  return false;
}
// Between samples every input is released (high impedance) and sits on its own pull-up. No input is ever
// driven LOW while another one is being timed, so two hooks on the same metal cannot pull each other LOW.
void parkChannel(uint8_t ch){
  const PinIo& p=io[ch];
  *p.enClr=p.mask;
}
void applyPinMode(){
  for(uint8_t i=0;i<CHANNELS;i++){
    // The internal pull-up is on only in RISE internal. In FALL it would be harmless but would change the timing.
    pinMode(LANYARD_PINS[i],cfg.mode==MODE_RISE_INT?INPUT_PULLUP:INPUT);
    parkChannel(i);
  }
}
void resetReadings(){for(uint8_t c=0;c<CHANNELS;c++){chans[c]=Channel();baseline[c]=0;gain[c]=1.0f;}nextChannel=0;nextTickUs=micros();}
// Applies the channel gain. A value at the timeout is left alone (it means "never rose / never fell"), and a scaled value
// is kept just under the timeout so it can never be mistaken for one.
float applyGain(uint8_t i,float v){
  float ceil=(float)((uint32_t)cfg.ceilUs*cyclesPerUs);
  if(gain[i]==1.0f||v>=ceil-0.5f)return v;
  float s=v*gain[i];
  return s<ceil-1.0f?s:ceil-1.0f;
}

static inline __attribute__((always_inline)) uint32_t cycleCount(){
  uint32_t c;__asm__ __volatile__("rsr %0,ccount":"=a"(c));return c;
}
// Idle hooks, one per core. They return false so the idle task keeps looping (no wait-for-interrupt), which makes the
// gap between calls short while the core is idle and long while any other task or interrupt is running.
bool IRAM_ATTR idleHook0(){uint32_t c=cycleCount();uint32_t d=c-idleLast[0];idleLast[0]=c;if(d<IDLE_GAP_CYCLES)idleAcc[0]=idleAcc[0]+d;return false;}
bool IRAM_ATTR idleHook1(){uint32_t c=cycleCount();uint32_t d=c-idleLast[1];idleLast[1]=c;if(d<IDLE_GAP_CYCLES)idleAcc[1]=idleAcc[1]+d;return false;}

// The timing loops run from RAM so a flash cache miss cannot stretch a reading.
// RISE: empty ALL input nodes together, release ALL of them together, time the selected one.
// Every node starts from 0 V every time, so the reading does not depend on what the other inputs were doing, and a
// metal or skin path between two hooks only adds capacitance (both ends rise together) instead of a path to GND.
uint32_t IRAM_ATTR sampleRise(const PinIo& p,uint32_t ceil){
  REG_WRITE(GPIO_OUT_W1TC_REG,allMask[0]);REG_WRITE(GPIO_OUT1_W1TC_REG,allMask[1]);
  REG_WRITE(GPIO_ENABLE_W1TS_REG,allMask[0]);REG_WRITE(GPIO_ENABLE1_W1TS_REG,allMask[1]);
  delayMicroseconds(DISCHARGE_US);
  portDISABLE_INTERRUPTS();
  // the other inputs a few cycles before the timed one (tens of ns apart: negligible against a 15+ us rise)
  REG_WRITE(GPIO_ENABLE_W1TC_REG,allMask[0]&~(p.bank==0?p.mask:0u));
  REG_WRITE(GPIO_ENABLE1_W1TC_REG,allMask[1]&~(p.bank==1?p.mask:0u));
  uint32_t start=cycleCount(),now=start;
  *p.enClr=p.mask;
  while(!(*p.in&p.mask)&&(now-start<ceil))now=cycleCount();
  portENABLE_INTERRUPTS();
  return now-start;
}
// FALL: charge the node HIGH, release it, time the fall through whatever path leads back to board GND.
uint32_t IRAM_ATTR sampleFall(const PinIo& p,uint32_t ceil){
  *p.outSet=p.mask;*p.enSet=p.mask;
  delayMicroseconds(CHARGE_US);
  portDISABLE_INTERRUPTS();
  uint32_t start=cycleCount(),now=start;
  *p.enClr=p.mask;
  while((*p.in&p.mask)&&(now-start<ceil))now=cycleCount();
  portENABLE_INTERRUPTS();
  return now-start;
}

void finishFrame(uint8_t i){
  Channel& c=chans[i];
  uint32_t* b=c.buf;uint8_t f=c.count;
  for(uint8_t k=1;k<f;k++){uint32_t v=b[k];int j=k-1;while(j>=0&&b[j]>v){b[j+1]=b[j];j--;}b[j+1]=v;}
  c.n=f;c.timeouts=c.sat;c.valid=true;
  c.aggSamples+=f;c.aggTimeouts+=c.sat;
  c.p2p=b[f-1]-b[0];
  if(cfg.median)c.frameValue=(f&1)?(float)b[f/2]:(b[f/2-1]+b[f/2])/2.0f;
  else{uint64_t t=0;for(uint8_t k=0;k<f;k++)t+=b[k];c.frameValue=(float)t/f;}
  // EMA keeps tracking the frame value while off, so switching it on starts from the current reading.
  c.ema=(!cfg.emaOn||c.ema<0)?c.frameValue:c.ema+(cfg.alphaPct/100.0f)*(c.frameValue-c.ema);
  c.raw=cfg.emaOn?c.ema:c.frameValue;
  c.value=applyGain(i,c.raw);
  if(!c.aggFrames){c.aggMin=c.aggMax=c.value;}
  if(c.value<c.aggMin)c.aggMin=c.value;
  if(c.value>c.aggMax)c.aggMax=c.value;
  c.aggSum+=c.value;c.aggFrames++;
  // One log line when a channel goes to, or leaves, "every sample stopped at the timeout".
  bool allSat=c.sat==f;
  if(allSat!=c.atCeiling&&millis()-c.lastFlip>=1000){
    c.atCeiling=allSat;c.lastFlip=millis();
    if(cfg.mode==MODE_FALL)logEvent(allSat?"CH%u (GPIO%u) no return path: never falls":"CH%u (GPIO%u) return path present: falls in %.1f us",(unsigned)i,(unsigned)LANYARD_PINS[i],c.frameValue/cyclesPerUs);
    else logEvent(allSat?"CH%u (GPIO%u) every sample reached the timeout (reading shown at the timeout value)":"CH%u (GPIO%u) below the timeout again: %.1f us",(unsigned)i,(unsigned)LANYARD_PINS[i],c.frameValue/cyclesPerUs);
  }
  c.seq++;c.count=c.sat=0;
}

// One sample on the next channel in rotation.
void takeSample(){
  uint32_t t0=cycleCount();
  uint8_t ch=nextChannel;
  Channel& c=chans[ch];
  nextChannel=(nextChannel+1)%CHANNELS;
  uint32_t ceil=(uint32_t)cfg.ceilUs*cyclesPerUs;
  uint32_t cycles=cfg.mode==MODE_FALL?sampleFall(io[ch],ceil)
                                     :sampleRise(io[ch],ceil);
  parkChannel(ch);
  if(cycles>=ceil){cycles=ceil;c.sat++;} // never rose / never fell: entered at the timeout value
  c.buf[c.count++]=cycles;
  totalSamples++;
  if(c.count>=cfg.samples)finishFrame(ch);
  senseCyc+=cycleCount()-t0;
}

// Takes every sample that is due. One global tick: interval = 1 s / (rate per input x inputs), so each input is
// sampled at the set rate. Returns true if samples are still due (the loop then skips its sleep).
bool serviceSensing(){
  uint32_t interval=1000000UL/((uint32_t)cfg.sampleHz*CHANNELS);
  if(!interval)interval=1;
  uint32_t now=micros();
  if((int32_t)(now-nextTickUs)>(int32_t)RESYNC_US)nextTickUs=now;
  uint8_t done=0;
  while((int32_t)(micros()-nextTickUs)>=0){
    if(done>=MAX_BATCH)return true;
    takeSample();
    nextTickUs+=interval;done++;
  }
  return false;
}

void serialStatus(){
  static unsigned long lastLog=0;
  if(millis()-lastLog<1000)return;
  lastLog=millis();
  Serial.printf("[%s %u/s] bat %.2f V CPU0 %u%% CPU1 %u%% sense %.1f%% heap %u |",cfg.mode==MODE_FALL?"FALL":cfg.mode==MODE_RISE_EXT?"RISE ext":"RISE int",
    (unsigned)cfg.sampleHz,battOk?battV:0.0f,(unsigned)cpuPct[0],(unsigned)cpuPct[1],sensePct,(unsigned)ESP.getFreeHeap());
  for(uint8_t i=0;i<CHANNELS;i++)Serial.printf(" ch%u=%.2f(p2p %u, ceil %u/%u)",(unsigned)i,chans[i].valid?chans[i].value:-1.0f,(unsigned)chans[i].p2p,(unsigned)chans[i].timeouts,(unsigned)chans[i].n);
  Serial.printf("\n");
}

// Static check of each input, written to the session log. Sampling pauses for a few milliseconds.
void wiringCheck(){
  for(uint8_t i=0;i<CHANNELS;i++){
    const PinIo& p=io[i];unsigned pin=LANYARD_PINS[i];
    pinMode(pin,INPUT);
    *p.outClr=p.mask;*p.enSet=p.mask;delayMicroseconds(300);
    bool lowOk=!(*p.in&p.mask);
    *p.enClr=p.mask;
    uint32_t t0=micros(),riseUs=0;bool rose=false;
    while((riseUs=micros()-t0)<5000){if(*p.in&p.mask){rose=true;break;}}
    *p.outSet=p.mask;*p.enSet=p.mask;delayMicroseconds(300);
    bool highOk=(*p.in&p.mask)!=0;
    *p.enClr=p.mask;
    if(!lowOk)logEvent("check CH%u GPIO%u: reads HIGH while driven LOW. Short to 3V3, or wrong pin",(unsigned)i,pin);
    else if(!highOk)logEvent("check CH%u GPIO%u: reads LOW while driven HIGH. Short to GND",(unsigned)i,pin);
    else if(!rose)logEvent("check CH%u GPIO%u: stays LOW when released. No pull-up, or hook wire on board GND",(unsigned)i,pin);
    else if(riseUs<20)logEvent("check CH%u GPIO%u: pull-up rise %u us, too fast. 200 pF missing, or pull-up far below 470k",(unsigned)i,pin,(unsigned)riseUs);
    else logEvent("check CH%u GPIO%u: OK, pull-up rise %u us (about 85 with 470k and 200 pF)",(unsigned)i,pin,(unsigned)riseUs);
  }
  applyPinMode();
  nextTickUs=micros();
}


// ======================= MPU6050 (accelerometer only) =======================
bool imuWrite(uint8_t reg,uint8_t val){
  Wire.beginTransmission(IMU_ADDR);Wire.write(reg);Wire.write(val);
  return Wire.endTransmission()==0;
}
bool imuRead(uint8_t reg,uint8_t* buf,uint8_t n){
  Wire.beginTransmission(IMU_ADDR);Wire.write(reg);
  if(Wire.endTransmission(false)!=0)return false;
  if(Wire.requestFrom((uint8_t)IMU_ADDR,n)!=n)return false;
  for(uint8_t i=0;i<n;i++)buf[i]=Wire.read();
  return true;
}
void imuFifoReset(){imuWrite(0x6A,0x44);} // keep FIFO enabled, clear its contents
// Low-pass code for the rate: 200/s -> 94 Hz (code 2), 100/s -> 44 Hz (3), 50/s -> 21 Hz (4). Same codes on MPU6500 clones.
uint8_t imuDlpf(uint16_t hz){return hz>=200?2:hz>=100?3:4;}
bool imuSetRate(){
  bool ok=imuWrite(0x1A,imuDlpf(mcfg.imuHz));             // low-pass
  ok=imuWrite(0x19,(uint8_t)(1000/mcfg.imuHz-1))&&ok;     // 1 kHz internal / (1 + divider)
  if(imu.who!=0x68)imuWrite(0x1D,imuDlpf(mcfg.imuHz));     // MPU6500-type clones: their accelerometer low-pass lives here
  return ok;
}
void imuResetDetectors(){
  imu.first=true;imu.ffRun=0;imu.inFf=false;imu.impactOpen=false;imu.rash=false;imu.rashSince=0;imu.backlog=false;
}
bool imuInit(){
  imu.lastInitTry=millis();
  uint8_t who=0;
  if(!imuRead(0x75,&who,1))return false;                 // nothing answers at 0x68
  imu.who=who;
  bool ok=imuWrite(0x6B,0x80);delay(100);                // device reset
  ok=imuWrite(0x6B,0x01)&&ok;delay(10);                  // wake, clock from the gyro PLL (gyro data is not used)
  ok=imuSetRate()&&ok;
  ok=imuWrite(0x1C,0x18)&&ok;                            // +/-16 g
  ok=imuWrite(0x38,0x00)&&ok;                            // no interrupt pin use; the FIFO is polled
  ok=imuWrite(0x23,0x00)&&ok;ok=imuWrite(0x6A,0x04)&&ok;delay(2); // FIFO off and cleared
  ok=imuWrite(0x6A,0x40)&&ok;                            // FIFO on
  ok=imuWrite(0x23,0x08)&&ok;                            // accelerometer X, Y, Z into the FIFO: 6 bytes per sample
  if(!ok)return false;
  imu.present=true;imu.lastData=imu.lastRead=millis();imu.rateCount=0;
  imuResetDetectors();
  if(who==0x68)logEvent("MPU6050 found (WHO_AM_I 0x68): +/-16 g, %u samples/s",(unsigned)mcfg.imuHz);
  else logEvent("motion sensor found but WHO_AM_I is 0x%02X, not 0x68: a clone or other chip. Readings may differ",(unsigned)who);
  return true;
}
void imuLost(const char* why){
  imu.present=false;imu.lastInitTry=millis();
  logEvent("MPU6050 lost: %s. Retrying every 2 s",why);
}
// One accelerometer sample, in g. Runs at the motion sampling rate.
void imuSample(float ax,float ay,float az){
  const float dt=1.0f/mcfg.imuHz;
  uint32_t now=millis();
  float mag=sqrtf(ax*ax+ay*ay+az*az);
  if(imu.first){imu.px=imu.gx=ax;imu.py=imu.gy=ay;imu.pz=imu.gz=az;imu.msq=0;imu.first=false;}
  // Rapid change: how fast the acceleration vector moves, in g per second (orientation independent).
  float jx=ax-imu.px,jy=ay-imu.py,jz=az-imu.pz;
  float jerk=sqrtf(jx*jx+jy*jy+jz*jz)/dt;
  imu.px=ax;imu.py=ay;imu.pz=az;
  // Gravity estimate (0.5 s average); what is left is the movement. Its mean square is averaged over about 1 s.
  const float ga=dt/0.5f,ma=dt/1.0f;
  imu.gx+=ga*(ax-imu.gx);imu.gy+=ga*(ay-imu.gy);imu.gz+=ga*(az-imu.gz);
  float dx=ax-imu.gx,dy=ay-imu.gy,dz=az-imu.gz;
  imu.msq+=ma*((dx*dx+dy*dy+dz*dz)-imu.msq);
  imu.rms=sqrtf(imu.msq);
  imu.ax=ax;imu.ay=ay;imu.az=az;imu.mag=mag;
  if(!imu.aggN){imu.aggMin=imu.aggMax=mag;imu.aggJerk=jerk;}
  if(mag<imu.aggMin)imu.aggMin=mag;
  if(mag>imu.aggMax)imu.aggMax=mag;
  if(jerk>imu.aggJerk)imu.aggJerk=jerk;
  imu.aggN++;imu.rateCount++;

  // Free fall: |a| stays near 0 g. Declared as soon as it has lasted ffMs (fast to report).
  if(mag<mcfg.ffMilliG/1000.0f){
    imu.ffRun++;
    uint32_t ffms=imu.ffRun*1000/mcfg.imuHz;
    if(!imu.inFf&&ffms>=mcfg.ffMs){imu.inFf=true;imu.nFreeFall++;logEvent("FREE FALL: |a| below %.2f g for %u ms",mcfg.ffMilliG/1000.0f,(unsigned)ffms);}
    // A long free fall is a fall even if the arrest is too soft to pass the impact limit.
    if(imu.inFf&&!imu.fallLatched&&ffms>=2u*mcfg.ffMs){
      imu.fallLatched=true;imu.fallAt=now;imu.fallFfMs=ffms;imu.fallPeak=0;imu.nFall++;
      logEvent("FALL DETECTED: free fall longer than %u ms",(unsigned)ffms);
    }
  }else{
    if(imu.inFf){
      imu.lastFfMs=imu.ffRun*1000/mcfg.imuHz;imu.ffEndMs=now;imu.inFf=false;
      logEvent("free fall ended after %u ms",(unsigned)imu.lastFfMs);
      if(imu.fallLatched&&imu.fallFfMs&&now-imu.fallAt<5000)imu.fallFfMs=imu.lastFfMs;
    }
    imu.ffRun=0;
  }

  // Impact: |a| above the limit. If a free fall ended just before, it is a FALL (latched at once, peak kept updating).
  float impG=mcfg.impactDeciG/10.0f;
  if(mag>=impG){
    if(!imu.impactOpen){
      imu.impactOpen=true;imu.impactPeak=mag;imu.impactAt=now;imu.nImpact++;
      imu.impactIsFall=imu.ffEndMs&&now-imu.ffEndMs<=FALL_WINDOW_MS&&imu.lastFfMs>=mcfg.ffMs;
      if(imu.impactIsFall){
        if(!imu.fallLatched||now-imu.fallAt>5000){imu.fallLatched=true;imu.fallAt=now;imu.nFall++;}
        imu.fallFfMs=imu.lastFfMs;imu.fallPeak=mag;imu.ffEndMs=0;
      }
    }else if(mag>imu.impactPeak){imu.impactPeak=mag;if(imu.impactIsFall)imu.fallPeak=mag;}
  }else if(imu.impactOpen&&mag<impG*0.8f){
    imu.impactOpen=false;imu.impactAt=now;
    if(imu.impactIsFall)logEvent("FALL DETECTED: free fall %u ms, then impact %.1f g",(unsigned)imu.fallFfMs,imu.impactPeak);
    else logEvent("IMPACT %.1f g",imu.impactPeak);
  }

  // Rapid change: one event per burst (bursts 0.5 s apart), logged at most once every 2 s.
  if(jerk>=mcfg.jerkGps){
    if(!imu.rapidAt||now-imu.rapidAt>500){imu.nRapid++;imu.rapidSinceLog++;}
    if(jerk>imu.rapidPeak)imu.rapidPeak=jerk;
    imu.rapidAt=now;
    if(now-imu.rapidLogAt>=2000){
      logEvent("RAPID CHANGE: %.0f g/s (%u bursts since last line)",imu.rapidPeak,(unsigned)imu.rapidSinceLog);
      imu.rapidLogAt=now;imu.rapidPeak=0;imu.rapidSinceLog=0;
    }
  }

  // Rash movement: dynamic acceleration stays high. Ends when it drops below 80 % of the limit.
  float rashG=mcfg.rashCentiG/100.0f;
  if(imu.rms>=rashG){
    if(!imu.rashSince)imu.rashSince=now;
    if(!imu.rash&&now-imu.rashSince>=mcfg.rashMs){imu.rash=true;imu.nRash++;logEvent("RASH MOVEMENT: %.2f g rms for %u ms",imu.rms,(unsigned)mcfg.rashMs);}
  }else if(imu.rms<rashG*0.8f){
    imu.rashSince=0;
    if(imu.rash){imu.rash=false;logEvent("rash movement ended");}
  }
}
// Called every loop pass. Reads the FIFO every IMU_READ_MS, in chunks of 20 samples (120 bytes fits the Wire
// buffer), at most 4 chunks per call. If samples are left over, the next pass reads again without waiting.
void imuService(){
  uint32_t now=millis();
  if(!imu.present){if(now-imu.lastInitTry>=2000)imuInit();return;}
  if(!imu.backlog&&now-imu.lastRead<IMU_READ_MS)return;
  imu.lastRead=now;imu.backlog=false;
  uint8_t b[2];
  if(!imuRead(0x72,b,2)){imuLost("no answer on I2C");return;}
  uint16_t cnt=((uint16_t)b[0]<<8)|b[1];
  if(cnt>=1020||cnt%6){ // FIFO overflowed (or lost alignment): drop it and start clean
    imuFifoReset();imu.overflows++;imu.first=true;
    if(now-imu.lastOvfLog>=5000){logEvent("MPU6050 FIFO overflow (%u so far): samples were lost",(unsigned)imu.overflows);imu.lastOvfLog=now;}
    return;
  }
  uint16_t n=cnt/6;
  if(!n){if(now-imu.lastData>500)imuLost("no new samples for 0.5 s");return;}
  uint8_t chunks=0;
  uint8_t buf[120];
  while(n&&chunks<4){
    uint8_t k=n>20?20:(uint8_t)n;
    if(!imuRead(0x74,buf,k*6)){imuLost("FIFO read failed");return;}
    for(uint8_t s=0;s<k;s++){
      const uint8_t* q=buf+s*6;
      int16_t x=(int16_t)((q[0]<<8)|q[1]),y=(int16_t)((q[2]<<8)|q[3]),z=(int16_t)((q[4]<<8)|q[5]);
      imuSample(x/IMU_LSB_PER_G,y/IMU_LSB_PER_G,z/IMU_LSB_PER_G);
    }
    n-=k;chunks++;
  }
  if(n)imu.backlog=true;
  imu.lastData=now;
}
uint8_t motionState(){
  uint32_t now=millis();
  if(imu.fallLatched)return MS_FALL;      // stays until cleared, even if the sensor is lost afterwards
  if(!imu.present)return MS_NO_SENSOR;
  if(imu.inFf)return MS_FREE_FALL;
  if(imu.impactOpen||(imu.impactAt&&now-imu.impactAt<IMPACT_SHOW_MS))return MS_IMPACT;
  if(imu.rash)return MS_RASH;
  if(imu.rapidAt&&now-imu.rapidAt<RAPID_SHOW_MS)return MS_RAPID;
  return imu.rms>=0.10f?MS_ACTIVE:MS_STILL;
}

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Direct Sense</title>
<style>
:root{--bg:#141413;--pnl:#1e1e1b;--pnl2:#292923;--field:#171714;--amb:#e2bf29;--txt:#faf9f5;--mut:#b1b1a8;--ok:#6dd58a;--bad:#ff8275;--cy:#77ccda;--br:#3b3b34}
*{box-sizing:border-box}body{margin:0;font:14px/1.5 Arial,Helvetica,sans-serif;background:var(--bg);color:var(--txt)}
header{display:flex;align-items:center;flex-wrap:wrap;gap:4px 12px;padding:12px 16px;background:var(--pnl);border-bottom:1px solid var(--br);position:sticky;top:0;z-index:5}header h1{font-size:16px;margin:0}
.sys{flex-basis:100%;font:11px/1.4 ui-monospace,Consolas,monospace;color:var(--mut)}.sys b{color:var(--txt)}.sys b.md{color:var(--amb)}.sys b.hi{color:var(--bad)}
.bat{font:700 15px ui-monospace,Consolas,monospace;padding:2px 8px;border:1px solid var(--br);border-radius:4px}.bat.ok{color:var(--ok)}.bat.lo{color:var(--amb);border-color:var(--amb)}.bat.cr{color:#141413;background:var(--bad);border-color:var(--bad)}.bat.na{color:var(--mut)}
.dot{width:10px;height:10px;border-radius:50%;background:var(--bad)}.dot.on{background:var(--ok)}.wrap{max-width:960px;margin:auto;padding:16px}
.live{font:12px ui-monospace,Consolas,monospace;color:var(--mut);margin-left:auto}
.box{background:var(--pnl);border:1px solid var(--br);border-radius:6px;padding:16px;margin-bottom:16px;min-width:0}.box h2{font-size:12px;letter-spacing:.8px;margin:0 0 8px;color:var(--mut)}
.g4{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:16px;margin-bottom:16px}.g4 .box{margin:0;border-top:3px solid var(--c)}
.t{font-size:12px;color:var(--mut);display:flex;justify-content:space-between;gap:8px}.n{font:700 34px/1.3 ui-monospace,Consolas,monospace;margin:4px 0;font-variant-numeric:tabular-nums}.s{font-size:12px;color:var(--mut);font-variant-numeric:tabular-nums}
.dl{font:700 16px ui-monospace,Consolas,monospace}
.tag{font-size:11px;font-weight:700;text-align:right}.t-mut{color:var(--mut)}.t-ok{color:var(--ok)}.t-amb{color:var(--amb)}.t-cy{color:var(--cy)}.t-bad{color:var(--bad)}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center}label{color:var(--mut);font-size:12px}
button,.button,select{font:inherit;min-height:44px;padding:8px 12px;border:1px solid var(--br);background:var(--field);color:var(--txt);border-radius:4px;cursor:pointer;text-decoration:none;display:inline-flex;align-items:center}
button:hover,.button:hover{border-color:var(--amb)}.pri{background:var(--amb);color:#141413;border-color:var(--amb);font-weight:700}.tg.on{border-color:var(--ok);color:var(--ok);font-weight:700}
canvas{width:100%;height:200px;border:1px solid var(--br);border-radius:4px;display:block}.hint{color:var(--mut);font-size:12px}
.lg{display:flex;gap:12px;flex-wrap:wrap;font-size:12px;margin-top:8px}.lg span:before{content:'';display:inline-block;width:10px;height:3px;margin-right:4px;vertical-align:middle;background:var(--c)}
pre{margin:0;max-height:220px;overflow:auto;font:12px/1.5 ui-monospace,Consolas,monospace;color:var(--mut);white-space:pre-wrap}
.indep{font-weight:700}
@media(max-width:560px){.g4{grid-template-columns:1fr}.live{margin-left:0;width:100%}}
</style></head><body>
<header><div class="dot" id="conn"></div><h1 id="title">DIRECT SENSE · ESP32 · v1.5</h1><span class="bat na" id="bat" title="Battery voltage (GPIO34, 100k/100k divider)">BAT -</span><span class="live" id="live">connecting…</span><div class="sys" id="sys">CPU · RAM: waiting for the first reading…</div></header>
<div class="wrap">
<div class="box"><h2>DATA RATES</h2><div class="row">
<label for="rs">Lanyard sampling</label><select id="rs"><option value="200">200</option><option value="400">400</option><option value="800">800</option><option value="1600">1600</option></select><label>samples/s per input</label>
<label for="ri">Motion sampling</label><select id="ri"><option>50</option><option>100</option><option>200</option></select><label>samples/s</label>
<label for="rp">Page polling</label><select id="rp"><option value="50">20 per s</option><option value="100">10 per s</option><option value="200">5 per s</option><option value="500">2 per s</option><option value="1000">1 per s</option><option value="2000">every 2 s</option></select>
<button class="pri" id="rapply">APPLY RATES</button></div>
<div class="s" id="rinfo">-</div>
<p class="hint">Lanyard sampling sets how often each input is measured. Lower = less CPU, slower response: a frame takes samples per frame ÷ rate (16 at 400/s = 40 ms). Keep the frame a multiple of 20 ms so 50 Hz mains hum averages out. 25, 50 and 100/s are not offered: they put every sample at the same one or two points of the mains cycle, and the hum then shows as a slow swing (seen at 50/s on 13 Oct). Changing it clears the baseline. Motion sampling below 200/s narrows the accelerometer low-pass (100/s: 44 Hz, 50/s: 21 Hz), so short impact peaks read lower; retune the impact limit if you lower it. Page polling only changes how often this page asks for data. The device keeps sampling at the set rates and the page receives every frame's min, max and mean in between; slower polling means less Wi-Fi and JSON work. CPU figures in the header are estimates from idle time.</p></div>
<div class="box"><div class="row"><button class="pri" id="base">CAPTURE BASELINE (all hooks free)</button><button id="baseClr">CLEAR BASELINE</button><button class="tg" id="cmb" role="switch" aria-checked="false">COMBINE OFF</button><span class="indep" id="indep">Waiting for readings…</span></div>
<p class="hint">Baseline and Δ are for the two RISE modes. Capturing the baseline with all hooks free also equalises the channels: each gets a gain so every channel reads the same value, whatever its ID resistor (shown as gain on each card). Clear the baseline to see raw values. COMBINE (RISE modes, off by default so each card shows its own raw reading): every card shows one common value, the mean of all channels, so all four read the same and move together, also when one hook is earthed. Each card still shows its own reading, tag and Δ below it. In FALL mode nothing is scaled or combined and each card shows the return-path resistance instead.</p></div>
<div class="box"><h2>WIRING</h2><div class="row"><button id="chk">RUN WIRING CHECK</button><span class="s" id="pins">-</span></div>
<p class="hint">Each input: GPIO pin to 200 pF (C0G) to board GND, 470 kΩ from the pin to 3V3, and the ID resistor in series from the pin to the hook wire: CH0 4.7 kΩ, CH1 10 kΩ, CH2 22 kΩ, CH3 47 kΩ. The check drives each pin LOW and HIGH, reads it back, and times the pull-up; the result appears in the session log. Run it with all hooks free.</p></div>
<div class="g4" id="cards"></div>
<div class="box" id="mbox"><h2>MOTION · MPU6050 ACCELEROMETER</h2>
<div class="row"><span class="n" id="mst" style="font-size:26px">-</span><span class="s" id="minfo">-</span><button id="mclr" style="margin-left:auto">CLEAR FALL ALERT</button></div>
<div class="s">|a| <b id="mmag">-</b> g (min <span id="mmn">-</span> · max <span id="mmx">-</span>) · movement <b id="mrms">-</b> g rms · change max <b id="mjk">-</b> g/s · x y z <span id="mxyz">-</span></div>
<div class="s">counts: free fall <b id="mc0">0</b> · impact <b id="mc1">0</b> · fall <b id="mc2">0</b> · rapid <b id="mc3">0</b> · rash <b id="mc4">0</b> · <span id="mrate">-</span></div>
<canvas id="mch" width="900" height="150" style="height:150px;margin-top:8px"></canvas><p class="hint">Last 20 s: |a| min to max band per update (yellow), movement rms (blue). Dashed lines: 1 g, free-fall limit, impact limit.</p>
<div class="row" style="margin-top:8px">
<label for="mff">Free fall below</label><select id="mff"><option value="300">0.30</option><option value="400">0.40</option><option value="500">0.50</option><option value="600">0.60</option></select><label>g for</label><select id="mffms"><option>100</option><option>200</option><option>300</option><option>400</option><option>500</option></select><label>ms</label>
<label for="mimp">Impact above</label><select id="mimp"><option value="20">2.0</option><option value="25">2.5</option><option value="30">3.0</option><option value="40">4.0</option><option value="60">6.0</option><option value="80">8.0</option></select><label>g</label></div>
<div class="row" style="margin-top:8px">
<label for="mjkt">Rapid change above</label><select id="mjkt"><option>20</option><option>30</option><option>50</option><option>80</option><option>120</option><option>200</option></select><label>g/s</label>
<label for="mrash">Rash above</label><select id="mrash"><option value="30">0.30</option><option value="40">0.40</option><option value="50">0.50</option><option value="60">0.60</option><option value="80">0.80</option><option value="100">1.00</option></select><label>g rms for</label><select id="mrashms"><option value="1000">1 s</option><option value="2000">2 s</option><option value="3000">3 s</option><option value="5000">5 s</option></select>
<button class="pri" id="mapply">APPLY MOTION</button></div>
<p class="hint">Wiring: MPU6050 VCC to 3V3, GND to GND, SDA to GPIO21, SCL to GPIO22, AD0 to GND. INT, XDA and XCL not connected. The sensor is read at the motion sampling rate whatever the orientation; at rest |a| reads 1.00 g.</p>
<p class="hint">FREE FALL: |a| stays below the limit for the set time. IMPACT: |a| goes above the limit. FALL: an impact within 1.5 s after a free fall, or a free fall lasting twice the set time on its own. A FALL stays on until CLEAR FALL ALERT, also across page reloads. RAPID CHANGE: the acceleration changes faster than the limit (jerky, abrupt movement). RASH MOVEMENT: the movement (gravity removed) stays above the limit for the set time. All limits are starting points to tune from recordings.</p></div>
<div class="box"><canvas id="ch" width="900" height="200"></canvas><div class="lg" id="lg"></div><p class="hint" id="chartHint">Last 20 s: min to max band and mean per update.</p></div>
<div class="box"><h2>MEASUREMENT</h2><div class="row">
<label for="m">Mode</label><select id="m"><option value="1">RISE · external 470 kΩ pull-up (capacitance, touch)</option><option value="2">RISE · ESP32 internal pull-up (no 470 kΩ fitted)</option><option value="0">FALL · return path through the ID resistor</option></select>
<label for="c">Timeout</label><select id="c"></select><label>µs</label></div>
<div class="row" style="margin-top:8px">
<label for="n">Samples / frame</label><select id="n"><option>1</option><option>4</option><option>8</option><option>16</option><option>32</option><option>64</option></select>
<label for="f">Filter</label><select id="f"><option value="1">median</option><option value="0">mean</option></select>
<label for="b">Free band ±</label><select id="b"><option>1</option><option>2</option><option>3</option><option>5</option><option>10</option><option>20</option></select><label>%</label>
<label for="ct">Contact at Δ ≥</label><select id="ct"><option>2</option><option>3</option><option>5</option><option>8</option><option>10</option><option>15</option><option>20</option><option>30</option><option>50</option><option>100</option></select><label>%</label>
<button class="pri" id="apply">APPLY</button></div>
<div class="row" style="margin-top:8px"><button class="tg" id="ema" role="switch">EMA OFF</button><label for="a">EMA new-frame weight</label><select id="a"><option>50</option><option>20</option><option>10</option><option>5</option></select><label>%</label></div>
<p class="hint">RISE external: the pin is emptied, released, and timed until the 470 kΩ pull-up lifts it HIGH. Idle is about 20,000 cycles (about 85 µs) on every channel (calculated, not measured). Extra capacitance on the hook makes it longer. Before every sample all inputs are emptied together and released together, so two hooks on the same metal or in one hand read as ordinary values (they no longer pull each other LOW). A reading that reaches the timeout is shown at the timeout value.</p>
<p class="hint">RISE internal: the same with the ESP32's own pull-up (about 45 kΩ, different on each pin). Idle is about 2,000 cycles. Use it only when the 470 kΩ resistors are not fitted.</p>
<p class="hint">FALL: the pin is charged HIGH for 50 µs, released, and timed until it reads LOW. A free hook never falls. With a metal return path the time is about 0.8 × R × C, so each ID resistor gives its own value: 4.7 kΩ ≈ 200, 10 kΩ ≈ 440, 22 kΩ ≈ 970, 47 kΩ ≈ 2,100 cycles (calculated). In FALL the other inputs sit on their pull-ups, so a second hook on the same metal is not a return path; only a path to board GND is.</p>
<p class="hint">A sample that stops at the timeout is counted as "at ceiling" and entered at the timeout value. Changing mode, timeout, samples, lanyard sampling rate or filter clears the baseline and the channel gains. Settings reset on reboot.</p>
<p class="hint">Power matters: from a PC or mains charger, board GND is usually earthed, so a hook on earth is a direct return path and the reading goes to the timeout. On a battery or power bank a hook on earth only adds capacitance.</p></div>
<div class="box"><h2>SESSION LOG</h2><div class="row"><span class="s" id="logInfo">-</span><button class="pri" id="dl" style="margin-left:auto">DOWNLOAD CSV</button><button id="clr">CLEAR</button></div>
<pre id="ev"></pre><p class="hint">Records every update for all channels plus device and page events since this page opened. Keep only this one tab open; reloading starts a new session.</p></div>
<div class="box row"><a class="button" href="/update">FIRMWARE UPDATE</a><span class="hint">Or Arduino IDE network port (Arduino OTA).</span></div>
</div>
<script>
let comb=false,minit=false,mrow=null,mhist=[],mlast=null,pollMs=200;const mcfgs={},MSN=['NO SENSOR','STILL','ACTIVE','RAPID CHANGE','RASH MOVEMENT','IMPACT','FREE FALL','FALL DETECTED'],MCL=['t-bad','t-ok','t-ok','t-amb','t-amb','t-cy','t-bad','t-bad'];const $=id=>document.getElementById(id),COL=['#e2bf29','#77ccda','#6dd58a','#d98ae6','#ff8275','#8fa8ff','#f0a35e','#c8c8be'],SPAN=20000,STAB=2000,MAXROWS=1000000;
const CEILS={1:[200,300,500,1000,2000],2:[50,100,200,500],0:[50,100,200,500,1000]},CDEF={1:300,2:200,0:100},MODES=['fall','rise_ext','rise_int'],MNAME=['FALL','RISE ext','RISE int'];
let CH=[],PINS=[],hist=[],lastContact=[];const snap=[];
let evLast=0,rows=[],evs=[],cfgs={},fw='-',t0=Date.now(),lat=0,ups=0,upc=0,upStamp=Date.now(),prevUp=null,online=null,init=false,cur=null,full=false,lastRev=0,fails=0,lostAt=0,slow=0,batV='';
function snapMed(a){const b=[...a].sort((x,y)=>x-y),m=b.length>>1;return b.length&1?b[m]:(b[m-1]+b[m])/2}
function fmtR(r){return r>=1000?(r/1000).toFixed(r>=100000?0:1)+' kΩ':r.toFixed(0)+' Ω'}
function pcb(v){return '<b class="'+(v>=85?'hi':v>=60?'md':'')+'">'+v+'%</b>'}
// FALL time to resistance: R = t / (C x k). C and k come from the firmware (NODE_PF, FALL_K_PCT).
function retOhm(d,c){return c.v/d.mhz*1e-6/(d.cfg.cpf*1e-12*d.cfg.fk/100)}
function build(n,pins){CH=[...Array(n).keys()];PINS=pins;hist=CH.map(()=>[]);lastContact=CH.map(()=>-1e12);snap.length=0;
$('cards').innerHTML=CH.map(i=>`<div class="box" style="--c:${COL[i]}"><div class="t"><span>CH${i} · INPUT ${i+1} · GPIO${pins[i]}</span><span class="tag" id="tag${i}">-</span></div><div class="n" id="v${i}">-</div>
<div class="s"><span id="dlb${i}">Δ from baseline</span> <span class="dl" id="d${i}">-</span></div>
<div class="s"><span id="us${i}">-</span> µs · baseline <span id="bl${i}">-</span> · p2p in frame <span id="pp${i}">-</span></div>
<div class="s">own reading <b id="own${i}">-</b></div>
<div class="s">stability 2 s (own): <b id="st${i}">-</b></div>
<div class="s">at ceiling <b id="to${i}">-</b> · <span id="hz${i}">-</span> frames/s</div></div>`).join('');
$('lg').innerHTML=CH.map(i=>`<span style="--c:${COL[i]}">CH${i}</span>`).join('');
$('pins').textContent=CH.map(i=>'CH'+i+' = GPIO'+pins[i]).join(' · ');
$('title').textContent='DIRECT SENSE · ESP32 · '+n+' INPUTS'}
function pageEvent(t){evs.push({src:'page',ms:Date.now()-t0,text:t});showEv()}
function showEv(){$('ev').textContent=evs.slice(-60).map(e=>'['+e.src+' '+(e.ms/1000).toFixed(1)+'s] '+e.text).join('\n');$('ev').scrollTop=1e9}
function fillCeil(mode,val){$('c').innerHTML=CEILS[mode].map(v=>`<option>${v}</option>`).join('');if(val)$('c').value=val}
$('m').onchange=()=>{const m=$('m').value;fillCeil(m,CDEF[m])};
function draw(){const c=$('ch'),x=c.getContext('2d'),w=c.width,h=c.height,now=Date.now();x.clearRect(0,0,w,h);
let mn=Infinity,mx=-Infinity;hist.forEach(s=>s.forEach(p=>{if(now-p.t<=SPAN){mn=Math.min(mn,p.lo);mx=Math.max(mx,p.hi)}}));if(!isFinite(mn))return;
const pad=(mx-mn)*0.08||1;mn-=pad;mx+=pad;const X=t=>w-(now-t)/SPAN*w,Y=v=>h-(v-mn)/(mx-mn)*h;
hist.forEach((s,k)=>{const p=s.filter(q=>now-q.t<=SPAN);if(p.length<2)return;x.globalAlpha=.18;x.fillStyle=COL[k];x.beginPath();
p.forEach((q,i)=>i?x.lineTo(X(q.t),Y(q.hi)):x.moveTo(X(q.t),Y(q.hi)));for(let i=p.length-1;i>=0;i--)x.lineTo(X(p[i].t),Y(p[i].lo));x.fill();
x.globalAlpha=1;x.strokeStyle=COL[k];x.lineWidth=2;x.beginPath();p.forEach((q,i)=>i?x.lineTo(X(q.t),Y(q.avg)):x.moveTo(X(q.t),Y(q.avg)));x.stroke()});
x.fillStyle='#b1b1a8';x.font='11px Arial';x.fillText(mx.toFixed(0),4,12);x.fillText(mn.toFixed(0),4,h-4)}
function setUi(g){$('m').value=g.mode;fillCeil(g.mode,g.ceil);$('n').value=g.samples;$('rs').value=g.hz;$('rp').value=g.poll;$('f').value=g.median?1:0;$('a').value=g.alpha;$('b').value=g.band;$('ct').value=g.contact;showEma(g)}
function showEma(g){$('ema').textContent='EMA '+(g.ema?'ON':'OFF');$('ema').className='tg'+(g.ema?' on':'');$('ema').setAttribute('aria-checked',g.ema)}
async function post(path,q){try{const r=await fetch(path+'?'+q,{method:'POST'});if(!r.ok)throw new Error(await r.text());if(path=='/settings')hist.forEach(s=>s.length=0);pageEvent(path.slice(1)+' sent: '+q);return true}catch(e){pageEvent(path.slice(1)+' FAILED: '+q+' '+(e.message||''));return false}}
$('apply').onclick=async()=>{if(await post('/settings','mode='+$('m').value+'&ceil='+$('c').value+'&n='+$('n').value+'&median='+$('f').value+'&band='+$('b').value+'&contact='+$('ct').value))init=false};
$('rapply').onclick=async()=>{const a=await post('/settings','hz='+$('rs').value+'&poll='+$('rp').value);const b=await post('/motion','imuhz='+$('ri').value);if(a)init=false;if(b)minit=false};
$('ema').onclick=()=>cur&&post('/settings','ema='+(cur.ema?0:1)+'&alpha='+$('a').value);
$('a').onchange=()=>cur&&cur.ema&&post('/settings','alpha='+$('a').value);
$('cmb').onclick=()=>{comb=!comb;$('cmb').textContent='COMBINE '+(comb?'ON':'OFF');$('cmb').className='tg'+(comb?' on':'');$('cmb').setAttribute('aria-checked',comb);hist.forEach(s=>s.length=0);pageEvent('combine '+(comb?'on':'off'))};
$('chk').onclick=()=>post('/check','run=1');
$('base').onclick=()=>post('/baseline','action=capture');$('baseClr').onclick=()=>post('/baseline','action=clear');
function tagOf(d,c,sat){if(!c.valid)return['NO READING','t-bad'];
if(d.cfg.mode==0)return sat?['FREE · NO RETURN PATH','t-ok']:['RETURN PATH','t-cy'];
if(c.b>0){const p=(c.v-c.b)/c.b*100;return p>=d.cfg.contact?['CONTACT','t-cy']:p>d.cfg.band?['SHIFT','t-amb']:p<-d.cfg.band?['BELOW BASE','t-mut']:['FREE','t-ok']}
return sat?['AT TIMEOUT','t-amb']:['NO BASELINE','t-mut']}
function setMotionUi(c){$('mff').value=c.ff;$('mffms').value=c.ffms;$('mimp').value=c.imp;$('mjkt').value=c.jerk;$('mrash').value=c.rash;$('mrashms').value=c.rashms;$('ri').value=c.imuhz}
$('mapply').onclick=async()=>{if(await post('/motion','ff='+$('mff').value+'&ffms='+$('mffms').value+'&imp='+$('mimp').value+'&jerk='+$('mjkt').value+'&rash='+$('mrash').value+'&rashms='+$('mrashms').value))minit=false};
$('mclr').onclick=()=>post('/motion','clear=1');
function drawM(){const c=$('mch'),x=c.getContext('2d'),w=c.width,h=c.height,now=Date.now();x.clearRect(0,0,w,h);if(!mlast)return;
const g=mlast.cfg,p=mhist.filter(q=>now-q.t<=SPAN);let mx=Math.max(2,g.imp/10*1.25);p.forEach(q=>mx=Math.max(mx,q.hi*1.05));
const X=t=>w-(now-t)/SPAN*w,Y=v=>h-v/mx*h;x.setLineDash([4,4]);x.lineWidth=1;x.strokeStyle='#5a5a52';
[[1,'1 g'],[g.ff/1000,'free fall'],[g.imp/10,'impact']].forEach(l=>{x.beginPath();x.moveTo(0,Y(l[0]));x.lineTo(w,Y(l[0]));x.stroke();x.fillStyle='#b1b1a8';x.font='11px Arial';x.fillText(l[1]+' '+l[0].toFixed(2),w-110,Y(l[0])-3)});x.setLineDash([]);
if(p.length<2)return;x.globalAlpha=.35;x.fillStyle='#e2bf29';x.beginPath();p.forEach((q,i)=>i?x.lineTo(X(q.t),Y(q.hi)):x.moveTo(X(q.t),Y(q.hi)));for(let i=p.length-1;i>=0;i--)x.lineTo(X(p[i].t),Y(p[i].lo));x.fill();x.globalAlpha=1;
x.strokeStyle='#77ccda';x.lineWidth=2;x.beginPath();p.forEach((q,i)=>i?x.lineTo(X(q.t),Y(q.r)):x.moveTo(X(q.t),Y(q.r)));x.stroke();
x.fillStyle='#b1b1a8';x.font='11px Arial';x.fillText(mx.toFixed(1)+' g',4,12);x.fillText('0 g',4,h-4)}
function handleImu(m){mlast=m;mcfgs[m.rev]=m.cfg;if(!minit){setMotionUi(m.cfg);minit=true}const now=Date.now();
$('mst').textContent=MSN[m.st];$('mst').className='n '+MCL[m.st];
$('mbox').style.borderColor=m.fall?'var(--bad)':'';$('mbox').style.borderWidth=m.fall?'2px':'';
$('minfo').textContent=m.fall?'free fall '+m.fallFf+' ms'+(m.fallPeak>0?', impact '+m.fallPeak.toFixed(1)+' g':'')+', '+(m.fallAgo/1000).toFixed(0)+' s ago. Stays until cleared.':m.ok?'':'Check wiring: VCC 3V3, GND, SDA GPIO21, SCL GPIO22.';
$('mmag').textContent=m.ok?m.mag.toFixed(2):'-';$('mmn').textContent=m.n?m.mn.toFixed(2):'-';$('mmx').textContent=m.n?m.mx.toFixed(2):'-';$('mrms').textContent=m.ok?m.rms.toFixed(2):'-';$('mjk').textContent=m.n?m.jk.toFixed(0):'-';
$('mxyz').textContent=m.ok?[m.ax,m.ay,m.az].map(v=>v.toFixed(2)).join(' '):'-';m.cnt.forEach((v,i)=>$('mc'+i).textContent=v);
$('mrate').textContent=m.ok?m.rate+' samples/s · FIFO overflows '+m.ovf+' · WHO_AM_I 0x'+m.who.toString(16).toUpperCase():'sensor not found';
if(m.n)mhist.push({t:now,lo:m.mn,hi:m.mx,r:m.rms});while(mhist.length&&now-mhist[0].t>SPAN)mhist.shift();drawM();
mrow=[MSN[m.st],m.n?m.mn.toFixed(3):'',m.n?m.mx.toFixed(3):'',m.ok?m.rms.toFixed(3):'',m.n?m.jk.toFixed(1):'',m.fall?1:0,m.n]}
function showSys(d){const s=d.sys;if(!s)return;const ru=s.ht?Math.round((s.ht-s.hf)*100/s.ht):0;
$('sys').innerHTML=(s.ds?'idle sockets dropped '+s.ds+' · ':'')+'CPU0 (Wi-Fi) '+pcb(s.c0)+' · CPU1 (sensing, web) '+pcb(s.c1)+' · lanyard sampling '+s.sn.toFixed(1)+'% · RAM '+pcb(ru)+' used, '+(s.hf/1024).toFixed(0)+' of '+(s.ht/1024).toFixed(0)+' KB free, lowest '+(s.hm/1024).toFixed(0)+' KB'+(s.ok?'':' · CPU load unavailable (idle hooks not registered)')}
// Approximate 1-cell Li-ion state of charge from voltage (rested cell; under load it reads lower).
const LI=[[4.20,100],[4.10,90],[4.00,80],[3.90,65],[3.80,50],[3.70,35],[3.60,20],[3.50,10],[3.40,5],[3.30,0]];
function liPct(v){if(v>=LI[0][0])return 100;for(let k=1;k<LI.length;k++)if(v>=LI[k][0]){const a=LI[k-1],b=LI[k];return b[1]+(v-b[0])/(a[0]-b[0])*(a[1]-b[1])}return 0}
function showBat(d){const b=d.bat,el=$('bat');if(!b){el.textContent='BAT -';el.className='bat na';batV='';return}
if(b.pin<0||!b.ok){el.textContent=b.pin<0?'BAT off':'BAT no reading';el.className='bat na';batV='';return}
batV=b.v.toFixed(3);el.textContent='BAT '+b.v.toFixed(2)+' V · ~'+liPct(b.v).toFixed(0)+'%';el.className='bat '+(b.v<b.cr?'cr':b.v<b.lo?'lo':'ok')}
function showRates(d){const fm=d.cfg.samples*1000/d.cfg.hz,r20=fm%20,hum=r20>0.01&&r20<19.99;
$('rinfo').textContent='Frame '+d.cfg.samples+' samples ÷ '+d.cfg.hz+'/s = '+fm.toFixed(1)+' ms ('+(1000/fm).toFixed(1)+' frames/s per input) · lanyard target '+(d.cfg.hz*d.ch.length)+' samples/s total, measured '+d.sps+' · motion '+(d.imu?d.imu.cfg.imuhz:'-')+'/s · page every '+d.cfg.poll+' ms'+(hum?' · frame is not a multiple of 20 ms, 50 Hz hum is not averaged out':'')}
function handle(d){fw=d.fw;cur=d.cfg;cfgs[d.rev]=d.cfg;pollMs=d.cfg.poll||200;if(CH.length!=d.ch.length)build(d.ch.length,d.pins);if(d.rev!==lastRev){snap.length=0;lastRev=d.rev}if(d.imu)handleImu(d.imu);if(!init){setUi(d.cfg);init=true}else showEma(d.cfg);
showSys(d);showRates(d);showBat(d);
if(prevUp!==null&&d.up<prevUp)pageEvent('device restarted (uptime went back)');
const dt=prevUp===null?0:d.up-prevUp;prevUp=d.up;
d.ev.forEach(e=>{if(e[0]>evLast){evs.push({src:'dev',ms:e[1],text:e[2]});evLast=e[0]}});if(d.ev.length)showEv();
const now=Date.now(),sms=now-t0,fall=d.cfg.mode==0,deltas=[],sats=[],rets=[];
const cmb=comb&&!fall,cIdx=d.ch.map((c,i)=>i).filter(i=>d.ch[i].valid),cIdx2=cIdx.filter(i=>d.ch[i].af>0);
const cAvg=(f,ix)=>ix.length?ix.reduce((a,i)=>a+d.ch[i][f],0)/ix.length:null,cV=cAvg('v',cIdx);
d.ch.forEach((c,i)=>{const ok=c.af>0,sat=c.valid&&c.v>=d.cfg.ceil*d.mhz-0.5;sats.push(sat);
$('v'+i).textContent=!c.valid?'-':(cmb&&cV!=null)?cV.toFixed(2):(sat&&fall)?'NO FALL':c.v.toFixed(2);$('us'+i).textContent=!c.valid?'-':(cmb&&cV!=null)?(cV/d.mhz).toFixed(2):(c.v/d.mhz).toFixed(2);$('own'+i).textContent=!c.valid?'-':(sat&&fall)?'no fall':c.v.toFixed(2);$('dlb'+i).textContent=fall?'return path':'Δ from baseline';
const r=fall&&c.valid&&!sat?retOhm(d,c):null;rets.push(r);
$('bl'+i).textContent=c.b>0?c.b.toFixed(1)+(c.g!==1?' (gain '+c.g.toFixed(4)+')':''):'-';$('pp'+i).textContent=c.valid?c.p2p:'-';
let dp=null;if(fall){$('d'+i).textContent=!c.valid?'-':sat?'none':'≈ '+fmtR(r);$('d'+i).className='dl'+(r==null?'':' t-cy')}
else if(c.valid&&c.b>0){dp=(c.v-c.b)/c.b*100;$('d'+i).textContent=(dp>0?'+':'')+dp.toFixed(1)+'%';$('d'+i).className='dl '+(dp>=d.cfg.contact?'t-cy':Math.abs(dp)<=d.cfg.band?'t-ok':'t-amb')}else{$('d'+i).textContent='-';$('d'+i).className='dl'}deltas.push(dp);
const tg=tagOf(d,c,sat);$('tag'+i).textContent=tg[0];$('tag'+i).className='tag '+tg[1];
const tp=c.as?c.at/c.as*100:0;$('to'+i).textContent=c.at+'/'+c.as+' ('+tp.toFixed(0)+'%)';$('to'+i).className=fall?'t-mut':tp>=50?'t-cy':tp>0?'t-amb':'t-ok';
if(dt>0)$('hz'+i).textContent=(c.af*1000/dt).toFixed(1);
if(ok){if(cmb&&cIdx2.length)hist[i].push({t:now,lo:cAvg('mn',cIdx2),hi:cAvg('mx',cIdx2),avg:cAvg('avg',cIdx2)});else hist[i].push({t:now,lo:c.mn,hi:c.mx,avg:c.avg});}while(hist[i].length&&now-hist[i][0].t>SPAN)hist[i].shift();
if(!full)rows.push([sms,d.up,i,PINS[i],MODES[d.cfg.mode],c.valid?c.v.toFixed(3):'',c.valid?c.f.toFixed(3):'',c.valid?(c.v/d.mhz).toFixed(4):'',c.valid?1:0,c.b>0?c.b.toFixed(3):'',dp==null?'':dp.toFixed(2),tg[0],ok?c.mn.toFixed(3):'',ok?c.mx.toFixed(3):'',ok?c.avg.toFixed(3):'',c.af,c.as,c.at,c.p2p,d.rev,lat.toFixed(0),r==null?'':r.toFixed(0),c.g.toFixed(5),cmb&&cV!=null?cV.toFixed(3):'',...(mrow||['','','','','','','']),d.sys?d.sys.c0:'',d.sys?d.sys.c1:'',d.sys?d.sys.hf:'',batV])});
// Stability over 2 s. In the RISE modes any shift shared by all channels is removed first: each channel is compared
// with the median of the others. In FALL mode each channel is judged on its own. In both, spread = 10th-90th percentile (ignores single-update spikes). STEADY < 1%, SLIGHT DRIFT < 10%, otherwise
// FLUCTUATING for a channel that is (or within 2 s was) in contact; while only another channel is in contact the
// leftover movement shows as COMMON SHIFT.
if(d.ch.every(c=>c.af>0))snap.push({t:now,v:d.ch.map(c=>c.avg)});while(snap.length&&now-snap[0].t>STAB)snap.shift();
deltas.forEach((x,i)=>{if(x!=null&&x>=d.cfg.contact)lastContact[i]=now});
CH.forEach(i=>{const el=$('st'+i);if(snap.length<2){el.textContent='collecting';el.className='t-mut';return}
const B=CH.map(j=>d.ch[j].b>0?d.ch[j].b:snapMed(snap.map(s=>s.v[j]))||1);
const own=snap.map(s=>{const r=s.v.map((x,j)=>x/B[j]),o=r.filter((_,j)=>j!=i);return (r[i]-(fall||!o.length?1:snapMed(o)))*100});
own.sort((a,b)=>a-b);const q=f=>own[Math.min(own.length-1,Math.round(f*(own.length-1)))],pc=q(.9)-q(.1);
const mine=now-lastContact[i]<=STAB,other=CH.some(j=>j!=i&&now-lastContact[j]<=STAB);
const lab=pc<1?'STEADY':pc<10?'SLIGHT DRIFT':(mine||!other)?'FLUCTUATING':'COMMON SHIFT';
el.textContent=lab+' · ±'+(pc/2).toFixed(1)+'% own';el.className=lab=='STEADY'?'t-ok':lab=='FLUCTUATING'?'t-bad':'t-amb'});
const el=$('indep');
if(!d.ch.every(c=>c.valid)){el.textContent='Waiting for readings…';el.className='indep'}
else if(fall){const on=CH.filter(i=>rets[i]!=null);el.textContent=on.length?'Return path: '+on.map(i=>'CH'+i+' ≈ '+fmtR(rets[i])).join(', '):'No return path on any input (all free)';el.className='indep '+(on.length?'t-cy':'t-ok')}
else if(deltas.every(x=>x!=null)){const on=[],off=[];deltas.forEach((x,i)=>(x>=d.cfg.contact?on:off).push({i,x}));
const offMax=off.length?Math.max(...off.map(o=>o.x)):null,onMin=on.length?Math.min(...on.map(o=>o.x)):null;
if(!on.length){el.textContent=offMax>d.cfg.band?'No contact · shift up to +'+offMax.toFixed(1)+'% (limit '+d.cfg.contact+'%)':'All inputs free (max '+Math.max(...deltas.map(Math.abs)).toFixed(1)+'%)';el.className='indep '+(offMax>d.cfg.band?'t-amb':'t-ok')}
else{const m=offMax==null?null:onMin-offMax;el.textContent='CONTACT: '+on.map(o=>'CH'+o.i+' +'+o.x.toFixed(1)+'%').join(', ')+(offMax==null?'':' · others ≤ '+(offMax>0?'+':'')+offMax.toFixed(1)+'% · margin '+m.toFixed(1)+'%');el.className='indep '+(m==null||m>=d.cfg.contact/2?'t-ok':'t-bad')}}
else{el.textContent='Capture a baseline with all hooks free, then touch one hook to earth.';el.className='indep'}
if(rows.length>=MAXROWS&&!full){full=true;pageEvent('log full ('+MAXROWS+' rows); download and clear')}
draw();upc++;if(now-upStamp>=1000){ups=upc*1000/(now-upStamp);upc=0;upStamp=now}
$('chartHint').textContent='Last 20 s in CPU cycles ('+d.mhz+' per µs): min to max band and mean per update.';
$('live').textContent='LIVE · '+MNAME[d.cfg.mode]+' · '+ups.toFixed(1)+' updates/s · '+lat.toFixed(0)+' ms · '+(d.sps/1000).toFixed(1)+'k samples/s · up '+(d.up/1000).toFixed(0)+' s';
$('logInfo').textContent=rows.length.toLocaleString()+' rows · '+evs.length+' events · '+slow+' retried polls · session '+(sms/60000).toFixed(1)+' min · '+fw}
// One failed or slow poll is retried at once and not reported. "connection lost" is logged only after 3 failures
// in a row (the board then really is unreachable); the reconnect line says how long it was gone.
async function tick(){const s=performance.now();let ok=false;try{const ac=new AbortController(),to=setTimeout(()=>ac.abort(),Math.max(3000,pollMs*2));
const r=await fetch('/data?ev='+evLast,{cache:'no-store',signal:ac.signal});const d=await r.json();clearTimeout(to);lat=performance.now()-s;ok=true;
if(fails>0&&online===true)slow++;fails=0;
if(online!==true){if(online===false)pageEvent('connected again after '+((Date.now()-lostAt)/1000).toFixed(1)+' s');else pageEvent('connected');online=true;$('conn').className='dot on'}handle(d)}
catch(e){fails++;if(fails>=3&&online!==false){online=false;lostAt=Date.now()-(performance.now()-s);$('conn').className='dot';$('live').textContent='OFFLINE · retrying';pageEvent('connection lost (3 polls failed)')}}
setTimeout(tick,ok?Math.max(0,pollMs-(performance.now()-s)):(fails<3?50:500))}
$('dl').onclick=()=>{const p=['# direct-sense session log\n# firmware,'+fw+'\n# pins,'+PINS.map((x,i)=>'ch'+i+'=gpio'+x).join(';')+'\n# session_start,'+new Date(t0).toISOString()+'\n# downloaded,'+new Date().toISOString()+'\n'];
Object.keys(cfgs).forEach(k=>{const g=cfgs[k];p.push('# settings_rev,'+k+',mode='+MODES[g.mode]+';timeout_us='+g.ceil+';idle_inputs=released_all_discharged;samples='+g.samples+';sample_hz='+g.hz+';frame_ms='+(g.samples*1000/g.hz).toFixed(1)+';poll_ms='+g.poll+';filter='+(g.median?'median':'mean')+';ema='+(g.ema?'on':'off')+';alpha_pct='+g.alpha+';band_pct='+g.band+';contact_pct='+g.contact+';node_pf='+g.cpf+';fall_k_pct='+g.fk+'\n')});
Object.keys(mcfgs).forEach(k=>{const g=mcfgs[k];p.push('# motion_rev,'+k+',free_fall_g='+g.ff/1000+';free_fall_ms='+g.ffms+';impact_g='+g.imp/10+';rapid_gps='+g.jerk+';rash_rms_g='+g.rash/100+';rash_ms='+g.rashms+';rate_hz='+g.imuhz+';range_g=16\n')});
evs.forEach(e=>p.push('# event,'+e.src+','+e.ms+','+e.text.replace(/[,\n]/g,';')+'\n'));
p.push('session_ms,device_ms,channel,gpio,mode,value_cycles,frame_value_cycles,value_us,valid,baseline,delta_pct,state,interval_min,interval_max,interval_mean,frames,samples,at_ceiling,p2p_last_frame,settings_rev,latency_ms,return_ohm_est,gain,combined_cycles,motion_state,accel_min_g,accel_max_g,movement_rms_g,change_max_gps,fall_alert,accel_samples,cpu0_pct,cpu1_pct,heap_free,battery_v\n');
for(let i=0;i<rows.length;i+=5000)p.push(rows.slice(i,i+5000).map(r=>r.join(',')).join('\n')+'\n');
const a=document.createElement('a');a.href=URL.createObjectURL(new Blob(p,{type:'text/csv'}));a.download='direct_session_'+new Date(t0).toISOString().replace(/[:.]/g,'-')+'.csv';a.click();setTimeout(()=>URL.revokeObjectURL(a.href),5000)};
$('clr').onclick=()=>{if(confirm('Clear the session log?')){rows=[];evs=[];full=false;t0=Date.now();pageEvent('log cleared');showEv()}};
pageEvent('session started');tick();
</script></body></html>
)rawliteral";

void handleData(){
  uint32_t since=server.hasArg("ev")?(uint32_t)server.arg("ev").toInt():0;
  String j;j.reserve(2000+300*CHANNELS);
  j="{\"fw\":\"";j+=FIRMWARE_VERSION;j+="\",\"up\":";j+=(uint32_t)millis();
  j+=",\"sps\":";j+=samplesPerSec;j+=",\"rev\":";j+=settingsRev;j+=",\"mhz\":";j+=cyclesPerUs;
  j+=",\"pins\":[";for(uint8_t i=0;i<CHANNELS;i++){if(i)j+=',';j+=(uint32_t)LANYARD_PINS[i];}
  j+="],\"cfg\":{\"mode\":";j+=(uint32_t)cfg.mode;j+=",\"ceil\":";j+=(uint32_t)cfg.ceilUs;j+=",\"samples\":";j+=(uint32_t)cfg.samples;
  j+=",\"hz\":";j+=(uint32_t)cfg.sampleHz;j+=",\"poll\":";j+=(uint32_t)cfg.pollMs;
  j+=",\"median\":";j+=cfg.median?"true":"false";j+=",\"ema\":";j+=cfg.emaOn?"true":"false";j+=",\"alpha\":";j+=(uint32_t)cfg.alphaPct;
  j+=",\"band\":";j+=(uint32_t)cfg.bandPct;j+=",\"contact\":";j+=(uint32_t)cfg.contactPct;
  j+=",\"cpf\":";j+=(uint32_t)NODE_PF;j+=",\"fk\":";j+=(uint32_t)FALL_K_PCT;j+="},\"ch\":[";
  for(uint8_t i=0;i<CHANNELS;i++){
    Channel& c=chans[i];
    if(i)j+=',';
    j+="{\"valid\":";j+=c.valid?"true":"false";j+=",\"v\":";j+=String(c.value,3);j+=",\"f\":";j+=String(applyGain(i,c.frameValue),3);
    j+=",\"b\":";j+=String(baseline[i],3);j+=",\"g\":";j+=String(gain[i],5);
    j+=",\"p2p\":";j+=(uint32_t)(c.p2p*gain[i]+0.5f);j+=",\"af\":";j+=c.aggFrames;j+=",\"as\":";j+=c.aggSamples;j+=",\"at\":";j+=c.aggTimeouts;
    j+=",\"mn\":";j+=String(c.aggMin,3);j+=",\"mx\":";j+=String(c.aggMax,3);j+=",\"avg\":";j+=String(c.aggFrames?c.aggSum/c.aggFrames:0.0,3);j+='}';
    c.aggFrames=c.aggSamples=c.aggTimeouts=0;c.aggSum=0;c.aggMin=c.aggMax=0;
  }
  {
    uint32_t now=millis();
    j+="],\"imu\":{\"ok\":";j+=imu.present?"true":"false";j+=",\"who\":";j+=(uint32_t)imu.who;j+=",\"rate\":";j+=imu.rate;j+=",\"ovf\":";j+=imu.overflows;
    j+=",\"n\":";j+=imu.aggN;j+=",\"mn\":";j+=String(imu.aggMin,3);j+=",\"mx\":";j+=String(imu.aggMax,3);j+=",\"jk\":";j+=String(imu.aggJerk,1);
    j+=",\"mag\":";j+=String(imu.mag,3);j+=",\"rms\":";j+=String(imu.rms,3);j+=",\"ax\":";j+=String(imu.ax,3);j+=",\"ay\":";j+=String(imu.ay,3);j+=",\"az\":";j+=String(imu.az,3);
    j+=",\"st\":";j+=(uint32_t)motionState();j+=",\"fall\":";j+=imu.fallLatched?"true":"false";
    j+=",\"fallAgo\":";j+=imu.fallLatched?(uint32_t)(now-imu.fallAt):0u;j+=",\"fallFf\":";j+=imu.fallFfMs;j+=",\"fallPeak\":";j+=String(imu.fallPeak,2);
    j+=",\"cnt\":[";j+=imu.nFreeFall;j+=',';j+=imu.nImpact;j+=',';j+=imu.nFall;j+=',';j+=imu.nRapid;j+=',';j+=imu.nRash;
    j+="],\"rev\":";j+=motionRev;j+=",\"cfg\":{\"ff\":";j+=(uint32_t)mcfg.ffMilliG;j+=",\"ffms\":";j+=(uint32_t)mcfg.ffMs;j+=",\"imp\":";j+=(uint32_t)mcfg.impactDeciG;
    j+=",\"jerk\":";j+=(uint32_t)mcfg.jerkGps;j+=",\"rash\":";j+=(uint32_t)mcfg.rashCentiG;j+=",\"rashms\":";j+=(uint32_t)mcfg.rashMs;
    j+=",\"imuhz\":";j+=(uint32_t)mcfg.imuHz;j+="}}";
    imu.aggN=0;
  }
  j+=",\"sys\":{\"ok\":";j+=idleHooksOk?"true":"false";j+=",\"c0\":";j+=(uint32_t)cpuPct[0];j+=",\"c1\":";j+=(uint32_t)cpuPct[1];
  j+=",\"sn\":";j+=String(sensePct,1);j+=",\"ht\":";j+=(uint32_t)ESP.getHeapSize();j+=",\"hf\":";j+=(uint32_t)ESP.getFreeHeap();
  j+=",\"hm\":";j+=(uint32_t)ESP.getMinFreeHeap();j+=",\"ds\":";j+=server.droppedIdle;j+='}';
  j+=",\"bat\":{\"ok\":";j+=battOk?"true":"false";j+=",\"v\":";j+=String(battV,3);j+=",\"lo\":";j+=String(BATT_LOW_V,2);j+=",\"cr\":";j+=String(BATT_CRIT_V,2);j+=",\"pin\":";j+=BATT_PIN;j+='}';
  j+=",\"ev\":[";
  uint32_t first=eventCount>EVENT_SLOTS?eventCount-EVENT_SLOTS+1:1;
  if(since+1>first)first=since+1;
  for(uint32_t id=first;id<=eventCount;id++){
    const Event& e=events[(id-1)%EVENT_SLOTS];
    if(id!=first)j+=',';
    j+='[';j+=e.id;j+=',';j+=e.ms;j+=",\"";j+=e.text;j+="\"]";
  }
  j+="]}";
  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json",j);
}

// How many different mains (50 Hz) phases the samples of one input land on. 50/s gives 1: every sample sees the same
// point of the hum, which then shows as a slow swing instead of averaging out.
uint32_t humPhases(uint32_t hz){uint32_t a=hz,b=50;while(b){uint32_t t=a%b;a=b;b=t;}return hz/a;}
bool argInRange(const char* name,long lo,long hi,long& out){
  String s=server.arg(name);if(!s.length()||s.length()>6)return false;
  for(unsigned i=0;i<s.length();i++)if(s[i]<'0'||s[i]>'9')return false;
  out=s.toInt();return out>=lo&&out<=hi;
}
void handleSettings(){
  Settings next=cfg;long v;
  const char* bad=nullptr;
  if(server.hasArg("mode")){if(argInRange("mode",0,2,v)){if(v!=next.mode){next.mode=v;next.ceilUs=CEIL_DEFAULT_US[v];}}else bad="mode must be 0 (fall), 1 (rise external) or 2 (rise internal)";}
  if(server.hasArg("ceil")){if(argInRange("ceil",20,2000,v))next.ceilUs=v;else bad="timeout must be 20-2000 us";}
  if(server.hasArg("n")){if(argInRange("n",1,MAX_SAMPLES,v))next.samples=v;else bad="n must be 1-64";}
  if(server.hasArg("hz")){if(argInRange("hz",25,1600,v)&&(uint32_t)v*CHANNELS<=MAX_TOTAL_SPS&&humPhases(v)>=4)next.sampleHz=v;else bad="hz must be 25-1600 per input, at most 6400 for all inputs together, and give at least 4 points per 20 ms mains cycle (200, 400, 800, 1600 are fine; 25, 50, 100 are not)";}
  if(server.hasArg("poll")){if(argInRange("poll",50,5000,v))next.pollMs=v;else bad="poll must be 50-5000 ms";}
  if(server.hasArg("median")){if(argInRange("median",0,1,v))next.median=v;else bad="median must be 0 or 1";}
  if(server.hasArg("ema")){if(argInRange("ema",0,1,v))next.emaOn=v;else bad="ema must be 0 or 1";}
  if(server.hasArg("alpha")){if(argInRange("alpha",1,100,v))next.alphaPct=v;else bad="alpha must be 1-100";}
  if(server.hasArg("band")){if(argInRange("band",1,100,v))next.bandPct=v;else bad="band must be 1-100";}
  if(server.hasArg("contact")){if(argInRange("contact",1,1000,v))next.contactPct=v;else bad="contact must be 1-1000";}
  if(bad){server.send(400,"text/plain",bad);return;}
  bool measurementChanged=next.mode!=cfg.mode||next.ceilUs!=cfg.ceilUs||next.samples!=cfg.samples||next.sampleHz!=cfg.sampleHz||next.median!=cfg.median;
  cfg=next;settingsRev++;
  if(measurementChanged){applyPinMode();resetReadings();} // EMA, band, contact and polling changes keep the readings running
  logEvent("rev %u: %s t/o=%uus n=%u %u/s %s ema=%s/%u%% poll=%ums",(unsigned)settingsRev,cfg.mode==MODE_FALL?"FALL":cfg.mode==MODE_RISE_EXT?"RISE ext":"RISE int",(unsigned)cfg.ceilUs,(unsigned)cfg.samples,(unsigned)cfg.sampleHz,cfg.median?"median":"mean",cfg.emaOn?"on":"off",(unsigned)cfg.alphaPct,(unsigned)cfg.pollMs);
  server.send(200,"application/json",String("{\"rev\":")+settingsRev+"}");
}

void handleMotion(){
  if(server.hasArg("clear")){
    bool was=imu.fallLatched;imu.fallLatched=false;imu.fallPeak=0;imu.fallFfMs=0;
    logEvent(was?"fall alert cleared from the page":"clear fall alert pressed (no alert was active)");
    server.send(200,"application/json","{\"ok\":true}");return;
  }
  MotionCfg next=mcfg;long v;const char* bad=nullptr;
  if(server.hasArg("ff")){if(argInRange("ff",100,900,v))next.ffMilliG=v;else bad="ff must be 100-900 milli-g";}
  if(server.hasArg("ffms")){if(argInRange("ffms",50,2000,v))next.ffMs=v;else bad="ffms must be 50-2000 ms";}
  if(server.hasArg("imp")){if(argInRange("imp",15,160,v))next.impactDeciG=v;else bad="imp must be 15-160 (tenths of g)";}
  if(server.hasArg("jerk")){if(argInRange("jerk",5,2000,v))next.jerkGps=v;else bad="jerk must be 5-2000 g/s";}
  if(server.hasArg("rash")){if(argInRange("rash",5,400,v))next.rashCentiG=v;else bad="rash must be 5-400 (hundredths of g)";}
  if(server.hasArg("rashms")){if(argInRange("rashms",200,10000,v))next.rashMs=v;else bad="rashms must be 200-10000 ms";}
  if(server.hasArg("imuhz")){if(argInRange("imuhz",50,200,v)&&(v==50||v==100||v==200))next.imuHz=v;else bad="imuhz must be 50, 100 or 200";}
  if(bad){server.send(400,"text/plain",bad);return;}
  bool rateChanged=next.imuHz!=mcfg.imuHz;
  mcfg=next;motionRev++;
  if(rateChanged&&imu.present){
    if(imuSetRate()){imuFifoReset();imuResetDetectors();}
    else imuLost("rate change failed");
  }
  logEvent("motion rev %u: %u/s, ff <%.2f g %u ms, impact >%.1f g, rapid >%u g/s, rash >%.2f g %u ms",(unsigned)motionRev,(unsigned)mcfg.imuHz,mcfg.ffMilliG/1000.0f,(unsigned)mcfg.ffMs,mcfg.impactDeciG/10.0f,(unsigned)mcfg.jerkGps,mcfg.rashCentiG/100.0f,(unsigned)mcfg.rashMs);
  server.send(200,"application/json",String("{\"rev\":")+motionRev+"}");
}

void handleBaseline(){
  String a=server.arg("action");
  if(a=="clear"){
    for(uint8_t i=0;i<CHANNELS;i++){baseline[i]=0;gain[i]=1.0f;Channel& c=chans[i];if(c.valid)c.value=c.raw;c.aggFrames=0;c.aggSum=0;c.aggMin=c.aggMax=0;}
    settingsRev++; // the page drops its stability history when this changes
    logEvent("baseline cleared, channel gains reset to 1");
  }
  else if(a=="capture"){
    char line[96];int at=0;uint32_t ceil=(uint32_t)cfg.ceilUs*cyclesPerUs;
    bool usable[CHANNELS];float sum=0;uint8_t nUse=0;
    for(uint8_t i=0;i<CHANNELS;i++){
      // A channel sitting at the timeout has no usable free value, so it gets no baseline and no gain.
      usable[i]=chans[i].valid&&chans[i].raw>0&&chans[i].raw<ceil-0.5f;
      if(usable[i]){sum+=chans[i].raw;nUse++;}
    }
    float ref=nUse?sum/nUse:0;
    bool norm=cfg.mode!=MODE_FALL&&nUse>0; // FALL is never scaled
    for(uint8_t i=0;i<CHANNELS;i++){
      Channel& c=chans[i];
      gain[i]=(norm&&usable[i])?ref/c.raw:1.0f;
      baseline[i]=usable[i]?(norm?ref:c.raw):0;
      if(c.valid)c.value=applyGain(i,c.raw);
      c.aggFrames=0;c.aggSum=0;c.aggMin=c.aggMax=0; // drop the unscaled readings gathered since the last poll
      if(at<(int)sizeof(line)-1)at+=snprintf(line+at,sizeof(line)-at," %.1f",baseline[i]);
    }
    settingsRev++;
    logEvent("baseline:%s",line);
    if(norm){
      at=0;line[0]=0;
      for(uint8_t i=0;i<CHANNELS&&at<(int)sizeof(line)-1;i++)at+=snprintf(line+at,sizeof(line)-at," %.4f",gain[i]);
      logEvent("channels equalised to %.1f cycles, gains:%s",ref,line);
    }
  }else{server.send(400,"text/plain","action must be capture or clear");return;}
  server.send(200,"application/json","{\"ok\":true}");
}

const char* resetReasonText(){
  switch(esp_reset_reason()){
    case ESP_RST_POWERON:return "power on";
    case ESP_RST_EXT:return "reset pin";
    case ESP_RST_SW:return "software restart";
    case ESP_RST_PANIC:return "crash";
    case ESP_RST_INT_WDT:case ESP_RST_TASK_WDT:case ESP_RST_WDT:return "watchdog";
    case ESP_RST_BROWNOUT:return "brownout";
    case ESP_RST_DEEPSLEEP:return "deep sleep wake";
    default:return "other";
  }
}

// Battery: 16 calibrated ADC reads once a second (about 0.3 ms), lightly filtered. Not on the timing path.
void battService(){
  static uint32_t last=0;
  if(BATT_PIN<0||millis()-last<BATT_READ_MS)return;
  last=millis();
  uint32_t mv=0;for(uint8_t k=0;k<16;k++)mv+=analogReadMilliVolts(BATT_PIN);
  float v=mv/16.0f/1000.0f*BATT_DIVIDER*BATT_CAL;
  if(v<1.0f){if(battOk)logEvent("battery reading lost (GPIO%d below 0.5 V): divider not fitted?",BATT_PIN);battOk=false;return;}
  battV=battOk?battV+0.3f*(v-battV):v;
  if(!battOk)logEvent("battery %.2f V",battV);
  battOk=true;
  uint8_t lvl=battV<BATT_CRIT_V?2:battV<BATT_LOW_V?1:0;
  if(lvl>battLevel){logEvent(lvl==2?"BATTERY CRITICAL: %.2f V":"battery low: %.2f V",battV);battLevel=lvl;}
  else if(lvl<battLevel&&battV>(battLevel==2?BATT_CRIT_V:BATT_LOW_V)+0.05f){logEvent("battery back to %.2f V",battV);battLevel=lvl;} // 50 mV hysteresis
}

// Once a second: samples/s, motion rate, CPU load per core, share of time in lanyard sampling.
void updateStats(){
  static uint32_t stampUs=0, idlePrev[2]={0,0};
  unsigned long now=millis();
  if(now-rateStamp<1000)return;
  uint32_t nowUs=micros();
  uint64_t el=(uint64_t)(nowUs-stampUs)*cyclesPerUs;
  samplesPerSec=totalSamples*1000/(now-rateStamp);totalSamples=0;
  imu.rate=imu.rateCount*1000/(now-rateStamp);imu.rateCount=0;rateStamp=now;
  if(el>0){
    for(uint8_t k=0;k<2;k++){
      uint32_t a=idleAcc[k],d=a-idlePrev[k];idlePrev[k]=a;
      float busy=100.0f-(float)d*100.0f/(float)el;
      cpuPct[k]=busy<0?0:busy>100?100:(uint8_t)(busy+0.5f);
    }
    sensePct=(float)senseCyc*100.0f/(float)el;if(sensePct>100)sensePct=100;
  }
  senseCyc=0;stampUs=nowUs;
  static uint8_t lastClients=0;uint8_t clients=WiFi.softAPgetStationNum();
  if(clients!=lastClients){logEvent("hotspot clients: %u",(unsigned)clients);lastClients=clients;}
  static uint32_t minHeap=UINT32_MAX;uint32_t heap=ESP.getFreeHeap();
  if(heap<20000&&heap<minHeap)logEvent("low heap: %u bytes",(unsigned)heap);
  if(heap<minHeap)minHeap=heap;
}

void setup(){
  Serial.begin(115200);
  cyclesPerUs=getCpuFrequencyMhz();
  initPinIo();
  applyPinMode();
  logEvent("boot %s, reset: %s, CPU %u MHz, %u inputs",FIRMWARE_VERSION,resetReasonText(),(unsigned)cyclesPerUs,(unsigned)CHANNELS);
  if(cyclesPerUs!=240)logEvent("CPU is not at 240 MHz: values scale with the clock. Set CPU Frequency to 240 MHz");
  for(uint8_t i=0;i<CHANNELS;i++)if(!pinUsable(LANYARD_PINS[i]))logEvent("CH%u: GPIO%u is not a usable sense pin (see the pin list in the sketch)",(unsigned)i,(unsigned)LANYARD_PINS[i]);
  idleHooksOk=esp_register_freertos_idle_hook_for_cpu(idleHook0,0)==ESP_OK;
  idleHooksOk=(esp_register_freertos_idle_hook_for_cpu(idleHook1,1)==ESP_OK)&&idleHooksOk;
  if(!idleHooksOk)logEvent("idle hooks not registered: CPU load will read wrong");
  wiringCheck();
  for(uint8_t i=0;i<CHANNELS;i++)if(LANYARD_PINS[i]==IMU_SDA||LANYARD_PINS[i]==IMU_SCL)logEvent("CH%u: GPIO%u is the MPU6050 I2C line. Move the lanyard input",(unsigned)i,(unsigned)LANYARD_PINS[i]);
  Wire.begin(IMU_SDA,IMU_SCL,400000);
  Wire.setTimeOut(20);
  if(BATT_PIN>=0){pinMode(BATT_PIN,INPUT);analogReadResolution(12);}
  for(uint8_t i=0;i<CHANNELS;i++)if(LANYARD_PINS[i]==BATT_PIN)logEvent("CH%u: GPIO%u is the battery input. Move one of them",(unsigned)i,(unsigned)LANYARD_PINS[i]);
  if(!imuInit())logEvent("MPU6050 not found at 0x68 on SDA GPIO%u / SCL GPIO%u. Retrying every 2 s",(unsigned)IMU_SDA,(unsigned)IMU_SCL);

  uint32_t chip=(uint32_t)(ESP.getEfuseMac()>>24)&0xFFFFFF;
  snprintf(hostName,sizeof(hostName),"sbox-direct-%06x",(unsigned)chip);
  char ssid[32];snprintf(ssid,sizeof(ssid),"SBox-Direct-%06x",(unsigned)chip);
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ssid);
  WiFi.setSleep(false);   // no modem sleep: replies leave at once

  httpUpdater.setup(&server,"/update");
  server.on("/",[](){server.sendHeader("Cache-Control","no-store");server.send_P(200,"text/html",INDEX_HTML);});
  server.on("/data",HTTP_GET,handleData);
  server.on("/settings",HTTP_POST,handleSettings);
  server.on("/baseline",HTTP_POST,handleBaseline);
  server.on("/motion",HTTP_POST,handleMotion);
  server.on("/check",HTTP_POST,[](){wiringCheck();server.send(200,"application/json","{\"ok\":true}");});
  server.onNotFound([](){server.send(404,"text/plain","Open http://192.168.4.1/");});
  server.begin();

  ArduinoOTA.setHostname(hostName);
  ArduinoOTA.onStart([](){otaBusy=true;logEvent("OTA update started");});
  ArduinoOTA.onEnd([](){otaBusy=false;});
  ArduinoOTA.onError([](ota_error_t e){otaBusy=false;logEvent("OTA error %u",(unsigned)e);});
  ArduinoOTA.begin(); // also starts mDNS
  MDNS.addService("http","tcp",80);
  rateStamp=millis();
  nextTickUs=micros();
  Serial.printf("%s ready: hotspot %s, http://192.168.4.1/\n",FIRMWARE_VERSION,ssid);
}

void loop(){
  ArduinoOTA.handle();
  if(otaBusy){delay(1);return;}
  server.handleClient();
  bool behind=serviceSensing();
  imuService();
  battService();
  serialStatus();
  updateStats();
  if(!behind)delay(1); // give the core back; samples that come due meanwhile are taken on wake
}

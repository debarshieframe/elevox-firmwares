#include <Arduino.h>
#line 1 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
// direct-esp32 v1.8: bench firmware for the lanyard inputs wired straight to ESP32 GPIO pins. No multiplexer.
// Target: ESP32-WROOM-32U (classic ESP32, external antenna). Arduino IDE board: "ESP32 Dev Module", 240 MHz.
// Replaces mux-test v1.9 (ESP8266 + 4051). The select lines, the channel lock and the A0/ADC mode are gone.
//
// v1.8:
//  - RISE and PASSIVE time every input in one round after a single shared discharge (FALL still charges one pin
//    at a time, so a second hook on the same metal is not a return path). At 400/s x 4 inputs that is 4x fewer
//    50 us waits and 4x fewer interrupt-off windows. GET /bench (Device tab) reports JSON and frame times.
//  - /data JSON is written into a static buffer (no Arduino String growth, no heap churn on every poll). Wi-Fi
//    SSID/IP strings are cached on connect. Loop sleep matches the next sample instead of always delaying 1 ms.
//
// v1.7:
//  - Page redesign (Workbench layout, light theme): live column + controls accordion with one apply bar, alert
//    banner, stale display when offline, bottom tabs for log / network / wiring / device. /data contract unchanged.
//  - /data: SSIDs and host names are JSON-escaped (an SSID with " or \ used to break the page). New fields
//    "baseAt" (millis of the last baseline capture, 0 = none) and "rst" (reset reason text).
//
// v1.6:
//  - Wi-Fi station: save SSID/password networks on the page, mark one as default (join on boot), serve the same
//    page on the STA IP so any device on that LAN can open it. Hotspot can stay on always, or turn off once STA is up.
//  - PASSIVE mode: pins are not driven HIGH or LOW; each sample is the pin level as-is (0 = LOW, 1 = HIGH).
//  - Removed COMBINE (page-side mean across channels) and channel gain / equalising at baseline capture.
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
// Four measurement modes. RISE/FALL values are times in CPU cycles (240 per microsecond); PASSIVE is 0 or 1:
//  RISE external (default): ALL pins driven LOW (empties the 200 pF), released together, then every pin is timed
//    in the same window until the 470k pull-up lifts it HIGH. More capacitance on the hook = longer. A metal path
//    from the hook back to board GND holds the pin LOW: the sample stops at the timeout and is counted as "at ceiling".
//  RISE internal: same, but with the ESP32's own pull-up (about 45k, differs pin to pin). Works with no 470k fitted.
//  FALL: pin driven HIGH for 50 us, then released. Count cycles until it reads LOW. A free hook never falls
//    (the 470k holds it HIGH) and stops at the timeout. With a metal return path the pin falls through the ID
//    resistor, so the time is about 0.8 x R x C and every ID resistor gives its own value.
//  PASSIVE: pin left undriven (high-Z input, no internal pull). Each sample is the instantaneous level: 0 = LOW, 1 = HIGH.
// CAPTURE BASELINE stores the current reading per channel (no equalising). CLEAR BASELINE, or changing mode,
//  timeout, samples, sampling rate or filter, clears those baselines.
// Interrupts are off on the sensing core for one sample only (at most the timeout). Wi-Fi runs on the other core.
// RISE/PASSIVE: one round times every input together. FALL: samples rotate ch0..chN. Frame value = median
// (default) or mean, float; optional EMA. Only OTA (Arduino OTA + /update) is kept.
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
#include <Preferences.h>
#include <Wire.h>
#include <stdarg.h>
#include "soc/gpio_reg.h"
#include "esp_system.h"
#include "esp_freertos_hooks.h"

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "This sketch is for the classic ESP32 (ESP32-WROOM-32U / 32E / 32D). Select board: ESP32 Dev Module."
#endif

// ---- types first (Arduino IDE writes its function prototypes above the first function) ----
enum Mode : uint8_t { MODE_FALL=0, MODE_RISE_EXT=1, MODE_RISE_INT=2, MODE_PASSIVE=3 };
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

const char* FIRMWARE_VERSION="direct-esp32-v1.8";
const int CHARGE_US=50;            // FALL: time the pin is held HIGH before release
const int DISCHARGE_US=50;         // RISE: all inputs driven LOW together for this long before each sample
const uint16_t CEIL_DEFAULT_US[4]={100,300,200,1}; // FALL, RISE external, RISE internal, PASSIVE (unused)
const uint8_t WIFI_SLOTS=5;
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
#error "This sketch needs arduino-esp32 core 3.x (Boards Manager: esp32 by Espressif Systems 3.0 or later)"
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
Preferences wifiPrefs;
char hostName[32];
char apSsid[32];
volatile bool otaBusy=false;
MotionCfg mcfg;
uint32_t motionRev=1;
ImuData imu;

// Saved Wi-Fi networks (NVS). Passwords stay on the device; the page never receives them back.
struct WifiNet { char ssid[33]; char pass[65]; };
WifiNet wifiNets[WIFI_SLOTS];
uint8_t wifiCount=0;
int8_t wifiDefault=-1;          // index into wifiNets, or -1
bool apKeepOn=true;             // true: SoftAP always; false: SoftAP off while STA is connected
bool apRunning=false;
bool staConnecting=false;
uint32_t staLastTryMs=0;
int8_t staTarget=-1;            // which saved network we are joining (-1 = none / ad-hoc connect)
wl_status_t staLastStatus=WL_IDLE_STATUS;
char cachedApIp[16]="192.168.4.1",cachedStaIp[16]="",cachedStaSsid[33]="";
bool cachedStaOk=false;
const char* rstText="other";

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
#line 249 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void logEvent(const char* fmt,...);
#line 267 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void initPinIo();
#line 281 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
bool pinUsable(uint8_t pin);
#line 288 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void parkChannel(uint8_t ch);
#line 292 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void applyPinMode();
#line 299 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void resetReadings();
#line 300 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
const char * modeName(uint8_t m);
#line 304 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
static uint32_t cycleCount();
#line 359 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void summarizeFrame(Channel& c);
#line 384 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void finishFrame(uint8_t i);
#line 397 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void storeSample(uint8_t ch,uint32_t cycles,uint32_t ceil);
#line 406 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void takeRound();
#line 429 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
bool serviceSensing();
#line 445 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void serialStatus();
#line 456 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void wiringCheck();
#line 480 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
bool imuWrite(uint8_t reg,uint8_t val);
#line 484 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
bool imuRead(uint8_t reg,uint8_t* buf,uint8_t n);
#line 491 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void imuFifoReset();
#line 493 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
uint8_t imuDlpf(uint16_t hz);
#line 494 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
bool imuSetRate();
#line 500 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void imuResetDetectors();
#line 503 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
bool imuInit();
#line 523 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void imuLost(const char* why);
#line 528 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void imuSample(float ax,float ay,float az);
#line 609 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void imuService();
#line 639 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
uint8_t motionState();
#line 656 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void jAdd(const char* s);
#line 657 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void jAddc(char c);
#line 658 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void jAddu(uint32_t v);
#line 659 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void jAddi(int v);
#line 660 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void jAddf(float v,int dec);
#line 667 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void jAddb(bool v);
#line 668 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void jEsc(const char* s);
#line 676 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
size_t buildDataJson(uint32_t since,bool consume);
#line 738 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void handleData();
#line 744 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void handleBench();
#line 776 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
uint32_t humPhases(uint32_t hz);
#line 777 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
bool argInRange(const char* name,long lo,long hi,long& out);
#line 782 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void handleSettings();
#line 803 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void handleMotion();
#line 828 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void handleBaseline();
#line 868 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
int8_t wifiFind(const char* ssid);
#line 873 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void wifiPersist();
#line 886 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void wifiLoad();
#line 901 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void wifiCacheIps();
#line 912 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void wifiStartAp();
#line 919 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void wifiStopAp();
#line 926 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void wifiBeginSta(const char* ssid,const char* pass,int8_t slot);
#line 934 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void wifiConnectSlot(int8_t i);
#line 938 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void wifiApplyApPolicy();
#line 946 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void wifiService();
#line 970 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
bool wifiSaveNet(const char* ssid,const char* pass);
#line 991 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void handleWifi();
#line 1055 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void battService();
#line 1071 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void updateStats();
#line 1097 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void setup();
#line 1151 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
void loop();
#line 249 "C:\\Users\\LENOVO\\Desktop\\Elevox\\direct_sense_esp32_v1_7\\direct_sense_esp32_v1_7.ino"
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
uint32_t baselineAtMs=0;  // millis() of the last capture, 0 = none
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
    baseline[i]=0;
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
    // The internal pull-up is on only in RISE internal. PASSIVE and FALL leave the pin high-Z (external pull-up only).
    pinMode(LANYARD_PINS[i],cfg.mode==MODE_RISE_INT?INPUT_PULLUP:INPUT);
    parkChannel(i);
  }
}
void resetReadings(){for(uint8_t c=0;c<CHANNELS;c++){chans[c]=Channel();baseline[c]=0;}nextChannel=0;nextTickUs=micros();}
const char* modeName(uint8_t m){
  return m==MODE_FALL?"FALL":m==MODE_RISE_EXT?"RISE ext":m==MODE_RISE_INT?"RISE int":m==MODE_PASSIVE?"PASSIVE":"?";
}

static inline __attribute__((always_inline)) uint32_t cycleCount(){
  uint32_t c;__asm__ __volatile__("rsr %0,ccount":"=a"(c));return c;
}
// Idle hooks, one per core. They return false so the idle task keeps looping (no wait-for-interrupt), which makes the
// gap between calls short while the core is idle and long while any other task or interrupt is running.
bool IRAM_ATTR idleHook0(){uint32_t c=cycleCount();uint32_t d=c-idleLast[0];idleLast[0]=c;if(d<IDLE_GAP_CYCLES)idleAcc[0]=idleAcc[0]+d;return false;}
bool IRAM_ATTR idleHook1(){uint32_t c=cycleCount();uint32_t d=c-idleLast[1];idleLast[1]=c;if(d<IDLE_GAP_CYCLES)idleAcc[1]=idleAcc[1]+d;return false;}

// The timing loops run from RAM so a flash cache miss cannot stretch a reading.
// RISE: empty ALL input nodes together, release ALL of them together, time every pin in the same window.
// Every node starts from 0 V every time, so the reading does not depend on what the other inputs were doing, and a
// metal or skin path between two hooks only adds capacitance (both ends rise together) instead of a path to GND.
// One shared discharge per round instead of one per pin: at 400/s x 4 inputs that is 20 ms/s of wait instead of 80.
uint32_t IRAM_ATTR sampleRiseAll(uint32_t ceil,uint32_t* out){
  REG_WRITE(GPIO_OUT_W1TC_REG,allMask[0]);REG_WRITE(GPIO_OUT1_W1TC_REG,allMask[1]);
  REG_WRITE(GPIO_ENABLE_W1TS_REG,allMask[0]);REG_WRITE(GPIO_ENABLE1_W1TS_REG,allMask[1]);
  delayMicroseconds(DISCHARGE_US);
  portDISABLE_INTERRUPTS();
  REG_WRITE(GPIO_ENABLE_W1TC_REG,allMask[0]);REG_WRITE(GPIO_ENABLE1_W1TC_REG,allMask[1]);
  uint32_t start=cycleCount(),now=start,pending=(1u<<CHANNELS)-1;
  while(pending&&(now-start<ceil)){
    now=cycleCount();
    uint32_t in0=*(volatile uint32_t*)GPIO_IN_REG,in1=*(volatile uint32_t*)GPIO_IN1_REG;
    for(uint8_t i=0;i<CHANNELS;i++){
      if(!(pending&(1u<<i)))continue;
      const PinIo& p=io[i];
      if(((p.bank?in1:in0)&p.mask)){out[i]=now-start;pending&=~(1u<<i);}
    }
  }
  uint32_t elapsed=now-start;
  for(uint8_t i=0;i<CHANNELS;i++)if(pending&(1u<<i))out[i]=elapsed;
  portENABLE_INTERRUPTS();
  return elapsed;
}
// FALL: charge ONE node HIGH, release it, time the fall through whatever path leads back to board GND.
// Other pins stay high-Z on their pull-ups, so a second hook on the same metal is not a return path.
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
// PASSIVE: do not drive the pins; report each level as-is (0 = LOW, 1 = HIGH).
void IRAM_ATTR samplePassiveAll(uint32_t* out){
  uint32_t in0=*(volatile uint32_t*)GPIO_IN_REG,in1=*(volatile uint32_t*)GPIO_IN1_REG;
  for(uint8_t i=0;i<CHANNELS;i++){
    const PinIo& p=io[i];
    out[i]=((p.bank?in1:in0)&p.mask)?1u:0u;
  }
}

void summarizeFrame(Channel& c){
  uint32_t* b=c.buf;uint8_t f=c.count;
  uint32_t lo=b[0],hi=b[0];
  if(cfg.median){
    for(uint8_t k=1;k<f;k++){uint32_t v=b[k];int j=k-1;while(j>=0&&b[j]>v){b[j+1]=b[j];j--;}b[j+1]=v;}
    lo=b[0];hi=b[f-1];
    c.frameValue=(f&1)?(float)b[f/2]:(b[f/2-1]+b[f/2])/2.0f;
  }else{
    uint64_t t=b[0];
    for(uint8_t k=1;k<f;k++){uint32_t v=b[k];if(v<lo)lo=v;if(v>hi)hi=v;t+=v;}
    c.frameValue=(float)t/f;
  }
  c.n=f;c.timeouts=c.sat;c.valid=true;
  c.aggSamples+=f;c.aggTimeouts+=c.sat;
  c.p2p=hi-lo;
  // EMA keeps tracking the frame value while off, so switching it on starts from the current reading.
  c.ema=(!cfg.emaOn||c.ema<0)?c.frameValue:c.ema+(cfg.alphaPct/100.0f)*(c.frameValue-c.ema);
  c.raw=cfg.emaOn?c.ema:c.frameValue;
  c.value=c.raw;
  if(!c.aggFrames){c.aggMin=c.aggMax=c.value;}
  if(c.value<c.aggMin)c.aggMin=c.value;
  if(c.value>c.aggMax)c.aggMax=c.value;
  c.aggSum+=c.value;c.aggFrames++;
}

void finishFrame(uint8_t i){
  Channel& c=chans[i];
  summarizeFrame(c);
  // One log line when a channel goes to, or leaves, "every sample stopped at the timeout" (not used in PASSIVE).
  bool allSat=c.sat==c.n;
  if(cfg.mode!=MODE_PASSIVE&&allSat!=c.atCeiling&&millis()-c.lastFlip>=1000){
    c.atCeiling=allSat;c.lastFlip=millis();
    if(cfg.mode==MODE_FALL)logEvent(allSat?"CH%u (GPIO%u) no return path: never falls":"CH%u (GPIO%u) return path present: falls in %.1f us",(unsigned)i,(unsigned)LANYARD_PINS[i],c.frameValue/cyclesPerUs);
    else logEvent(allSat?"CH%u (GPIO%u) every sample reached the timeout (reading shown at the timeout value)":"CH%u (GPIO%u) below the timeout again: %.1f us",(unsigned)i,(unsigned)LANYARD_PINS[i],c.frameValue/cyclesPerUs);
  }
  c.seq++;c.count=c.sat=0;
}

void storeSample(uint8_t ch,uint32_t cycles,uint32_t ceil){
  Channel& c=chans[ch];
  if(cfg.mode!=MODE_PASSIVE&&cycles>=ceil){cycles=ceil;c.sat++;} // never rose / never fell: entered at the timeout value
  c.buf[c.count++]=cycles;
  totalSamples++;
  if(c.count>=cfg.samples)finishFrame(ch);
}

// RISE/PASSIVE: one round, every input. FALL: the next channel in rotation (one pin charged at a time).
void takeRound(){
  uint32_t t0=cycleCount();
  uint32_t ceil=(uint32_t)cfg.ceilUs*cyclesPerUs;
  if(cfg.mode==MODE_FALL){
    uint8_t ch=nextChannel;
    nextChannel=(nextChannel+1)%CHANNELS;
    uint32_t cycles=sampleFall(io[ch],ceil);
    parkChannel(ch);
    storeSample(ch,cycles,ceil);
  }else if(cfg.mode==MODE_PASSIVE){
    uint32_t cycles[CHANNELS];
    samplePassiveAll(cycles);
    for(uint8_t ch=0;ch<CHANNELS;ch++)storeSample(ch,cycles[ch],ceil);
  }else{
    uint32_t cycles[CHANNELS];
    sampleRiseAll(ceil,cycles);
    for(uint8_t ch=0;ch<CHANNELS;ch++){parkChannel(ch);storeSample(ch,cycles[ch],ceil);}
  }
  senseCyc+=cycleCount()-t0;
}

// Takes every sample that is due. RISE/PASSIVE tick at the per-input rate (all pins in one round). FALL ticks
// at rate x inputs so each pin still gets the set rate. Returns true if samples are still due (skip sleep).
bool serviceSensing(){
  uint8_t stride=(cfg.mode==MODE_FALL)?1:CHANNELS;
  uint32_t den=(cfg.mode==MODE_FALL)?(uint32_t)cfg.sampleHz*CHANNELS:(uint32_t)cfg.sampleHz;
  uint32_t interval=1000000UL/den;
  if(!interval)interval=1;
  uint32_t now=micros();
  if((int32_t)(now-nextTickUs)>(int32_t)RESYNC_US)nextTickUs=now;
  uint8_t done=0;
  while((int32_t)(micros()-nextTickUs)>=0){
    if(done+stride>MAX_BATCH)return true;
    takeRound();
    nextTickUs+=interval;done+=stride;
  }
  return false;
}

void serialStatus(){
  static unsigned long lastLog=0;
  if(millis()-lastLog<1000)return;
  lastLog=millis();
  Serial.printf("[%s %u/s] bat %.2f V CPU0 %u%% CPU1 %u%% sense %.1f%% heap %u |",modeName(cfg.mode),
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

#include "index_html.h"

const char* resetReasonText();
const size_t JSON_CAP=12288;
char jsonBuf[JSON_CAP];
size_t jsonAt=0;
void jAdd(const char* s){while(*s&&jsonAt+1<JSON_CAP)jsonBuf[jsonAt++]=*s++;}
void jAddc(char c){if(jsonAt+1<JSON_CAP)jsonBuf[jsonAt++]=c;}
void jAddu(uint32_t v){char t[11];char* p=t+10;*p=0;do{*--p=(char)('0'+(v%10));v/=10;}while(v);jAdd(p);}
void jAddi(int v){if(v<0){jAddc('-');jAddu((uint32_t)(-v));}else jAddu((uint32_t)v);}
void jAddf(float v,int dec){
  if(jsonAt+1>=JSON_CAP)return;
  int n=snprintf(jsonBuf+jsonAt,JSON_CAP-jsonAt,"%.*f",dec,(double)v);
  if(n<0)return;
  size_t room=JSON_CAP-jsonAt-1;
  jsonAt+=(size_t)n<(size_t)room?(size_t)n:room;
}
void jAddb(bool v){jAdd(v?"true":"false");}
void jEsc(const char* s){
  for(;s&&*s;s++){
    uint8_t ch=(uint8_t)*s;
    if(ch=='"'||ch=='\\'){jAddc('\\');jAddc((char)ch);}
    else if(ch<0x20){char u[8];snprintf(u,sizeof(u),"\\u%04x",ch);jAdd(u);}
    else jAddc((char)ch);
  }
}
size_t buildDataJson(uint32_t since,bool consume){
  jsonAt=0;
  jAdd("{\"fw\":\"");jAdd(FIRMWARE_VERSION);jAdd("\",\"up\":");jAddu((uint32_t)millis());
  jAdd(",\"sps\":");jAddu(samplesPerSec);jAdd(",\"rev\":");jAddu(settingsRev);jAdd(",\"mhz\":");jAddu(cyclesPerUs);
  jAdd(",\"pins\":[");for(uint8_t i=0;i<CHANNELS;i++){if(i)jAddc(',');jAddu(LANYARD_PINS[i]);}
  jAdd("],\"cfg\":{\"mode\":");jAddu(cfg.mode);jAdd(",\"ceil\":");jAddu(cfg.ceilUs);jAdd(",\"samples\":");jAddu(cfg.samples);
  jAdd(",\"hz\":");jAddu(cfg.sampleHz);jAdd(",\"poll\":");jAddu(cfg.pollMs);
  jAdd(",\"median\":");jAddb(cfg.median);jAdd(",\"ema\":");jAddb(cfg.emaOn);jAdd(",\"alpha\":");jAddu(cfg.alphaPct);
  jAdd(",\"band\":");jAddu(cfg.bandPct);jAdd(",\"contact\":");jAddu(cfg.contactPct);
  jAdd(",\"cpf\":");jAddu(NODE_PF);jAdd(",\"fk\":");jAddu(FALL_K_PCT);jAdd("},\"ch\":[");
  for(uint8_t i=0;i<CHANNELS;i++){
    Channel& c=chans[i];
    if(i)jAddc(',');
    jAdd("{\"valid\":");jAddb(c.valid);jAdd(",\"v\":");jAddf(c.value,3);jAdd(",\"f\":");jAddf(c.frameValue,3);
    jAdd(",\"b\":");jAddf(baseline[i],3);
    jAdd(",\"p2p\":");jAddu(c.p2p);jAdd(",\"af\":");jAddu(c.aggFrames);jAdd(",\"as\":");jAddu(c.aggSamples);jAdd(",\"at\":");jAddu(c.aggTimeouts);
    jAdd(",\"mn\":");jAddf(c.aggMin,3);jAdd(",\"mx\":");jAddf(c.aggMax,3);jAdd(",\"avg\":");jAddf(c.aggFrames?(float)(c.aggSum/c.aggFrames):0.0f,3);jAddc('}');
    if(consume){c.aggFrames=c.aggSamples=c.aggTimeouts=0;c.aggSum=0;c.aggMin=c.aggMax=0;}
  }
  {
    uint32_t now=millis();
    jAdd("],\"imu\":{\"ok\":");jAddb(imu.present);jAdd(",\"who\":");jAddu(imu.who);jAdd(",\"rate\":");jAddu(imu.rate);jAdd(",\"ovf\":");jAddu(imu.overflows);
    jAdd(",\"n\":");jAddu(imu.aggN);jAdd(",\"mn\":");jAddf(imu.aggMin,3);jAdd(",\"mx\":");jAddf(imu.aggMax,3);jAdd(",\"jk\":");jAddf(imu.aggJerk,1);
    jAdd(",\"mag\":");jAddf(imu.mag,3);jAdd(",\"rms\":");jAddf(imu.rms,3);jAdd(",\"ax\":");jAddf(imu.ax,3);jAdd(",\"ay\":");jAddf(imu.ay,3);jAdd(",\"az\":");jAddf(imu.az,3);
    jAdd(",\"st\":");jAddu(motionState());jAdd(",\"fall\":");jAddb(imu.fallLatched);
    jAdd(",\"fallAgo\":");jAddu(imu.fallLatched?(uint32_t)(now-imu.fallAt):0u);jAdd(",\"fallFf\":");jAddu(imu.fallFfMs);jAdd(",\"fallPeak\":");jAddf(imu.fallPeak,2);
    jAdd(",\"cnt\":[");jAddu(imu.nFreeFall);jAddc(',');jAddu(imu.nImpact);jAddc(',');jAddu(imu.nFall);jAddc(',');jAddu(imu.nRapid);jAddc(',');jAddu(imu.nRash);
    jAdd("],\"rev\":");jAddu(motionRev);jAdd(",\"cfg\":{\"ff\":");jAddu(mcfg.ffMilliG);jAdd(",\"ffms\":");jAddu(mcfg.ffMs);jAdd(",\"imp\":");jAddu(mcfg.impactDeciG);
    jAdd(",\"jerk\":");jAddu(mcfg.jerkGps);jAdd(",\"rash\":");jAddu(mcfg.rashCentiG);jAdd(",\"rashms\":");jAddu(mcfg.rashMs);
    jAdd(",\"imuhz\":");jAddu(mcfg.imuHz);jAdd("}}");
    if(consume)imu.aggN=0;
  }
  jAdd(",\"sys\":{\"ok\":");jAddb(idleHooksOk);jAdd(",\"c0\":");jAddu(cpuPct[0]);jAdd(",\"c1\":");jAddu(cpuPct[1]);
  jAdd(",\"sn\":");jAddf(sensePct,1);jAdd(",\"ht\":");jAddu(ESP.getHeapSize());jAdd(",\"hf\":");jAddu(ESP.getFreeHeap());
  jAdd(",\"hm\":");jAddu(ESP.getMinFreeHeap());jAdd(",\"ds\":");jAddu(server.droppedIdle);jAddc('}');
  jAdd(",\"bat\":{\"ok\":");jAddb(battOk);jAdd(",\"v\":");jAddf(battV,3);jAdd(",\"lo\":");jAddf(BATT_LOW_V,2);jAdd(",\"cr\":");jAddf(BATT_CRIT_V,2);jAdd(",\"pin\":");jAddi(BATT_PIN);jAddc('}');
  jAdd(",\"wifi\":{\"ap\":");jAddb(apRunning);jAdd(",\"apKeep\":");jAddb(apKeepOn);
  jAdd(",\"apSsid\":\"");jEsc(apSsid);jAdd("\",\"apIp\":\"");jAdd(cachedApIp);jAdd("\"");
  jAdd(",\"sta\":");jAddb(cachedStaOk);
  jAdd(",\"staSsid\":\"");if(cachedStaOk)jEsc(cachedStaSsid);jAdd("\",\"staIp\":\"");if(cachedStaOk)jAdd(cachedStaIp);jAdd("\"");
  jAdd(",\"trying\":");jAddb(staConnecting);jAdd(",\"trySsid\":\"");
  if(staConnecting&&staTarget>=0&&staTarget<(int)wifiCount)jEsc(wifiNets[staTarget].ssid);
  jAdd("\",\"host\":\"");jEsc(hostName);jAdd("\",\"def\":");jAddi((int)wifiDefault);
  jAdd(",\"nets\":[");
  for(uint8_t i=0;i<wifiCount;i++){
    if(i)jAddc(',');
    jAdd("{\"ssid\":\"");jEsc(wifiNets[i].ssid);jAdd("\",\"def\":");jAddb(wifiDefault==(int8_t)i);jAddc('}');
  }
  jAdd("]}");
  jAdd(",\"baseAt\":");jAddu(baselineAtMs);jAdd(",\"rst\":\"");jAdd(rstText);jAddc('"');
  jAdd(",\"ev\":[");
  uint32_t first=eventCount>EVENT_SLOTS?eventCount-EVENT_SLOTS+1:1;
  if(since+1>first)first=since+1;
  for(uint32_t id=first;id<=eventCount;id++){
    const Event& e=events[(id-1)%EVENT_SLOTS];
    if(id!=first)jAddc(',');
    jAddc('[');jAddu(e.id);jAddc(',');jAddu(e.ms);jAdd(",\"");jAdd(e.text);jAdd("\"]");
  }
  jAdd("]}");
  jsonBuf[jsonAt]=0;
  return jsonAt;
}
void handleData(){
  uint32_t since=server.hasArg("ev")?(uint32_t)server.arg("ev").toInt():0;
  buildDataJson(since,true);
  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json",jsonBuf);
}
void handleBench(){
  const int N=25,F=80;
  uint32_t t0=micros();
  size_t bytes=0;
  for(int i=0;i<N;i++)bytes=buildDataJson(0,false);
  uint32_t jsonUs=(micros()-t0)/(uint32_t)N;
  Channel dummy;dummy.count=cfg.samples?cfg.samples:16;
  if(dummy.count>MAX_SAMPLES)dummy.count=MAX_SAMPLES;
  for(uint8_t k=0;k<dummy.count;k++)dummy.buf[k]=20000u+17u*k;
  t0=micros();
  volatile uint32_t sink=0;
  for(int n=0;n<F;n++){Channel x=dummy;summarizeFrame(x);sink+=(uint32_t)x.frameValue;}
  uint32_t frameUs=(micros()-t0)/(uint32_t)F;
  uint8_t stride=(cfg.mode==MODE_FALL)?1:CHANNELS;
  uint32_t disUs=cfg.mode==MODE_PASSIVE?0:(cfg.mode==MODE_FALL?(uint32_t)cfg.sampleHz*CHANNELS*DISCHARGE_US:(uint32_t)cfg.sampleHz*DISCHARGE_US);
  jsonAt=0;
  jAdd("{\"fw\":\"");jAdd(FIRMWARE_VERSION);
  jAdd("\",\"jsonUs\":");jAddu(jsonUs);jAdd(",\"jsonBytes\":");jAddu((uint32_t)bytes);jAdd(",\"jsonN\":");jAddu((uint32_t)N);
  jAdd(",\"frameUs\":");jAddu(frameUs);jAdd(",\"frameN\":");jAddu((uint32_t)F);
  jAdd(",\"heap\":");jAddu(ESP.getFreeHeap());jAdd(",\"sps\":");jAddu(samplesPerSec);
  jAdd(",\"sensePct\":");jAddf(sensePct,1);jAdd(",\"cpu0\":");jAddu(cpuPct[0]);jAdd(",\"cpu1\":");jAddu(cpuPct[1]);
  jAdd(",\"hz\":");jAddu(cfg.sampleHz);jAdd(",\"mode\":");jAddu(cfg.mode);jAdd(",\"channels\":");jAddu(CHANNELS);
  jAdd(",\"stride\":");jAddu(stride);jAdd(",\"dischargeUsPerS\":");jAddu(disUs);
  jAdd(",\"riseParallel\":");jAddb(cfg.mode==MODE_RISE_EXT||cfg.mode==MODE_RISE_INT);jAddc('}');
  jsonBuf[jsonAt]=0;
  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json",jsonBuf);
  (void)sink;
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
  if(server.hasArg("mode")){if(argInRange("mode",0,3,v)){if(v!=next.mode){next.mode=v;next.ceilUs=CEIL_DEFAULT_US[v];}}else bad="mode must be 0 (fall), 1 (rise external), 2 (rise internal) or 3 (passive)";}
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
  logEvent("rev %u: %s t/o=%uus n=%u %u/s %s ema=%s/%u%% poll=%ums",(unsigned)settingsRev,modeName(cfg.mode),(unsigned)cfg.ceilUs,(unsigned)cfg.samples,(unsigned)cfg.sampleHz,cfg.median?"median":"mean",cfg.emaOn?"on":"off",(unsigned)cfg.alphaPct,(unsigned)cfg.pollMs);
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
    for(uint8_t i=0;i<CHANNELS;i++){baseline[i]=0;Channel& c=chans[i];if(c.valid)c.value=c.raw;c.aggFrames=0;c.aggSum=0;c.aggMin=c.aggMax=0;}
    settingsRev++; // the page drops its stability history when this changes
    baselineAtMs=0;
    logEvent("baseline cleared");
  }
  else if(a=="capture"){
    char line[96];int at=0;uint32_t ceil=(uint32_t)cfg.ceilUs*cyclesPerUs;
    for(uint8_t i=0;i<CHANNELS;i++){
      Channel& c=chans[i];
      // Timeout channels have no usable free value (except PASSIVE, where 0/1 are both valid).
      bool usable=c.valid&&(cfg.mode==MODE_PASSIVE||(c.raw>0&&c.raw<ceil-0.5f));
      baseline[i]=usable?c.raw:0;
      if(c.valid)c.value=c.raw;
      c.aggFrames=0;c.aggSum=0;c.aggMin=c.aggMax=0;
      if(at<(int)sizeof(line)-1)at+=snprintf(line+at,sizeof(line)-at," %.1f",baseline[i]);
    }
    settingsRev++;
    baselineAtMs=millis();if(!baselineAtMs)baselineAtMs=1;
    logEvent("baseline:%s",line);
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

// ---- Wi-Fi: SoftAP (hotspot) + optional STA to a saved / typed network ----
int8_t wifiFind(const char* ssid){
  if(!ssid||!ssid[0])return -1;
  for(uint8_t i=0;i<wifiCount;i++)if(strcmp(wifiNets[i].ssid,ssid)==0)return (int8_t)i;
  return -1;
}
void wifiPersist(){
  wifiPrefs.begin("wifi",false);
  wifiPrefs.clear();
  wifiPrefs.putUChar("n",wifiCount);
  wifiPrefs.putChar("def",wifiDefault);
  wifiPrefs.putBool("apKeep",apKeepOn);
  for(uint8_t i=0;i<wifiCount;i++){
    char ks[8],kp[8];snprintf(ks,sizeof(ks),"s%u",i);snprintf(kp,sizeof(kp),"p%u",i);
    wifiPrefs.putString(ks,wifiNets[i].ssid);
    wifiPrefs.putString(kp,wifiNets[i].pass);
  }
  wifiPrefs.end();
}
void wifiLoad(){
  wifiPrefs.begin("wifi",true);
  wifiCount=wifiPrefs.getUChar("n",0);
  if(wifiCount>WIFI_SLOTS)wifiCount=WIFI_SLOTS;
  wifiDefault=wifiPrefs.getChar("def",(char)-1);
  apKeepOn=wifiPrefs.getBool("apKeep",true);
  for(uint8_t i=0;i<wifiCount;i++){
    char ks[8],kp[8];snprintf(ks,sizeof(ks),"s%u",i);snprintf(kp,sizeof(kp),"p%u",i);
    String s=wifiPrefs.getString(ks,"");String p=wifiPrefs.getString(kp,"");
    strncpy(wifiNets[i].ssid,s.c_str(),sizeof(wifiNets[i].ssid)-1);wifiNets[i].ssid[sizeof(wifiNets[i].ssid)-1]=0;
    strncpy(wifiNets[i].pass,p.c_str(),sizeof(wifiNets[i].pass)-1);wifiNets[i].pass[sizeof(wifiNets[i].pass)-1]=0;
  }
  wifiPrefs.end();
  if(wifiDefault>=(int8_t)wifiCount)wifiDefault=-1;
}
void wifiCacheIps(){
  IPAddress ap=WiFi.softAPIP();
  snprintf(cachedApIp,sizeof(cachedApIp),"%u.%u.%u.%u",ap[0],ap[1],ap[2],ap[3]);
  cachedStaOk=WiFi.status()==WL_CONNECTED;
  if(cachedStaOk){
    IPAddress ip=WiFi.localIP();
    snprintf(cachedStaIp,sizeof(cachedStaIp),"%u.%u.%u.%u",ip[0],ip[1],ip[2],ip[3]);
    strncpy(cachedStaSsid,WiFi.SSID().c_str(),sizeof(cachedStaSsid)-1);
    cachedStaSsid[sizeof(cachedStaSsid)-1]=0;
  }else{cachedStaIp[0]=0;cachedStaSsid[0]=0;}
}
void wifiStartAp(){
  if(apRunning)return;
  WiFi.softAP(apSsid);
  apRunning=true;
  wifiCacheIps();
  logEvent("hotspot on: %s",apSsid);
}
void wifiStopAp(){
  if(!apRunning)return;
  WiFi.softAPdisconnect(true);
  apRunning=false;
  if(WiFi.status()==WL_CONNECTED)WiFi.mode(WIFI_STA);
  logEvent("hotspot off (STA connected)");
}
void wifiBeginSta(const char* ssid,const char* pass,int8_t slot){
  if(!ssid||!ssid[0])return;
  staTarget=slot;staConnecting=true;staLastTryMs=millis();
  WiFi.mode(apRunning||apKeepOn?WIFI_AP_STA:WIFI_STA);
  if(apRunning||apKeepOn)wifiStartAp();
  WiFi.begin(ssid,pass&&pass[0]?pass:nullptr);
  logEvent("joining Wi-Fi: %s",ssid);
}
void wifiConnectSlot(int8_t i){
  if(i<0||i>=(int)wifiCount)return;
  wifiBeginSta(wifiNets[i].ssid,wifiNets[i].pass,i);
}
void wifiApplyApPolicy(){
  bool staOk=WiFi.status()==WL_CONNECTED;
  if(staOk&&!apKeepOn)wifiStopAp();
  else{
    WiFi.mode(staOk||staConnecting?WIFI_AP_STA:WIFI_AP);
    wifiStartAp();
  }
}
void wifiService(){
  wl_status_t st=WiFi.status();
  if(st!=staLastStatus){
    if(st==WL_CONNECTED){
      staConnecting=false;
      wifiCacheIps();
      logEvent("Wi-Fi connected: %s, http://%s/",cachedStaSsid,cachedStaIp);
      wifiApplyApPolicy();
    }else if(staLastStatus==WL_CONNECTED){
      logEvent("Wi-Fi disconnected");
      wifiCacheIps();
      wifiApplyApPolicy();
    }else if(staConnecting&&(st==WL_CONNECT_FAILED||st==WL_NO_SSID_AVAIL||st==WL_CONNECTION_LOST)){
      staConnecting=false;
      logEvent("Wi-Fi join failed (%d)",(int)st);
      wifiApplyApPolicy();
    }
    staLastStatus=st;
  }
  // Retry the default network every 30 s if we are meant to be on Wi-Fi and are not.
  if(wifiDefault>=0&&WiFi.status()!=WL_CONNECTED&&!staConnecting&&millis()-staLastTryMs>=30000){
    wifiConnectSlot(wifiDefault);
  }
}
bool wifiSaveNet(const char* ssid,const char* pass){
  if(!ssid||!ssid[0]||strlen(ssid)>32)return false;
  if(pass&&strlen(pass)>64)return false;
  if(pass&&pass[0]&&strlen(pass)<8)return false; // WPA minimum; empty = open network
  int8_t i=wifiFind(ssid);
  bool created=false;
  if(i<0){
    if(wifiCount>=WIFI_SLOTS)return false;
    i=(int8_t)wifiCount++;
    created=true;
    wifiNets[i].pass[0]=0;
  }
  strncpy(wifiNets[i].ssid,ssid,sizeof(wifiNets[i].ssid)-1);wifiNets[i].ssid[sizeof(wifiNets[i].ssid)-1]=0;
  // Keep the stored password when the field is left blank on an existing network.
  if(created||(pass&&pass[0])){
    strncpy(wifiNets[i].pass,pass?pass:"",sizeof(wifiNets[i].pass)-1);
    wifiNets[i].pass[sizeof(wifiNets[i].pass)-1]=0;
  }
  wifiPersist();
  return true;
}
void handleWifi(){
  String act=server.arg("action");
  String ssid=server.arg("ssid");ssid.trim();
  String pass=server.arg("pass");
  if(act=="apkeep"){
    long v;if(!argInRange("keep",0,1,v)){server.send(400,"text/plain","keep must be 0 or 1");return;}
    apKeepOn=v!=0;wifiPersist();wifiApplyApPolicy();
    logEvent("hotspot setting: %s",apKeepOn?"keep on always":"turn off when connected to Wi-Fi");
    server.send(200,"application/json","{\"ok\":true}");return;
  }
  if(act=="save"){
    if(!ssid.length()){server.send(400,"text/plain","ssid required");return;}
    if(pass.length()&&pass.length()<8){server.send(400,"text/plain","password must be empty (open) or at least 8 characters");return;}
    if(!wifiSaveNet(ssid.c_str(),pass.c_str())){server.send(400,"text/plain","could not save (need SSID, max 5 networks, password rules)");return;}
    logEvent("Wi-Fi network saved: %s",(ssid.c_str()));
    server.send(200,"application/json","{\"ok\":true}");return;
  }
  if(act=="delete"){
    int8_t i=wifiFind(ssid.c_str());
    if(i<0){server.send(400,"text/plain","network not found");return;}
    for(uint8_t k=i;k+1<wifiCount;k++)wifiNets[k]=wifiNets[k+1];
    wifiCount--;
    if(wifiDefault==i)wifiDefault=-1;
    else if(wifiDefault>i)wifiDefault--;
    wifiPersist();
    logEvent("Wi-Fi network deleted: %s",ssid.c_str());
    server.send(200,"application/json","{\"ok\":true}");return;
  }
  if(act=="default"){
    if(!ssid.length()){server.send(400,"text/plain","ssid required");return;}
    int8_t i=wifiFind(ssid.c_str());
    if(i<0){
      if(pass.length()&&pass.length()<8){server.send(400,"text/plain","password must be empty (open) or at least 8 characters");return;}
      if(!wifiSaveNet(ssid.c_str(),pass.c_str())){server.send(400,"text/plain","could not save network as default");return;}
      i=wifiFind(ssid.c_str());
    }else if(pass.length()){
      if(pass.length()<8){server.send(400,"text/plain","password must be empty (open) or at least 8 characters");return;}
      wifiSaveNet(ssid.c_str(),pass.c_str());
      i=wifiFind(ssid.c_str());
    }
    wifiDefault=i;wifiPersist();
    logEvent("default Wi-Fi: %s",ssid.c_str());
    wifiConnectSlot(i);
    server.send(200,"application/json","{\"ok\":true}");return;
  }
  if(act=="connect"){
    if(!ssid.length()){server.send(400,"text/plain","ssid required");return;}
    int8_t i=wifiFind(ssid.c_str());
    const char* usePass=nullptr;char tmp[65];tmp[0]=0;
    if(pass.length()){
      if(pass.length()<8){server.send(400,"text/plain","password must be empty (open) or at least 8 characters");return;}
      strncpy(tmp,pass.c_str(),sizeof(tmp)-1);
      usePass=tmp;
      wifiSaveNet(ssid.c_str(),pass.c_str());
      i=wifiFind(ssid.c_str());
    }else if(i>=0)usePass=wifiNets[i].pass;
    else{server.send(400,"text/plain","unknown network: enter the password, or save it first");return;}
    wifiBeginSta(ssid.c_str(),usePass,i);
    server.send(200,"application/json","{\"ok\":true}");return;
  }
  server.send(400,"text/plain","action must be save, delete, default, connect or apkeep");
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
  if(apRunning){
    static uint8_t lastClients=0;uint8_t clients=WiFi.softAPgetStationNum();
    if(clients!=lastClients){logEvent("hotspot clients: %u",(unsigned)clients);lastClients=clients;}
  }
  static uint32_t minHeap=UINT32_MAX;uint32_t heap=ESP.getFreeHeap();
  if(heap<20000&&heap<minHeap)logEvent("low heap: %u bytes",(unsigned)heap);
  if(heap<minHeap)minHeap=heap;
}

void setup(){
  Serial.begin(115200);
  cyclesPerUs=getCpuFrequencyMhz();
  initPinIo();
  applyPinMode();
  rstText=resetReasonText();
  logEvent("boot %s, reset: %s, CPU %u MHz, %u inputs",FIRMWARE_VERSION,rstText,(unsigned)cyclesPerUs,(unsigned)CHANNELS);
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
  snprintf(apSsid,sizeof(apSsid),"SBox-Direct-%06x",(unsigned)chip);
  wifiLoad();
  WiFi.persistent(false);
  WiFi.setSleep(false);   // no modem sleep: replies leave at once
  WiFi.mode(WIFI_AP);
  wifiStartAp();
  if(wifiDefault>=0)wifiConnectSlot(wifiDefault);

  httpUpdater.setup(&server,"/update");
  server.on("/",[](){server.sendHeader("Cache-Control","no-store");server.send_P(200,"text/html",INDEX_HTML);});
  server.on("/data",HTTP_GET,handleData);
  server.on("/bench",HTTP_GET,handleBench);
  server.on("/settings",HTTP_POST,handleSettings);
  server.on("/baseline",HTTP_POST,handleBaseline);
  server.on("/motion",HTTP_POST,handleMotion);
  server.on("/wifi",HTTP_POST,handleWifi);
  server.on("/check",HTTP_POST,[](){wiringCheck();server.send(200,"application/json","{\"ok\":true}");});
  server.onNotFound([](){server.send(404,"text/plain","Open the hotspot IP http://192.168.4.1/ or the device Wi-Fi address shown on the NETWORK panel");});
  server.begin();

  ArduinoOTA.setHostname(hostName);
  ArduinoOTA.onStart([](){otaBusy=true;logEvent("OTA update started");});
  ArduinoOTA.onEnd([](){otaBusy=false;});
  ArduinoOTA.onError([](ota_error_t e){otaBusy=false;logEvent("OTA error %u",(unsigned)e);});
  ArduinoOTA.begin(); // also starts mDNS
  MDNS.addService("http","tcp",80);
  rateStamp=millis();
  nextTickUs=micros();
  Serial.printf("%s ready: hotspot %s, http://192.168.4.1/  (GET /bench for timing)\n",FIRMWARE_VERSION,apSsid);
  if(wifiDefault>=0)Serial.printf("default Wi-Fi: %s\n",wifiNets[wifiDefault].ssid);
}

void loop(){
  ArduinoOTA.handle();
  if(otaBusy){delay(1);return;}
  server.handleClient();
  wifiService();
  bool behind=serviceSensing();
  imuService();
  battService();
  serialStatus();
  updateStats();
  if(!behind){
    int32_t slack=(int32_t)(nextTickUs-micros());
    if(slack>=1500)delay(1); // give the core back; samples that come due meanwhile are taken on wake
    else if(slack>40)delayMicroseconds((uint32_t)slack-20);
  }
}


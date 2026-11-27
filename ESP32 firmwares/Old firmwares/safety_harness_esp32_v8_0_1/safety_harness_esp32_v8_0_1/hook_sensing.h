#pragma once
#include <stdint.h>
#include <limits.h>
#include "soc/gpio_reg.h"
#include "soc/soc.h"
// ESP32 port. All readings stay in ESP8266 80 MHz cycle units so v8.0.1 ranges,
// classifier thresholds and the dashboard scale remain comparable. Recalibrate anyway:
// ESP32 pad capacitance, leakage and input thresholds differ from the ESP8266.
// This engine collects one sample per step.
const uint32_t DISCHARGE_CEIL=800000, MUTUAL_CEIL=12000;
const int HOOK_SAMPLES=16, CHARGE_US=50, MUTUAL_SAMPLES=12;
static uint32_t cyclesPerUnit=3; // native CPU cycles per 80 MHz unit (240 MHz -> 3)
static portMUX_TYPE hookTimingMux=portMUX_INITIALIZER_UNLOCKED;
// Direct register I/O: pinMode() on ESP32 takes microseconds, longer than a shorted-hook reading.
inline uint32_t hookLevels(){ return REG_READ(GPIO_IN_REG); }
inline void driveHookHigh(int pin){ REG_WRITE(GPIO_OUT_W1TS_REG,1u<<pin); REG_WRITE(GPIO_ENABLE_W1TS_REG,1u<<pin); }
inline void driveHookLow(int pin){ REG_WRITE(GPIO_OUT_W1TC_REG,1u<<pin); REG_WRITE(GPIO_ENABLE_W1TS_REG,1u<<pin); }
inline void releaseHook(int pin){ REG_WRITE(GPIO_ENABLE_W1TC_REG,1u<<pin); }
inline void releaseHooks(int a,int b){ REG_WRITE(GPIO_ENABLE_W1TC_REG,(1u<<a)|(1u<<b)); }
// Route both pins to plain GPIO with input buffer on and no internal pulls, then float them.
inline void hookPinsInit(int a,int b){
  uint32_t mhz=getCpuFrequencyMhz(); cyclesPerUnit=mhz>=80?mhz/80:1;
  int pins[2]={a,b};
  for(int i=0;i<2;i++){ pinMode(pins[i],OUTPUT); digitalWrite(pins[i],LOW); pinMode(pins[i],INPUT); }
  releaseHooks(a,b);
}
struct CapStat { uint32_t med; uint32_t p2p; uint32_t mean; bool valid; uint8_t timeouts; };
enum SensingMode : uint8_t { V6_HIGH=0, LOW_BATCH=1, LOW_ALTERNATING=2 };
inline bool validSensingMode(uint8_t value){return value<=LOW_ALTERNATING;}
inline const char* sensingModeName(SensingMode mode){
  switch(mode){
    case V6_HIGH:return "v6-high";
    case LOW_BATCH:return "low-batch";
    case LOW_ALTERNATING:return "low-alternating";
    default:return "unknown";
  }
}
class HookFrameSampler {
  struct Samples {
    uint32_t total=0,minimum=UINT32_MAX,maximum=0;
    uint8_t count=0,finite=0;
    void add(uint32_t cycles){
      count++;
      if(cycles>=DISCHARGE_CEIL)return;
      finite++;total+=cycles;
      if(cycles<minimum)minimum=cycles;
      if(cycles>maximum)maximum=cycles;
    }
    CapStat result(SensingMode mode) const {
      CapStat stat={0,0,0,false,(uint8_t)(count-finite)};
      if(finite){stat.med=stat.mean=total/finite;stat.p2p=maximum-minimum;}
      stat.valid=count==HOOK_SAMPLES && (mode==V6_HIGH?finite==HOOK_SAMPLES:finite>0);
      return stat;
    }
  } aSamples,bSamples;
  int a=0,b=0;
  uint8_t completed=0;
  SensingMode mode=V6_HIGH;
  bool active=false,pinsKnown=false;
public:
  void abort(){
    if(pinsKnown)releaseHooks(a,b);
    active=false;completed=0;aSamples=Samples();bSamples=Samples();
  }
  void begin(int aPin,int bPin,SensingMode selected){
    abort();a=aPin;b=bPin;pinsKnown=true;
    mode=validSensingMode((uint8_t)selected)?selected:V6_HIGH;
    releaseHooks(a,b);active=true;
  }
  bool step(){
    if(!active)return true;
    bool sampleA=mode==LOW_ALTERNATING ? completed%2==0 : completed<HOOK_SAMPLES;
    int sensor=sampleA?a:b,guard=sampleA?b:a;
    releaseHook(sensor);
    if(mode==V6_HIGH)driveHookHigh(guard);
    else driveHookLow(guard);
    driveHookHigh(sensor);
    delayMicroseconds(CHARGE_US);
    // Keep interrupts enabled, even for a 10 ms timeout (Wi-Fi runs on the other core).
    // GPIO polarity/order are unchanged; timings include interrupt jitter.
    const uint32_t ceiling=DISCHARGE_CEIL*cyclesPerUnit,bit=1u<<sensor;
    releaseHook(sensor);
    uint32_t start=ESP.getCycleCount(),current=start;
    while((hookLevels()&bit) && (current-start<ceiling))current=ESP.getCycleCount();
    uint32_t cycles=(current-start)/cyclesPerUnit;
    releaseHooks(sensor,guard);
    (sampleA?aSamples:bSamples).add(cycles);
    completed++;active=completed<2*HOOK_SAMPLES;
    yield();return !active;
  }
  CapStat resultA() const {return aSamples.result(mode);}
  CapStat resultB() const {return bSamples.result(mode);}
};

// Link measurement keeps the passive reset used by v6 in every mode.
// If the circuit cannot decay LOW, coupling is unknown, not an instant short.
uint32_t readMutualOnce(uint8_t dp, uint8_t sp, bool& valid){
  releaseHooks(dp,sp);
  const uint32_t mask=(1u<<dp)|(1u<<sp),bit=1u<<sp,ceiling=MUTUAL_CEIL*cyclesPerUnit;
  uint32_t start=ESP.getCycleCount();
  while(hookLevels()&mask){
    if(ESP.getCycleCount()-start>=ceiling){valid=false; return MUTUAL_CEIL;}
  }
  // At most ~150 us with this core's interrupts masked.
  portENTER_CRITICAL(&hookTimingMux);
  driveHookHigh(dp);
  uint32_t t0=ESP.getCycleCount(),t=t0;
  while(!(hookLevels()&bit) && (t-t0<ceiling)) t=ESP.getCycleCount();
  portEXIT_CRITICAL(&hookTimingMux);
  releaseHooks(dp,sp);
  valid=true;
  uint32_t units=(t-t0)/cyclesPerUnit;
  return units<MUTUAL_CEIL?units:MUTUAL_CEIL;
}
uint32_t readMutual(uint8_t dp, uint8_t sp, bool& valid){
  valid=true;
  uint32_t s[MUTUAL_SAMPLES];
  for(int i=0;i<MUTUAL_SAMPLES;i++){
    bool sampleValid=false; s[i]=readMutualOnce(dp,sp,sampleValid);
    yield(); if(!sampleValid){valid=false; return MUTUAL_CEIL;}
    delayMicroseconds(400);
  }
  for(int i=1;i<MUTUAL_SAMPLES;i++){uint32_t k=s[i];int j=i-1;while(j>=0&&s[j]>k){s[j+1]=s[j];j--;}s[j+1]=k;}
  return (s[MUTUAL_SAMPLES/2-1]+s[MUTUAL_SAMPLES/2])/2;
}

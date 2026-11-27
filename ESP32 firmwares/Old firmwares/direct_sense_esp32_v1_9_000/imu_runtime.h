#pragma once
#include <Wire.h>
#include <math.h>
// Accelerometer path. Detector logic and limits are from direct-esp32 v1.7 (MPU6050); v1.9 reads an ADXL345.
enum MotionState : uint8_t { MS_NO_SENSOR=0, MS_STILL, MS_ACTIVE, MS_RAPID, MS_RASH, MS_IMPACT, MS_FREE_FALL, MS_FALL };
struct MotionCfg {
  uint16_t ffMilliG=400, ffMs=300, impactDeciG=30, jerkGps=50, rashCentiG=50, rashMs=2000, imuHz=200;
};
struct ImuData {
  bool present=false; uint8_t who=0; uint32_t lastInitTry=0, lastRead=0, lastData=0, lastOvfLog=0;
  uint32_t overflows=0, rateCount=0, rate=0; bool backlog=false;
  bool first=true; float px=0, py=0, pz=0, gx=0, gy=0, gz=0, msq=0;
  float ax=0, ay=0, az=0, mag=0, rms=0;
  uint32_t ffRun=0, ffEndMs=0, lastFfMs=0; bool inFf=false;
  bool impactOpen=false; float impactPeak=0; uint32_t impactAt=0; bool impactIsFall=false;
  uint32_t rapidAt=0, rapidLogAt=0, rapidSinceLog=0; float rapidPeak=0;
  uint32_t rashSince=0; bool rash=false;
  bool fallLatched=false; uint32_t fallAt=0, fallFfMs=0; float fallPeak=0;
  uint32_t nFreeFall=0, nImpact=0, nFall=0, nRapid=0, nRash=0;
  uint32_t aggN=0; float aggMin=0, aggMax=0, aggJerk=0;
};
extern MotionCfg mcfg;
extern ImuData imu;
extern void logEvent(const char* fmt, ...);

// v1.9: schematic A19 replaces the MPU6050 with an ADXL345 (U2, I2C, SDO to GND -> address 0x53).
// The detectors (imuSample, motionState) and their limits are unchanged; only the register layer is new.
//   DEVID 0x00 reads 0xE5. DATA_FORMAT 0x0B: full resolution, +/-16 g, 3.9 mg/LSB (256 LSB/g).
//   BW_RATE 0x09/0x0A/0x0B = 50/100/200 samples/s (bandwidth is half the rate).
//   FIFO in stream mode (32 entries = 160 ms at 200/s), polled every 50 ms. INT1/INT2 are not used.
static const uint8_t IMU_ADDR=0x53;
static const uint8_t IMU_DEVID=0xE5;
static const uint8_t ADX_DEVID=0x00, ADX_BW_RATE=0x2C, ADX_POWER_CTL=0x2D, ADX_INT_ENABLE=0x2E,
                     ADX_INT_SOURCE=0x30, ADX_DATA_FORMAT=0x31, ADX_DATAX0=0x32, ADX_FIFO_CTL=0x38, ADX_FIFO_STATUS=0x39;
static const uint32_t IMU_READ_MS=50;
static const float IMU_LSB_PER_G=256.0f;
static const uint32_t FALL_WINDOW_MS=1500;
static const uint32_t IMPACT_SHOW_MS=3000, RAPID_SHOW_MS=1000;

inline bool imuWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(IMU_ADDR); Wire.write(reg); Wire.write(val);
  return Wire.endTransmission()==0;
}
inline bool imuRead(uint8_t reg, uint8_t* buf, uint8_t n) {
  Wire.beginTransmission(IMU_ADDR); Wire.write(reg);
  if (Wire.endTransmission(false)!=0) return false;
  if (Wire.requestFrom((uint8_t)IMU_ADDR, n)!=n) return false;
  for (uint8_t i=0;i<n;i++) buf[i]=Wire.read();
  return true;
}
// Bypass empties the FIFO; stream keeps the newest 32 samples (watermark 16, not used as an interrupt).
inline void imuFifoReset() { imuWrite(ADX_FIFO_CTL, 0x00); imuWrite(ADX_FIFO_CTL, 0x90); }
inline uint8_t imuRateCode(uint16_t hz) { return hz>=200?0x0B:hz>=100?0x0A:0x09; }
inline bool imuSetRate() { return imuWrite(ADX_BW_RATE, imuRateCode(mcfg.imuHz)); }
inline void imuResetDetectors() {
  imu.first=true; imu.ffRun=0; imu.inFf=false; imu.impactOpen=false; imu.rash=false; imu.rashSince=0; imu.backlog=false;
}
inline bool imuInit() {
  static uint32_t lastIdLog=0;
  imu.lastInitTry=millis();
  uint8_t who=0;
  if (!imuRead(ADX_DEVID, &who, 1)) return false;
  imu.who=who;
  if (who!=IMU_DEVID) {
    if (!lastIdLog || millis()-lastIdLog>=30000) {
      logEvent("I2C device at 0x53 answers DEVID 0x%02X, not 0xE5 (ADXL345). Not used", (unsigned)who);
      lastIdLog=millis();
    }
    return false;
  }
  bool ok=imuWrite(ADX_POWER_CTL, 0x00);          // standby while configuring
  ok=imuWrite(ADX_INT_ENABLE, 0x00)&&ok;
  ok=imuWrite(ADX_DATA_FORMAT, 0x0B)&&ok;         // FULL_RES, +/-16 g, right-justified, INT active high
  ok=imuSetRate()&&ok;
  ok=imuWrite(ADX_FIFO_CTL, 0x00)&&ok;
  ok=imuWrite(ADX_FIFO_CTL, 0x90)&&ok;            // stream mode, watermark 16
  ok=imuWrite(ADX_POWER_CTL, 0x08)&&ok;           // measure
  if (!ok) return false;
  uint8_t src; imuRead(ADX_INT_SOURCE, &src, 1);  // clear stale flags
  imu.present=true; imu.lastData=imu.lastRead=millis(); imu.rateCount=0;
  imuResetDetectors();
  logEvent("ADXL345 found (DEVID 0xE5) at 0x53: +/-16 g full resolution, %u samples/s", (unsigned)mcfg.imuHz);
  return true;
}
inline void imuLost(const char* why) {
  imu.present=false; imu.lastInitTry=millis();
  logEvent("ADXL345 lost: %s. Retrying every 2 s", why);
}
// Low-power standby for the OFF state (POWER_CTL measure bit clear, about 0.1 uA).
inline void imuStandby() { imuWrite(ADX_POWER_CTL, 0x00); imu.present=false; }
inline void imuSample(float ax, float ay, float az) {
  const float dt=1.0f/mcfg.imuHz;
  uint32_t now=millis();
  float mag=sqrtf(ax*ax+ay*ay+az*az);
  if (imu.first) { imu.px=imu.gx=ax; imu.py=imu.gy=ay; imu.pz=imu.gz=az; imu.msq=0; imu.first=false; }
  float jx=ax-imu.px, jy=ay-imu.py, jz=az-imu.pz;
  float jerk=sqrtf(jx*jx+jy*jy+jz*jz)/dt;
  imu.px=ax; imu.py=ay; imu.pz=az;
  const float ga=dt/0.5f, ma=dt/1.0f;
  imu.gx+=ga*(ax-imu.gx); imu.gy+=ga*(ay-imu.gy); imu.gz+=ga*(az-imu.gz);
  float dx=ax-imu.gx, dy=ay-imu.gy, dz=az-imu.gz;
  imu.msq+=ma*((dx*dx+dy*dy+dz*dz)-imu.msq);
  imu.rms=sqrtf(imu.msq);
  imu.ax=ax; imu.ay=ay; imu.az=az; imu.mag=mag;
  if (!imu.aggN) { imu.aggMin=imu.aggMax=mag; imu.aggJerk=jerk; }
  if (mag<imu.aggMin) imu.aggMin=mag;
  if (mag>imu.aggMax) imu.aggMax=mag;
  if (jerk>imu.aggJerk) imu.aggJerk=jerk;
  imu.aggN++; imu.rateCount++;
  if (mag<mcfg.ffMilliG/1000.0f) {
    imu.ffRun++;
    uint32_t ffms=imu.ffRun*1000/mcfg.imuHz;
    if (!imu.inFf && ffms>=mcfg.ffMs) { imu.inFf=true; imu.nFreeFall++; logEvent("FREE FALL: |a| below %.2f g for %u ms", mcfg.ffMilliG/1000.0f, (unsigned)ffms); }
    if (imu.inFf && !imu.fallLatched && ffms>=2u*mcfg.ffMs) {
      imu.fallLatched=true; imu.fallAt=now; imu.fallFfMs=ffms; imu.fallPeak=0; imu.nFall++;
      logEvent("FALL DETECTED: free fall longer than %u ms", (unsigned)ffms);
    }
  } else {
    if (imu.inFf) {
      imu.lastFfMs=imu.ffRun*1000/mcfg.imuHz; imu.ffEndMs=now; imu.inFf=false;
      logEvent("free fall ended after %u ms", (unsigned)imu.lastFfMs);
      if (imu.fallLatched && imu.fallFfMs && now-imu.fallAt<5000) imu.fallFfMs=imu.lastFfMs;
    }
    imu.ffRun=0;
  }
  float impG=mcfg.impactDeciG/10.0f;
  if (mag>=impG) {
    if (!imu.impactOpen) {
      imu.impactOpen=true; imu.impactPeak=mag; imu.impactAt=now; imu.nImpact++;
      imu.impactIsFall=imu.ffEndMs && now-imu.ffEndMs<=FALL_WINDOW_MS && imu.lastFfMs>=mcfg.ffMs;
      if (imu.impactIsFall) {
        if (!imu.fallLatched || now-imu.fallAt>5000) { imu.fallLatched=true; imu.fallAt=now; imu.nFall++; }
        imu.fallFfMs=imu.lastFfMs; imu.fallPeak=mag; imu.ffEndMs=0;
      }
    } else if (mag>imu.impactPeak) { imu.impactPeak=mag; if (imu.impactIsFall) imu.fallPeak=mag; }
  } else if (imu.impactOpen && mag<impG*0.8f) {
    imu.impactOpen=false; imu.impactAt=now;
    if (imu.impactIsFall) logEvent("FALL DETECTED: free fall %u ms, then impact %.1f g", (unsigned)imu.fallFfMs, imu.impactPeak);
    else logEvent("IMPACT %.1f g", imu.impactPeak);
  }
  if (jerk>=mcfg.jerkGps) {
    if (!imu.rapidAt || now-imu.rapidAt>500) { imu.nRapid++; imu.rapidSinceLog++; }
    if (jerk>imu.rapidPeak) imu.rapidPeak=jerk;
    imu.rapidAt=now;
    if (now-imu.rapidLogAt>=2000) {
      logEvent("RAPID CHANGE: %.0f g/s (%u bursts since last line)", imu.rapidPeak, (unsigned)imu.rapidSinceLog);
      imu.rapidLogAt=now; imu.rapidPeak=0; imu.rapidSinceLog=0;
    }
  }
  float rashG=mcfg.rashCentiG/100.0f;
  if (imu.rms>=rashG) {
    if (!imu.rashSince) imu.rashSince=now;
    if (!imu.rash && now-imu.rashSince>=mcfg.rashMs) { imu.rash=true; imu.nRash++; logEvent("RASH MOVEMENT: %.2f g rms for %u ms", imu.rms, (unsigned)mcfg.rashMs); }
  } else if (imu.rms<rashG*0.8f) {
    imu.rashSince=0;
    if (imu.rash) { imu.rash=false; logEvent("rash movement ended"); }
  }
}
inline void imuService() {
  uint32_t now=millis();
  if (!imu.present) { if (now-imu.lastInitTry>=2000) imuInit(); return; }
  if (!imu.backlog && now-imu.lastRead<IMU_READ_MS) return;
  imu.lastRead=now; imu.backlog=false;
  uint8_t st[2];
  if (!imuRead(ADX_FIFO_STATUS, st, 1)) { imuLost("no answer on I2C"); return; }
  uint8_t n=st[0]&0x3F;
  if (!imuRead(ADX_INT_SOURCE, st+1, 1)) { imuLost("no answer on I2C"); return; }
  if (st[1]&0x01) {   // overrun: unread samples were replaced, the newest 32 are still valid
    imu.overflows++; imu.first=true;
    if (now-imu.lastOvfLog>=5000) { logEvent("ADXL345 FIFO overrun (%u so far): samples were lost", (unsigned)imu.overflows); imu.lastOvfLog=now; }
  }
  if (!n) { if (now-imu.lastData>500) imuLost("no new samples for 0.5 s"); return; }
  // One FIFO entry per 6-byte read of DATAX0..DATAZ1. The I2C overhead covers the 5 us gap the
  // datasheet asks for between entries. At most 20 per call so the sensing loop is not held up.
  uint8_t k=n>20?20:n, q[6];
  for (uint8_t s=0;s<k;s++) {
    if (!imuRead(ADX_DATAX0, q, 6)) { imuLost("FIFO read failed"); return; }
    int16_t x=(int16_t)((q[1]<<8)|q[0]), y=(int16_t)((q[3]<<8)|q[2]), z=(int16_t)((q[5]<<8)|q[4]);
    imuSample(x/IMU_LSB_PER_G, y/IMU_LSB_PER_G, z/IMU_LSB_PER_G);
  }
  if (n>k) imu.backlog=true;
  imu.lastData=now;
}
inline uint8_t motionState() {
  uint32_t now=millis();
  if (imu.fallLatched) return MS_FALL;
  if (!imu.present) return MS_NO_SENSOR;
  if (imu.inFf) return MS_FREE_FALL;
  if (imu.impactOpen || (imu.impactAt && now-imu.impactAt<IMPACT_SHOW_MS)) return MS_IMPACT;
  if (imu.rash) return MS_RASH;
  if (imu.rapidAt && now-imu.rapidAt<RAPID_SHOW_MS) return MS_RAPID;
  return imu.rms>=0.10f ? MS_ACTIVE : MS_STILL;
}

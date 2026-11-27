#pragma once
#include <Wire.h>
#include <math.h>
// MPU6050 accelerometer path from direct-esp32 v1.7. Limits and detector logic are unchanged.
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

static const uint8_t IMU_ADDR=0x68;
static const uint32_t IMU_READ_MS=50;
static const float IMU_LSB_PER_G=2048.0f;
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
inline void imuFifoReset() { imuWrite(0x6A, 0x44); }
inline uint8_t imuDlpf(uint16_t hz) { return hz>=200?2:hz>=100?3:4; }
inline bool imuSetRate() {
  bool ok=imuWrite(0x1A, imuDlpf(mcfg.imuHz));
  ok=imuWrite(0x19, (uint8_t)(1000/mcfg.imuHz-1))&&ok;
  if (imu.who!=0x68) imuWrite(0x1D, imuDlpf(mcfg.imuHz));
  return ok;
}
inline void imuResetDetectors() {
  imu.first=true; imu.ffRun=0; imu.inFf=false; imu.impactOpen=false; imu.rash=false; imu.rashSince=0; imu.backlog=false;
}
inline bool imuInit() {
  imu.lastInitTry=millis();
  uint8_t who=0;
  if (!imuRead(0x75, &who, 1)) return false;
  imu.who=who;
  bool ok=imuWrite(0x6B, 0x80); delay(100);
  ok=imuWrite(0x6B, 0x01)&&ok; delay(10);
  ok=imuSetRate()&&ok;
  ok=imuWrite(0x1C, 0x18)&&ok;
  ok=imuWrite(0x38, 0x00)&&ok;
  ok=imuWrite(0x23, 0x00)&&ok; ok=imuWrite(0x6A, 0x04)&&ok; delay(2);
  ok=imuWrite(0x6A, 0x40)&&ok;
  ok=imuWrite(0x23, 0x08)&&ok;
  if (!ok) return false;
  imu.present=true; imu.lastData=imu.lastRead=millis(); imu.rateCount=0;
  imuResetDetectors();
  if (who==0x68) logEvent("MPU6050 found (WHO_AM_I 0x68): +/-16 g, %u samples/s", (unsigned)mcfg.imuHz);
  else logEvent("motion sensor found but WHO_AM_I is 0x%02X, not 0x68: a clone or other chip. Readings may differ", (unsigned)who);
  return true;
}
inline void imuLost(const char* why) {
  imu.present=false; imu.lastInitTry=millis();
  logEvent("MPU6050 lost: %s. Retrying every 2 s", why);
}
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
  uint8_t b[2];
  if (!imuRead(0x72, b, 2)) { imuLost("no answer on I2C"); return; }
  uint16_t cnt=((uint16_t)b[0]<<8)|b[1];
  if (cnt>=1020 || cnt%6) {
    imuFifoReset(); imu.overflows++; imu.first=true;
    if (now-imu.lastOvfLog>=5000) { logEvent("MPU6050 FIFO overflow (%u so far): samples were lost", (unsigned)imu.overflows); imu.lastOvfLog=now; }
    return;
  }
  uint16_t n=cnt/6;
  if (!n) { if (now-imu.lastData>500) imuLost("no new samples for 0.5 s"); return; }
  uint8_t chunks=0, buf[120];
  while (n && chunks<4) {
    uint8_t k=n>20?20:(uint8_t)n;
    if (!imuRead(0x74, buf, k*6)) { imuLost("FIFO read failed"); return; }
    for (uint8_t s=0;s<k;s++) {
      const uint8_t* q=buf+s*6;
      int16_t x=(int16_t)((q[0]<<8)|q[1]), y=(int16_t)((q[2]<<8)|q[3]), z=(int16_t)((q[4]<<8)|q[5]);
      imuSample(x/IMU_LSB_PER_G, y/IMU_LSB_PER_G, z/IMU_LSB_PER_G);
    }
    n-=k; chunks++;
  }
  if (n) imu.backlog=true;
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

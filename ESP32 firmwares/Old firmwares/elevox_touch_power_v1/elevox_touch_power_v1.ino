/*
  elevox_touch_power_v1_1.ino
  v1.1: removed touchSetCycles() (not in arduino-esp32 core 3.x). Touch timing uses core defaults.
  Elevox harness node, ESP32-WROOM-32UE-N4 (ESP32-D0WD-V3, 4 MB flash, no PSRAM)

  What it does
  - Power connected: firmware starts in OFF state (Wi-Fi off, sensing off, LEDs dark,
    light sleep between 50 ms button polls).
  - Hold the button 3 s: turns ON. Blue LED blinks for 3 s, then the LED goes dark.
    Hold 3 s again while ON: turns OFF.
  - Short press (under 1 s), ON or OFF: battery colour shown for 3 s.
        >= 50 %  green
        20-49 %  red + green (yellow)
        15-19 %  red
        < 15 %   red blinking. While ON it blinks on its own, no press needed.
  - Touch sensing on two hooks (ESP32 touch peripheral). Grounding a hook pulls its
    count down hard; a hand pulls it down less. Live values:
        * Arduino Serial Plotter (115200 baud): HookA / HookB raw counts
        * Wi-Fi page: join "Elevox-Touch-XXXX" (open, bench only), open http://192.168.4.1/

  Hook state labels (FREE / CONTACT / GROUND) are display only. They are NOT an
  anchored / not-anchored safety decision and do not change the EN362 status of the
  connector.

  Build: Arduino IDE, "esp32 by Espressif Systems" core 3.0.x, board "ESP32 Dev Module",
  Flash Size 4MB, Partition "Default 4MB with spiffs". Fit the U.FL antenna before power-up.

  Pin map below is the rev A14/A15 ESP32 board map. Check it against the A19 board.
*/

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_attr.h"

// ============================ CONFIG ============================

// ---- Pins ----
static const uint8_t HOOK_A_PIN = 12;   // T5, hook A (red wire). GPIO12 is a boot strap: hook must not be pulled HIGH at reset.
static const uint8_t HOOK_B_PIN = 14;   // T6, hook B (blue wire)
static const uint8_t LED_R_PIN  = 18;
static const uint8_t LED_G_PIN  = 19;
static const uint8_t LED_B_PIN  = 23;
static const bool    LED_ACTIVE_LOW = true;   // common-anode RGB on 3V3: LOW = on
static const uint8_t VBAT_PIN   = 34;         // VBAT through 100k/100k divider
static const float   VBAT_DIVIDER = 2.0f;
static const uint8_t BTN_PIN    = 35;         // SW1 to VO through 47k/100k divider (pressed = high voltage)

// Button read mode. 1 = analog threshold (A9+ board: divider from VO, works down to a 3.0 V cell).
// 0 = plain digital input, pressed = LOW (needs an external pull-up; GPIO35 has no internal pull).
#define BTN_ANALOG 1
static const uint16_t BTN_THRESH_MV = 1000;

// ---- Button timing ----
static const uint32_t BTN_DEBOUNCE_MS    = 30;
static const uint32_t LONG_PRESS_MS      = 3000;   // ON / OFF hold
static const uint32_t SHORT_PRESS_MAX_MS = 1000;   // battery check press

// ---- LED timing ----
static const uint32_t BLUE_BLINK_MS   = 3000;   // after power ON
static const uint32_t BLUE_HALF_MS    = 250;    // 2 Hz blink
static const uint32_t BATT_SHOW_MS    = 3000;   // LED lit time after a press
static const uint32_t CRIT_HALF_MS    = 500;    // 1 Hz red blink below 15 %
static const bool     CRIT_BLINK_WHEN_OFF = false;  // true = red blink below 15 % even in OFF state (costs battery)

// ---- Battery ----
static const float    BATT_CRIT_PCT = 15.0f;
static const float    BATT_LOW_PCT  = 20.0f;
static const float    BATT_MID_PCT  = 50.0f;
static const float    BATT_HYST_PCT = 2.0f;     // margin needed to move UP a band
static const uint32_t BATT_PERIOD_MS = 500;

// ---- Touch sensing ----
// Each frame = TOUCH_SAMPLES reads per hook, spaced by a random 4..7 ms gap.
// The random gap spreads samples over about 11 mains cycles at varying phase, so the
// median does not lock onto one point of the 50 Hz hum (the slow beat seen on A19).
static const int      TOUCH_SAMPLES     = 40;
static const uint32_t TOUCH_GAP_MIN_MS  = 4;
static const uint32_t TOUCH_GAP_MAX_MS  = 7;
// Touch timing: core defaults (new value roughly every 28 ms). touchSetCycles() does not
// exist in core 3.x, so it is not called. Successive FSM values land at shifting points of
// the 20 ms mains cycle, so the frame median still averages the hum out.

// Baseline (taken automatically after the blue blink, hooks must be free and still)
static const int      BASE_FRAMES      = 10;
static const uint16_t BASE_MIN_COUNT   = 50;
static const uint8_t  BASE_STABLE_PCT  = 5;     // max spread over BASE_FRAMES, % of level

// Display labels, % of own free baseline
static const float    CONTACT_PCT    = 85.0f;   // at or below: CONTACT (hand, body)
static const float    GROUND_PCT     = 20.0f;   // at or below: GROUND (earthed metal)
static const uint8_t  RELEASE_FRAMES = 3;       // frames needed to move back toward FREE

// ---- Wi-Fi page ----
#define ENABLE_WEB 1
static const uint32_t OFF_POLL_MS = 50;         // light-sleep step in OFF state
#define OFF_LIGHT_SLEEP 1

// ===================== TYPES (declared before first use) =====================

enum PowerState : uint8_t { PS_OFF = 0, PS_ON = 1 };
enum BattBand   : uint8_t { BB_CRITICAL = 0, BB_LOW = 1, BB_MID = 2, BB_HIGH = 3 };
enum HookState  : uint8_t { HS_NO_BASE = 0, HS_FREE = 1, HS_CONTACT = 2, HS_GROUND = 3 };

struct OcvPoint { uint16_t mv; uint8_t pct; };

struct ButtonCtx {
  bool     stable;
  bool     lastRaw;
  uint32_t rawSince;
  uint32_t pressAt;
  bool     longDone;
};

struct HookTrack {
  uint16_t  hist[BASE_FRAMES];
  uint8_t   idx;
  uint8_t   count;
  uint16_t  base;
  HookState st;
  uint8_t   releaseCount;
  float     pct;
};

struct Snapshot {
  uint32_t  seq;
  uint16_t  aMed, aMin, aMax;
  uint16_t  bMed, bMin, bMax;
  uint16_t  aBase, bBase;
  float     aPct, bPct;
  HookState aSt, bSt;
};

// ============================ STATE ============================

// Generic NMC open-circuit curve. Refit from a logged slow discharge of the DMEGC cell.
static const OcvPoint OCV[] = {
  {3000, 0}, {3300, 5}, {3450, 10}, {3550, 15}, {3620, 20}, {3680, 30},
  {3730, 40}, {3770, 50}, {3820, 60}, {3880, 70}, {3960, 80}, {4060, 90}, {4200, 100}
};
static const int OCV_N = sizeof(OCV) / sizeof(OCV[0]);

static volatile PowerState gPower = PS_OFF;
static ButtonCtx gBtn = {false, false, 0, 0, false};

static uint32_t gBlueStart = 0;
static uint32_t gBlueUntil = 0;
static uint32_t gShowUntil = 0;

static float    gBattGain   = 1.0f;
static float    gVbatFilt   = 0.0f;
static float    gBattPct    = 0.0f;
static BattBand gBand       = BB_HIGH;
static bool     gBattInit   = false;
static uint32_t gLastBatt   = 0;

static HookTrack gTrkA;
static HookTrack gTrkB;
static volatile bool     gRezero = true;
static volatile uint32_t gBaseNotBefore = 0;

static portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
static Snapshot gSnap = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0f, 0.0f, HS_NO_BASE, HS_NO_BASE};
static uint32_t gLastPrintedSeq = 0;

static Preferences gPrefs;

// Survives software / watchdog / panic resets (not power loss). Lets a crash while ON
// resume ON instead of going silently dark mid-shift.
static const uint32_t RTC_ON_MAGIC = 0xE1E70001UL;
RTC_NOINIT_ATTR static uint32_t rtcOnMagic;

#if ENABLE_WEB
static WebServer gServer(80);
static char gSsid[32];
#endif

// ============================ HELPERS ============================

static inline bool timeBefore(uint32_t now, uint32_t until) {
  return (int32_t)(until - now) > 0;
}

static const char* hookName(HookState s) {
  switch (s) {
    case HS_FREE:    return "FREE";
    case HS_CONTACT: return "CONTACT";
    case HS_GROUND:  return "GROUND";
    default:         return "NO BASE";
  }
}

static const char* bandName(BattBand b) {
  switch (b) {
    case BB_CRITICAL: return "CRITICAL";
    case BB_LOW:      return "LOW";
    case BB_MID:      return "MID";
    default:          return "HIGH";
  }
}

static void ledWrite(bool r, bool g, bool b) {
  digitalWrite(LED_R_PIN, (r != LED_ACTIVE_LOW) ? HIGH : LOW);
  digitalWrite(LED_G_PIN, (g != LED_ACTIVE_LOW) ? HIGH : LOW);
  digitalWrite(LED_B_PIN, (b != LED_ACTIVE_LOW) ? HIGH : LOW);
}

static Snapshot readSnapshot() {
  Snapshot s;
  portENTER_CRITICAL(&gMux);
  s = gSnap;
  portEXIT_CRITICAL(&gMux);
  return s;
}

// ============================ BATTERY ============================

static float mvToPct(float mv) {
  if (mv <= OCV[0].mv) return 0.0f;
  if (mv >= OCV[OCV_N - 1].mv) return 100.0f;
  for (int i = 1; i < OCV_N; i++) {
    if (mv <= OCV[i].mv) {
      float span = (float)(OCV[i].mv - OCV[i - 1].mv);
      float f = (mv - OCV[i - 1].mv) / span;
      return OCV[i - 1].pct + f * (float)(OCV[i].pct - OCV[i - 1].pct);
    }
  }
  return 100.0f;
}

static BattBand bandFor(float pct) {
  if (pct < BATT_CRIT_PCT) return BB_CRITICAL;
  if (pct < BATT_LOW_PCT)  return BB_LOW;
  if (pct < BATT_MID_PCT)  return BB_MID;
  return BB_HIGH;
}

static float readVbatRawMv() {
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(VBAT_PIN);
  return (sum / 8.0f) * VBAT_DIVIDER;
}

static void updateBattery() {
  float mv = readVbatRawMv() * gBattGain;
  if (!gBattInit) {
    gVbatFilt = mv;
  } else {
    gVbatFilt += 0.2f * (mv - gVbatFilt);
  }
  gBattPct = mvToPct(gVbatFilt);

  BattBand raw = bandFor(gBattPct);
  if (!gBattInit) {
    gBand = raw;
    gBattInit = true;
  } else if (raw < gBand) {
    gBand = raw;                                   // down: immediate
  } else if (raw > gBand) {
    BattBand up = bandFor(gBattPct - BATT_HYST_PCT);  // up: needs margin
    if (up > gBand) gBand = up;
  }
}

// ============================ LEDS ============================

static void showBattery(uint32_t now) {
  gShowUntil = now + BATT_SHOW_MS;
}

static void updateLeds(uint32_t now) {
  // 1. Power-on confirmation
  if (timeBefore(now, gBlueUntil)) {
    bool on = (((now - gBlueStart) / BLUE_HALF_MS) % 2) == 0;
    ledWrite(false, false, on);
    return;
  }

  bool showing = timeBefore(now, gShowUntil);

  // 2. Critical battery: red blink. Automatic while ON, on press while OFF.
  if (gBand == BB_CRITICAL && (gPower == PS_ON || CRIT_BLINK_WHEN_OFF || showing)) {
    bool on = ((now / CRIT_HALF_MS) % 2) == 0;
    ledWrite(on, false, false);
    return;
  }

  // 3. Battery colour for 3 s after a press
  if (showing) {
    switch (gBand) {
      case BB_LOW:  ledWrite(true,  false, false); break;   // red
      case BB_MID:  ledWrite(true,  true,  false); break;   // yellow
      case BB_HIGH: ledWrite(false, true,  false); break;   // green
      default:      ledWrite(true,  false, false); break;
    }
    return;
  }

  ledWrite(false, false, false);
}

// ============================ POWER STATE ============================

static void powerOn(uint32_t now) {
  gPower = PS_ON;
  rtcOnMagic = RTC_ON_MAGIC;
  gBlueStart = now;
  gBlueUntil = now + BLUE_BLINK_MS;
  gShowUntil = 0;
  gBaseNotBefore = now + BLUE_BLINK_MS;   // baseline only after the blink, hands off
  gRezero = true;

#if ENABLE_WEB
  WiFi.mode(WIFI_AP);
  WiFi.softAP(gSsid);
  gServer.begin();
#endif

  Serial.println();
  Serial.println("[PWR] ON. Keep both hooks free and still for baseline.");
#if ENABLE_WEB
  Serial.printf("[WEB] SSID %s  http://%s/\n", gSsid, WiFi.softAPIP().toString().c_str());
#endif
}

static void powerOff(uint32_t now) {
  (void)now;
  gPower = PS_OFF;
  rtcOnMagic = 0;
  gBlueUntil = 0;
  gShowUntil = 0;

#if ENABLE_WEB
  gServer.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
#endif

  ledWrite(false, false, false);
  Serial.println("[PWR] OFF");
}

// ============================ BUTTON ============================

static bool buttonRaw() {
#if BTN_ANALOG
  return analogReadMilliVolts(BTN_PIN) > BTN_THRESH_MV;
#else
  return digitalRead(BTN_PIN) == LOW;
#endif
}

static void pollButton(uint32_t now) {
  bool raw = buttonRaw();
  if (raw != gBtn.lastRaw) {
    gBtn.lastRaw = raw;
    gBtn.rawSince = now;
  }

  if (raw != gBtn.stable && (now - gBtn.rawSince) >= BTN_DEBOUNCE_MS) {
    gBtn.stable = raw;
    if (raw) {
      gBtn.pressAt = now;
      gBtn.longDone = false;
    } else {
      uint32_t held = now - gBtn.pressAt;
      if (!gBtn.longDone && held < SHORT_PRESS_MAX_MS) showBattery(now);
    }
  }

  if (gBtn.stable && !gBtn.longDone && (now - gBtn.pressAt) >= LONG_PRESS_MS) {
    gBtn.longDone = true;              // act once per hold, at the 3 s mark
    if (gPower == PS_OFF) powerOn(now);
    else                  powerOff(now);
  }
}

// ============================ TOUCH ============================

static void sortSmall(uint16_t* v, int n) {
  for (int i = 1; i < n; i++) {
    uint16_t x = v[i];
    int j = i - 1;
    while (j >= 0 && v[j] > x) { v[j + 1] = v[j]; j--; }
    v[j + 1] = x;
  }
}

static void resetTrack(HookTrack& t) {
  memset(&t, 0, sizeof(t));
  t.st = HS_NO_BASE;
}

static void pushHist(HookTrack& t, uint16_t v) {
  t.hist[t.idx] = v;
  t.idx = (uint8_t)((t.idx + 1) % BASE_FRAMES);
  if (t.count < BASE_FRAMES) t.count++;
}

static bool histStable(const HookTrack& t, uint16_t& avgOut) {
  if (t.count < BASE_FRAMES) return false;
  uint16_t lo = 0xFFFF, hi = 0;
  uint32_t sum = 0;
  for (int i = 0; i < BASE_FRAMES; i++) {
    uint16_t v = t.hist[i];
    if (v < lo) lo = v;
    if (v > hi) hi = v;
    sum += v;
  }
  if (lo < BASE_MIN_COUNT) return false;
  if ((uint32_t)(hi - lo) * 100UL > (uint32_t)BASE_STABLE_PCT * hi) return false;
  avgOut = (uint16_t)(sum / BASE_FRAMES);
  return true;
}

static void updateHookState(HookTrack& t, uint16_t med) {
  if (t.base == 0) {
    t.st = HS_NO_BASE;
    t.pct = 0.0f;
    return;
  }
  t.pct = 100.0f * (float)med / (float)t.base;
  HookState target = HS_FREE;
  if (t.pct <= GROUND_PCT)       target = HS_GROUND;
  else if (t.pct <= CONTACT_PCT) target = HS_CONTACT;

  if (t.st == HS_NO_BASE || target > t.st) {      // more contact: immediate
    t.st = target;
    t.releaseCount = 0;
  } else if (target < t.st) {                     // less contact: needs RELEASE_FRAMES
    if (++t.releaseCount >= RELEASE_FRAMES) {
      t.st = target;
      t.releaseCount = 0;
    }
  } else {
    t.releaseCount = 0;
  }
}

static void touchTask(void* arg) {
  (void)arg;
  static uint16_t sa[TOUCH_SAMPLES];
  static uint16_t sb[TOUCH_SAMPLES];
  bool configured = false;
  uint32_t seq = 0;
  uint32_t lastWaitMsg = 0;

  for (;;) {
    if (gPower != PS_ON) {
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }

    if (!configured) {
      (void)touchRead(HOOK_A_PIN);   // first read initialises the touch peripheral
      (void)touchRead(HOOK_B_PIN);
      vTaskDelay(pdMS_TO_TICKS(30));
      configured = true;
    }

    if (gRezero) {
      gRezero = false;
      resetTrack(gTrkA);
      resetTrack(gTrkB);
    }

    for (int i = 0; i < TOUCH_SAMPLES; i++) {
      sa[i] = (uint16_t)touchRead(HOOK_A_PIN);
      sb[i] = (uint16_t)touchRead(HOOK_B_PIN);
      uint32_t gap = (uint32_t)random((long)TOUCH_GAP_MIN_MS, (long)TOUCH_GAP_MAX_MS + 1);
      vTaskDelay(pdMS_TO_TICKS(gap));
    }
    sortSmall(sa, TOUCH_SAMPLES);
    sortSmall(sb, TOUCH_SAMPLES);
    uint16_t aMed = sa[TOUCH_SAMPLES / 2];
    uint16_t bMed = sb[TOUCH_SAMPLES / 2];

    pushHist(gTrkA, aMed);
    pushHist(gTrkB, bMed);

    uint32_t now = millis();
    if (gTrkA.base == 0 && !timeBefore(now, gBaseNotBefore)) {
      uint16_t avgA = 0, avgB = 0;
      if (histStable(gTrkA, avgA) && histStable(gTrkB, avgB)) {
        gTrkA.base = avgA;
        gTrkB.base = avgB;
        Serial.printf("[BASE] A=%u B=%u\n", (unsigned)avgA, (unsigned)avgB);
      } else if (now - lastWaitMsg > 5000) {
        lastWaitMsg = now;
        Serial.println("[BASE] waiting: hooks not steady (keep them free and still)");
      }
    }

    updateHookState(gTrkA, aMed);
    updateHookState(gTrkB, bMed);

    Snapshot s;
    s.seq  = ++seq;
    s.aMed = aMed; s.aMin = sa[0]; s.aMax = sa[TOUCH_SAMPLES - 1];
    s.bMed = bMed; s.bMin = sb[0]; s.bMax = sb[TOUCH_SAMPLES - 1];
    s.aBase = gTrkA.base; s.bBase = gTrkB.base;
    s.aPct = gTrkA.pct;   s.bPct = gTrkB.pct;
    s.aSt  = gTrkA.st;    s.bSt  = gTrkB.st;

    portENTER_CRITICAL(&gMux);
    gSnap = s;
    portEXIT_CRITICAL(&gMux);
  }
}

// ============================ WEB PAGE ============================

#if ENABLE_WEB
static const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Elevox touch v1.1</title>
<style>
body{font-family:system-ui,sans-serif;background:#111318;color:#d8dbe2;margin:14px}
h3{margin:0 0 10px}
.row{display:flex;gap:10px;flex-wrap:wrap;margin:8px 0;align-items:center}
.card{background:#1c1f27;padding:8px 12px;border-radius:8px;min-width:150px}
.v{font-size:22px;color:#fff;font-weight:600}
.s{font-size:12px;color:#9aa0ad}
canvas{width:100%;height:280px;background:#181b22;border-radius:8px}
button{background:#2b3140;color:#fff;border:0;border-radius:6px;padding:8px 14px}
.k{display:inline-block;width:10px;height:10px;border-radius:2px;margin-right:4px}
</style></head><body>
<h3>Elevox touch v1.1</h3>
<div class="row">
 <div class="card"><span class="k" style="background:#6c9cff"></span>Hook A<div class="v" id="a">-</div><div class="s" id="as">-</div></div>
 <div class="card"><span class="k" style="background:#ff6c9c"></span>Hook B<div class="v" id="b">-</div><div class="s" id="bs">-</div></div>
 <div class="card">Battery<div class="v" id="bt">-</div><div class="s" id="bv">-</div></div>
 <button onclick="fetch('/zero')">Re-zero (hooks free)</button>
</div>
<canvas id="c" width="1000" height="280"></canvas>
<p class="s">Touch count, last 20 s, frame median. Lower = more capacitance (hand, grounded metal). Labels are display only, not a safety decision.</p>
<script>
const W=20000,pts=[];let last=-1;
const cv=document.getElementById('c'),g=cv.getContext('2d');
function draw(){
 const t=Date.now();while(pts.length&&t-pts[0].t>W)pts.shift();
 g.clearRect(0,0,cv.width,cv.height);if(!pts.length)return;
 let lo=1e9,hi=-1e9;for(const p of pts){lo=Math.min(lo,p.a,p.b);hi=Math.max(hi,p.a,p.b);}
 if(hi-lo<10){hi+=5;lo-=5;}const pd=(hi-lo)*0.08;lo-=pd;hi+=pd;
 const X=p=>cv.width-(t-p.t)/W*cv.width,Y=v=>cv.height-(v-lo)/(hi-lo)*cv.height;
 g.fillStyle='#7d8492';g.font='13px sans-serif';
 g.fillText(Math.round(hi),6,16);g.fillText(Math.round(lo),6,cv.height-6);
 for(const [k,col] of [['a','#6c9cff'],['b','#ff6c9c']]){
  g.strokeStyle=col;g.lineWidth=2;g.beginPath();
  pts.forEach((p,i)=>{if(i)g.lineTo(X(p),Y(p[k]));else g.moveTo(X(p),Y(p[k]));});
  g.stroke();
 }
}
function pc(v,b){return b?(' | '+v.toFixed(0)+' % of free'):''}
async function poll(){
 try{
  const d=await (await fetch('/data')).json();
  if(d.on&&d.seq!==last){last=d.seq;pts.push({t:Date.now(),a:d.a,b:d.b});}
  document.getElementById('a').textContent=d.on?d.a:'OFF';
  document.getElementById('b').textContent=d.on?d.b:'OFF';
  document.getElementById('as').textContent=d.aSt+pc(d.aPct,d.aBase);
  document.getElementById('bs').textContent=d.bSt+pc(d.bPct,d.bBase);
  document.getElementById('bt').textContent=d.pct+' %';
  document.getElementById('bv').textContent=(d.vbat/1000).toFixed(2)+' V | '+d.band;
 }catch(e){}
 setTimeout(poll,200);
}
poll();setInterval(draw,200);
</script></body></html>)HTML";

static void handleRoot() {
  gServer.send_P(200, "text/html", INDEX_HTML);
}

static void handleData() {
  Snapshot s = readSnapshot();
  char buf[420];
  snprintf(buf, sizeof(buf),
    "{\"on\":%d,\"seq\":%lu,\"a\":%u,\"b\":%u,\"aMin\":%u,\"aMax\":%u,\"bMin\":%u,\"bMax\":%u,"
    "\"aBase\":%u,\"bBase\":%u,\"aPct\":%.1f,\"bPct\":%.1f,\"aSt\":\"%s\",\"bSt\":\"%s\","
    "\"vbat\":%lu,\"pct\":%d,\"band\":\"%s\"}",
    gPower == PS_ON ? 1 : 0, (unsigned long)s.seq,
    (unsigned)s.aMed, (unsigned)s.bMed, (unsigned)s.aMin, (unsigned)s.aMax,
    (unsigned)s.bMin, (unsigned)s.bMax, (unsigned)s.aBase, (unsigned)s.bBase,
    (double)s.aPct, (double)s.bPct, hookName(s.aSt), hookName(s.bSt),
    (unsigned long)(gVbatFilt + 0.5f), (int)(gBattPct + 0.5f), bandName(gBand));
  gServer.sendHeader("Cache-Control", "no-store");
  gServer.send(200, "application/json", buf);
}

static void handleZero() {
  gRezero = true;
  gBaseNotBefore = millis();
  gServer.send(200, "text/plain", "ok");
  Serial.println("[BASE] re-zero requested");
}
#endif

// ============================ SERIAL ============================
// Commands: z = re-zero hooks | b = battery status | cal <mV> = trim battery reading
//           to a meter value | calclear = remove trim

static void handleSerial() {
  static char line[32];
  static uint8_t len = 0;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (len < sizeof(line) - 1) line[len++] = c;
      continue;
    }
    line[len] = '\0';
    len = 0;

    if (strcmp(line, "z") == 0) {
      gRezero = true;
      gBaseNotBefore = millis();
      Serial.println("[BASE] re-zero requested");
    } else if (strcmp(line, "b") == 0) {
      Serial.printf("[BATT] %.0f mV  %.0f %%  %s  gain %.4f\n",
                    (double)gVbatFilt, (double)gBattPct, bandName(gBand), (double)gBattGain);
    } else if (strncmp(line, "cal ", 4) == 0) {
      float trueMv = (float)atof(line + 4);
      float measured = readVbatRawMv();
      float g = (measured > 100.0f) ? trueMv / measured : 0.0f;
      if (g > 0.8f && g < 1.2f) {
        gBattGain = g;
        gPrefs.putFloat("gain", g);
        gBattInit = false;
        updateBattery();
        Serial.printf("[BATT] gain %.4f saved\n", (double)g);
      } else {
        Serial.println("[BATT] cal refused (gain outside 0.8..1.2)");
      }
    } else if (strcmp(line, "calclear") == 0) {
      gBattGain = 1.0f;
      gPrefs.remove("gain");
      gBattInit = false;
      updateBattery();
      Serial.println("[BATT] gain cleared");
    }
  }
}

// ============================ SETUP / LOOP ============================

void setup() {
  ledWrite(false, false, false);       // set level before enabling outputs: no flash at boot
  pinMode(LED_R_PIN, OUTPUT);
  pinMode(LED_G_PIN, OUTPUT);
  pinMode(LED_B_PIN, OUTPUT);
#if !BTN_ANALOG
  pinMode(BTN_PIN, INPUT);
#endif

  Serial.begin(115200);
  analogReadResolution(12);

  gPrefs.begin("elxbatt", false);
  gBattGain = gPrefs.getFloat("gain", 1.0f);
  if (gBattGain < 0.8f || gBattGain > 1.2f) gBattGain = 1.0f;

  for (int i = 0; i < 5; i++) updateBattery();
  gLastBatt = millis();

  resetTrack(gTrkA);
  resetTrack(gTrkB);

#if ENABLE_WEB
  uint64_t mac = ESP.getEfuseMac();
  snprintf(gSsid, sizeof(gSsid), "Elevox-Touch-%04X", (unsigned)((mac >> 32) & 0xFFFF));
  gServer.on("/", handleRoot);
  gServer.on("/data", handleData);
  gServer.on("/zero", handleZero);
  WiFi.mode(WIFI_OFF);
#endif

  xTaskCreatePinnedToCore(touchTask, "touch", 4096, nullptr, 2, nullptr, 1);

  Serial.println();
  Serial.println("Elevox touch + power v1.1. State: OFF. Hold button 3 s to start.");
  Serial.printf("[BATT] %.0f mV  %.0f %%  %s\n", (double)gVbatFilt, (double)gBattPct, bandName(gBand));

  // Fresh power-up and brownout start OFF. A crash or software reset while ON resumes ON.
  esp_reset_reason_t why = esp_reset_reason();
  bool crashReset = (why == ESP_RST_SW || why == ESP_RST_PANIC || why == ESP_RST_INT_WDT ||
                     why == ESP_RST_TASK_WDT || why == ESP_RST_WDT);
  if (crashReset && rtcOnMagic == RTC_ON_MAGIC) {
    Serial.printf("[PWR] reset reason %d while ON: resuming\n", (int)why);
    powerOn(millis());
  } else {
    rtcOnMagic = 0;
  }
}

void loop() {
  uint32_t now = millis();

  pollButton(now);

  if (now - gLastBatt >= BATT_PERIOD_MS) {
    gLastBatt = now;
    updateBattery();
  }

  updateLeds(now);
  handleSerial();

  if (gPower == PS_ON) {
#if ENABLE_WEB
    gServer.handleClient();
#endif
    Snapshot s = readSnapshot();
    if (s.seq != gLastPrintedSeq) {
      gLastPrintedSeq = s.seq;
      // Arduino Serial Plotter format
      Serial.printf("HookA:%u,HookB:%u\n", (unsigned)s.aMed, (unsigned)s.bMed);
    }
    delay(2);
    return;
  }

  // OFF state
#if OFF_LIGHT_SLEEP
  if (!gBtn.stable && !gBtn.lastRaw) {
    Serial.flush();
    esp_sleep_enable_timer_wakeup((uint64_t)OFF_POLL_MS * 1000ULL);
    esp_light_sleep_start();               // GPIO levels (LEDs) are kept in light sleep
    return;
  }
#endif
  delay(10);
}

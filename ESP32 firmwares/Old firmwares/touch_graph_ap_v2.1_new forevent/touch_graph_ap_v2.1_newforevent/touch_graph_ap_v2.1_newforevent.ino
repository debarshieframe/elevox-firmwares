#include <WiFi.h>
#include <WebServer.h>

// ---------------- Pins (Elevox Harness A14 schematic) ----------------
const int touchPin1 = 12;   // TOUCH_A -> Hook A
const int touchPin2 = 14;   // TOUCH_B -> Hook B
const int PIN_BTN   = 35;   // PWR_BTN  : pressed = HIGH (R6 10k pull-down)
const int PIN_VBAT  = 34;   // VBAT_SNS : battery / 2 (R4/R5 100k divider)
const int PIN_LED_R = 18;   // LED_R  (common-anode RGB, LOW = ON)
const int PIN_LED_G = 19;   // LED_G
const int PIN_LED_B = 23;   // LED_B
const int PIN_BUZ   = 25;   // BUZ    : active buzzer via Q1, HIGH = sound

// ---------------- Settings ----------------
const int numSamples = 10;

// Contact detection (per hook). Each hook learns its own idle baseline at power-on,
// so the two hooks can have different raw levels.
const float CONTACT_PCT_A = 10.0;   // Hook A: % change from baseline = contact
const float CONTACT_PCT_B = 10.0;   // Hook B: lower this if Hook B's signal is weak
const float RELEASE_FACTOR = 0.7;   // release when change < 70% of contact level (hysteresis)
const float CROSS_RATIO = 0.5;      // if one hook moves < 50% of the other, it's crosstalk
const int   CAL_READINGS = 25;      // ~1 s of readings to learn baseline (keep hooks free!)
const float DRIFT_ALPHA = 0.005;    // slow baseline tracking while not in contact

const char *AP_SSID = "Elevox-Touch";      // open WiFi, no password

const unsigned long HOLD_MS      = 3000;   // hold 3 s  -> ON / OFF
const unsigned long SHORT_MS     = 1000;   // tap < 1 s -> show battery
const unsigned long WHITE_MS     = 3000;   // white blink on ON / OFF
const unsigned long BATT_SHOW_MS = 4000;   // battery colour shown for 4 s
const unsigned long WHITE_BLINK  = 250;    // white blink half-period
const unsigned long LOW_BLINK    = 500;    // low-battery red blink half-period

const float VBAT_DIVIDER = 2.0;            // (R4 + R5) / R5

// LED colours (0..255). Tune here if yellow / white look off on your LED.
const uint8_t C_WHITE[3]  = {255, 255, 255};
const uint8_t C_GREEN[3]  = {0, 255, 0};
const uint8_t C_YELLOW[3] = {127, 127, 0};
const uint8_t C_RED[3]    = {255, 0, 0};
const uint8_t C_OFF[3]    = {0, 0, 0};

// Buzzer patterns: ms durations, alternating ON, OFF, ON, ...
const uint16_t PAT_ON[]     = {80, 80, 80};          // power ON: two short beeps
const uint16_t PAT_OFF[]    = {600};                 // power OFF: one long beep
const uint16_t PAT_TAP[]    = {40};                  // short tap: chirp
const uint16_t PAT_CLIP[]   = {30};                  // a hook just made contact
const uint16_t PAT_LOWBAT[] = {60, 120, 60};         // low battery reminder
const uint16_t PAT_ALARM[]  = {150, 100, 150, 600};  // NO HOOK alarm (loops)
const uint8_t  N_ALARM = sizeof(PAT_ALARM) / sizeof(PAT_ALARM[0]);
#define BUZZ(p) buzzPlay(p, sizeof(p) / sizeof(p[0]))

// Fail-safe hook alarm: fast to declare unsafe, slow to declare safe
const unsigned long NOHOOK_ALARM_MS = 500;    // no hook for 0.5 s -> alarm
const unsigned long HOOK_SAFE_MS    = 1000;   // contact must hold 1 s to clear alarm
const unsigned long LOWBAT_CHIRP_MS = 60000;  // low-battery chirp every 60 s while ON

// ---------------- State ----------------
WebServer server(80);
int v1 = 0, v2 = 0;

float baseA = 0, baseB = 0;          // idle baselines
float devA = 0, devB = 0;            // % change from baseline
bool touchA = false, touchB = false; // contact state
int calCount = 0;                    // < CAL_READINGS while calibrating

bool deviceOn = false;

float vbat = 0;
int battPct = 100;
bool battCritical = false;          // < 20 %
unsigned long lastBattRead = 0;

bool whiteActive = false;  unsigned long whiteStart = 0;
bool battShow = false;     unsigned long battStart = 0;

bool btnRaw = false, btnStable = false, longDone = false;
unsigned long btnChange = 0, pressStart = 0;

// Buzzer state
const uint16_t *oneD = nullptr;  uint8_t oneN = 0, oneIdx = 0;  unsigned long oneStamp = 0;  // one-shot
bool alarmActive = false;        uint8_t alIdx = 0;             unsigned long alStamp = 0;   // looping alarm
bool alarmMuted = false;         // bench only, set from web page, cleared on power ON
bool hookArmed = false;          // alarm arms only after a hook has made contact once
bool noHookTiming = false;       unsigned long noHookSince = 0;
bool safeTiming = false;         unsigned long safeSince = 0;
bool prevTouchA = false, prevTouchB = false;
bool lowBatWas = false;          unsigned long lastLowChirp = 0;

const char PAGE[] = R"rawliteral(
<!DOCTYPE html><html><head><meta name="viewport" content="width=device-width,initial-scale=1"><title>Touch</title>
<style>
body{margin:0;font-family:sans-serif;background:#111;color:#eee}
#bar{display:flex;gap:8px;align-items:center;padding:6px 8px;height:28px;font-size:13px}
.h{padding:2px 8px;font-size:13px;height:16px;display:flex;gap:16px}
.t{background:#0a0;color:#fff;padding:0 6px;border-radius:3px;font-weight:bold}
.a{background:#d00;color:#fff;padding:0 6px;border-radius:3px;font-weight:bold}
canvas{display:block;width:100%;height:calc(100vh - 64px)}
select,button{background:#222;color:#eee;border:1px solid #555;padding:3px 8px}
</style></head><body>
<div id="bar">Window
<select id="w">
<option value="10000">10 s</option><option value="30000" selected>30 s</option><option value="60000">1 min</option>
<option value="300000">5 min</option><option value="900000">15 min</option><option value="3600000">1 h</option><option value="0">All</option>
</select>
<button onclick="dl()">Download CSV</button><button onclick="H.length=0;OFS=null;draw()">Clear</button><button onclick="align()">Align B to A</button><button onclick="fetch('/cal');OFS=null">Recalibrate</button>
<label><input type="checkbox" id="ao" checked onchange="draw()">Offset</label>
<label><input type="checkbox" id="mu" onchange="fetch('/mute?m='+(this.checked?1:0))">Mute alarm</label><span id="al"></span><span id="n"></span></div>
<div class="h"><span id="h1" style="color:#f44"></span><span id="h2" style="color:#4af"></span></div>
<canvas id="c"></canvas>
<script>
const H=[];let OFF=null,OFS=null,BA=0,BB=0,PA=0,PB=0,CAL=0;
const $=id=>document.getElementById(id),W=$('w');
// Hook B is shifted by OFS so its idle level sits on Hook A's idle level (graph only, raw data unchanged)
const val=(r,k)=>k===2&&OFS!==null&&$('ao').checked?r[2]-OFS:r[k];
function align(){
 const s=H.slice(-20);if(!s.length)return;
 OFS=Math.round(s.reduce((a,r)=>a+r[2]-r[1],0)/s.length);draw();
}
const lab=t=>new Date(t+OFF).toTimeString().slice(0,8);
const S=[[1,'#f44','Hook A'],[2,'#4af','Hook B']];

function draw(){
 const cv=$('c'),x=cv.getContext('2d'),w=cv.width=cv.clientWidth,h=cv.height=cv.clientHeight;
 const L=50,R=10,T=8,B=22,pw=w-L-R,ph=h-T-B;
 x.clearRect(0,0,w,h);
 if(!H.length)return;
 const now=H[H.length-1][0],win=+W.value,t0=win?now-win:H[0][0],span=now-t0||1;
 const d=H.filter(r=>r[0]>=t0);
 let lo=Infinity,hi=-Infinity;
 for(const r of d)for(const [k] of S){const v=val(r,k);if(v<lo)lo=v;if(v>hi)hi=v;}
 if(CAL){const a=BA*(1-PA/100);if(a<lo&&a>lo-(hi-lo))lo=a;}  // keep Hook A contact line in view
 lo-=2;hi+=2;
 const X=t=>L+(t-t0)/span*pw,Y=v=>T+ph-(v-lo)/(hi-lo)*ph;

 x.strokeStyle='#333';x.fillStyle='#aaa';x.font='11px sans-serif';x.lineWidth=1;
 x.textAlign='right';x.textBaseline='middle';
 for(let i=0;i<=4;i++){const v=lo+(hi-lo)*i/4,y=Y(v);x.beginPath();x.moveTo(L,y);x.lineTo(L+pw,y);x.stroke();x.fillText(v.toFixed(0),L-4,y);}
 x.textAlign='center';x.textBaseline='top';
 for(let i=0;i<=5;i++){const t=t0+span*i/5,px=X(t);x.beginPath();x.moveTo(px,T);x.lineTo(px,T+ph);x.stroke();x.fillText(lab(t),px,T+ph+4);}
 x.strokeStyle='#888';x.strokeRect(L,T,pw,ph);

 // contact levels (baseline +/- contact %) for each hook, dashed in hook colour
 if(CAL){
  const sh=OFS!==null&&$('ao').checked?OFS:0;
  x.setLineDash([4,4]);x.lineWidth=1;
  for(const [b,p,col,o] of [[BA,PA,'#f88',0],[BB,PB,'#8cf',sh]])for(const sg of [-1,1]){
   const v=b*(1+sg*p/100)-o;if(v<=lo||v>=hi)continue;
   x.strokeStyle=col;x.beginPath();x.moveTo(L,Y(v));x.lineTo(L+pw,Y(v));x.stroke();
  }
  x.setLineDash([]);
 }

 for(const [k,col] of S){
  x.strokeStyle=col;x.lineWidth=1.5;x.beginPath();x.moveTo(X(d[0][0]),Y(val(d[0],k)));
  let c=null,mn,mx;
  const flush=()=>{x.lineTo(c,Y(mn));x.lineTo(c,Y(mx));};
  for(const r of d){
   const px=Math.round(X(r[0])),v=val(r,k);
   if(px!==c){if(c!==null)flush();c=px;mn=mx=v;}
   else{if(v<mn)mn=v;if(v>mx)mx=v;}
  }
  flush();x.stroke();
 }

 x.textAlign='left';x.textBaseline='top';x.font='12px sans-serif';
 S.forEach(([k,col,name],i)=>{const lx=L+pw-150+i*75,ly=T+6;x.fillStyle=col;x.fillRect(lx,ly+4,14,3);x.fillStyle='#ddd';x.fillText(name,lx+18,ly);});
}

function dl(){
 const tz=new Date().getTimezoneOffset()*60000;
 let s='esp_ms,pc_time,hookA_pin12,hookB_pin14,contactA,contactB\n';
 for(const r of H)s+=r[0]+','+new Date(r[3]-tz).toISOString().slice(0,23).replace('T',' ')+','+r[1]+','+r[2]+','+r[4]+','+r[5]+'\n';
 const a=document.createElement('a');
 a.href=URL.createObjectURL(new Blob([s],{type:'text/csv'}));
 a.download='touch_log.csv';a.click();
}

async function tick(){
 try{
  const [ms,p,q,ba,bb,pa,pb,ta,tb,cal,al,mu,arm]=(await (await fetch('/d')).text()).split(',').map(Number);
  $('al').innerHTML=al?'<span class="a">NO HOOK ALARM'+(mu?' (muted)':'')+'</span>':(arm?'':'<span style="color:#888">alarm not armed</span>');
  $('mu').checked=!!mu;
  const pc=Date.now();BA=ba;BB=bb;PA=pa;PB=pb;CAL=cal;
  if(OFF===null||(H.length&&ms<H[H.length-1][0])){OFF=pc-ms;H.length=0;OFS=null;}
  H.push([ms,p,q,pc,ta,tb]);
  if(OFS===null&&CAL)OFS=Math.round(BB-BA);   // align using the learned baselines
  const on=OFS!==null&&$('ao').checked;
  const dv=(v,b)=>CAL?'  Δ'+(Math.abs(v-b)*100/b).toFixed(1)+'%':'  (calibrating...)';
  const tag=t=>t?' <span class="t">CONTACT</span>':'';
  $('h1').innerHTML='Hook A (Pin 12): '+p+dv(p,BA)+tag(ta);
  $('h2').innerHTML='Hook B (Pin 14): '+q+dv(q,BB)+(on?'  (graph offset '+(OFS>0?'-':'+')+Math.abs(OFS)+')':'')+tag(tb);
  $('n').textContent=H.length+' pts';
  draw();
 }catch(e){}
 setTimeout(tick,100);
}
W.onchange=draw;window.onresize=draw;
tick();
</script></body></html>
)rawliteral";

// ---------------- LED ----------------
void setColor(const uint8_t c[3]) {
  static int last = -1;
  int key = (c[0] << 16) | (c[1] << 8) | c[2];
  if (key == last) return;
  last = key;
  analogWrite(PIN_LED_R, 255 - c[0]);   // common anode: invert
  analogWrite(PIN_LED_G, 255 - c[1]);
  analogWrite(PIN_LED_B, 255 - c[2]);
}

bool blinkPhase(unsigned long halfPeriod) {
  return (millis() / halfPeriod) % 2 == 0;
}

void showBatteryColor() {
  if (battCritical)      setColor(blinkPhase(LOW_BLINK) ? C_RED : C_OFF);
  else if (battPct < 30) setColor(C_RED);
  else if (battPct < 60) setColor(C_YELLOW);
  else                   setColor(C_GREEN);
}

void updateLed() {
  unsigned long now = millis();

  // 1) White blink for 3 s after ON / OFF
  if (whiteActive) {
    if (now - whiteStart < WHITE_MS) { setColor(blinkPhase(WHITE_BLINK) ? C_WHITE : C_OFF); return; }
    whiteActive = false;
  }
  // 2) Battery colour for 4 s after short press
  if (battShow) {
    if (now - battStart < BATT_SHOW_MS) { showBatteryColor(); return; }
    battShow = false;
  }
  // 3) Automatic low-battery warning (< 20 %) while device is ON
  if (deviceOn && battCritical) { setColor(blinkPhase(LOW_BLINK) ? C_RED : C_OFF); return; }

  setColor(C_OFF);
}

void startWhiteBlink() {
  whiteActive = true;
  whiteStart = millis();
  battShow = false;
}

// ---------------- Buzzer (GPIO25, active buzzer, HIGH = sound) ----------------
void setBuzzer(bool on) {
  static int last = -1;
  if ((int)on == last) return;
  last = on;
  digitalWrite(PIN_BUZ, on ? HIGH : LOW);
}

void buzzPlay(const uint16_t *d, uint8_t n) {   // one-shot, overrides alarm while it plays
  oneD = d; oneN = n; oneIdx = 0; oneStamp = millis();
}

void startAlarm() {
  if (alarmActive) return;
  alarmActive = true; alIdx = 0; alStamp = millis();
  Serial.println(" !! NO HOOK ALARM");
}

void stopAlarm() {
  if (!alarmActive) return;
  alarmActive = false;
  Serial.println(" -> alarm cleared");
}

void updateBuzzer() {
  unsigned long now = millis();
  bool out = false;

  if (oneD) {
    while (oneD && now - oneStamp >= oneD[oneIdx]) {
      oneStamp += oneD[oneIdx];
      if (++oneIdx >= oneN) oneD = nullptr;
    }
    if (oneD) out = (oneIdx % 2 == 0);
  }

  if (!oneD && alarmActive && !alarmMuted) {
    if (now - alStamp > 2000) { alStamp = now; alIdx = 0; }   // resync after a one-shot
    while (now - alStamp >= PAT_ALARM[alIdx]) {
      alStamp += PAT_ALARM[alIdx];
      alIdx = (alIdx + 1) % N_ALARM;
    }
    out = (alIdx % 2 == 0);
  }

  setBuzzer(out);
}

// Hook alarm: sounds when NO hook is in contact (100% tie-off rule).
// Arms only after the first contact, so a free bench board does not beep forever.
void updateHookAlarm() {
  unsigned long now = millis();
  bool calibrated = calCount >= CAL_READINGS;

  if (!deviceOn || !calibrated) {
    stopAlarm(); noHookTiming = safeTiming = false;
    prevTouchA = prevTouchB = false;
    return;
  }

  if (touchA && !prevTouchA) BUZZ(PAT_CLIP);
  if (touchB && !prevTouchB) BUZZ(PAT_CLIP);
  prevTouchA = touchA; prevTouchB = touchB;

  bool anyHook = touchA || touchB;
  if (anyHook) {
    hookArmed = true;
    noHookTiming = false;
    if (alarmActive) {                                   // slow to declare safe
      if (!safeTiming) { safeTiming = true; safeSince = now; }
      else if (now - safeSince >= HOOK_SAFE_MS) { stopAlarm(); safeTiming = false; }
    }
  } else {
    safeTiming = false;
    if (hookArmed) {                                     // fast to declare unsafe
      if (!noHookTiming) { noHookTiming = true; noHookSince = now; }
      else if (now - noHookSince >= NOHOOK_ALARM_MS) startAlarm();
    }
  }
}

void updateLowBatteryChirp() {
  bool low = deviceOn && battCritical;
  unsigned long now = millis();
  if (low && (!lowBatWas || now - lastLowChirp >= LOWBAT_CHIRP_MS)) {
    if (!alarmActive) BUZZ(PAT_LOWBAT);
    lastLowChirp = now;
  }
  lowBatWas = low;
}

// ---------------- Battery ----------------
int pctFromVoltage(float v) {
  // Single-cell Li-ion / LiPo approximate curve
  static const float V[] = {3.30, 3.50, 3.60, 3.70, 3.80, 3.90, 4.00, 4.10, 4.20};
  static const int   P[] = {0,    10,   20,   30,   50,   65,   80,   90,   100};
  const int n = sizeof(V) / sizeof(V[0]);
  if (v <= V[0]) return 0;
  if (v >= V[n - 1]) return 100;
  for (int i = 1; i < n; i++) {
    if (v < V[i]) return P[i - 1] + (v - V[i - 1]) * (P[i] - P[i - 1]) / (V[i] - V[i - 1]);
  }
  return 100;
}

void readBattery() {
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(PIN_VBAT);
  float v = (mv / 16.0f) * VBAT_DIVIDER / 1000.0f;
  vbat = (vbat == 0) ? v : vbat * 0.8f + v * 0.2f;   // smoothing
  battPct = pctFromVoltage(vbat);
  if (battPct < 20) battCritical = true;
  else if (battPct >= 22) battCritical = false;      // small hysteresis
}

// ---------------- Hook contact detection ----------------
void updateContacts() {
  // 1) Learn baselines during the first CAL_READINGS after power-on
  if (calCount < CAL_READINGS) {
    baseA += v1; baseB += v2;
    if (++calCount == CAL_READINGS) {
      baseA /= CAL_READINGS; baseB /= CAL_READINGS;
      Serial.printf("Baseline  A: %.1f   B: %.1f\n", baseA, baseB);
    }
    touchA = touchB = false;
    return;
  }

  devA = fabs(v1 - baseA) * 100.0f / baseA;
  devB = fabs(v2 - baseB) * 100.0f / baseB;

  // 2) Threshold with hysteresis
  bool a = touchA ? devA >= CONTACT_PCT_A * RELEASE_FACTOR : devA >= CONTACT_PCT_A;
  bool b = touchB ? devB >= CONTACT_PCT_B * RELEASE_FACTOR : devB >= CONTACT_PCT_B;

  // 3) Crosstalk rejection: a hook that moves much less than the other is only coupled
  if (a && b) {
    if (devB < devA * CROSS_RATIO) b = false;
    else if (devA < devB * CROSS_RATIO) a = false;
  }
  touchA = a; touchB = b;

  // 4) Slowly follow drift (temperature, humidity) while idle
  if (!touchA && devA < CONTACT_PCT_A * 0.5f) baseA += (v1 - baseA) * DRIFT_ALPHA;
  if (!touchB && devB < CONTACT_PCT_B * 0.5f) baseB += (v2 - baseB) * DRIFT_ALPHA;
}

// ---------------- Power ON / OFF ----------------
void powerOn() {
  deviceOn = true;
  calCount = 0; baseA = baseB = 0; touchA = touchB = false;
  IPAddress ip(192, 168, 5, 1);
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(ip, ip, IPAddress(255, 255, 255, 0));
  WiFi.softAP(AP_SSID);               // open network, no password
  server.begin();
  startWhiteBlink();
  hookArmed = false; alarmMuted = false; lowBatWas = false;
  stopAlarm();
  BUZZ(PAT_ON);
  Serial.println("Device ON");
}

void powerOff() {
  deviceOn = false;
  server.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  v1 = v2 = 0;
  touchA = touchB = false;
  stopAlarm(); hookArmed = false;
  startWhiteBlink();
  BUZZ(PAT_OFF);
  Serial.println("Device OFF");
}

// ---------------- Button ----------------
void handleButton() {
  unsigned long now = millis();
  bool r = digitalRead(PIN_BTN) == HIGH;
  if (r != btnRaw) { btnRaw = r; btnChange = now; }

  if (now - btnChange >= 30 && btnStable != btnRaw) {    // debounced edge
    btnStable = btnRaw;
    if (btnStable) {                                    // pressed
      pressStart = now;
      longDone = false;
    } else if (!longDone && now - pressStart < SHORT_MS) { // short tap released
      if (!whiteActive) { battShow = true; battStart = now; BUZZ(PAT_TAP); }
    }
  }

  if (btnStable && !longDone && now - pressStart >= HOLD_MS) {  // 3 s hold
    longDone = true;
    if (deviceOn) powerOff(); else powerOn();
  }
}

// ---------------- Setup / Loop ----------------
void setup() {
  pinMode(PIN_BUZ, OUTPUT);           // buzzer silent before anything else
  digitalWrite(PIN_BUZ, LOW);

  Serial.begin(115200);
  delay(1000);

  pinMode(PIN_BTN, INPUT);            // IO35 is input-only, external pull-down
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  setColor(C_OFF);

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_VBAT, ADC_11db);
  readBattery();

  WiFi.mode(WIFI_OFF);

  server.on("/", []() { server.send(200, "text/html", PAGE); });
  server.on("/d", []() {
    // ms, A, B, baseA, baseB, contact%A, contact%B, touchA, touchB, calibrated, alarm, muted, armed
    String s = String(millis()) + "," + v1 + "," + v2 + "," + String(baseA, 1) + "," + String(baseB, 1) + "," +
               String(CONTACT_PCT_A, 1) + "," + String(CONTACT_PCT_B, 1) + "," + (touchA ? 1 : 0) + "," +
               (touchB ? 1 : 0) + "," + (calCount >= CAL_READINGS ? 1 : 0) + "," + (alarmActive ? 1 : 0) + "," +
               (alarmMuted ? 1 : 0) + "," + (hookArmed ? 1 : 0);
    server.send(200, "text/plain", s);
  });
  server.on("/cal", []() {             // re-learn baselines (keep hooks free)
    calCount = 0; baseA = baseB = 0;
    hookArmed = false; stopAlarm();    // re-arm on next contact
    server.send(200, "text/plain", "ok");
  });
  server.on("/mute", []() {            // bench only: silence the NO HOOK alarm
    alarmMuted = server.arg("m") == "1";
    server.send(200, "text/plain", alarmMuted ? "muted" : "unmuted");
  });

  Serial.println("Ready. Hold button 3 s to turn ON.");
}

void loop() {
  handleButton();

  if (millis() - lastBattRead >= 1000) {
    lastBattRead = millis();
    readBattery();
  }

  if (deviceOn) {
    long sum1 = 0;
    long sum2 = 0;

    for (int i = 0; i < numSamples; i++) {
      sum1 += touchRead(touchPin1);
      delay(2);
      sum2 += touchRead(touchPin2);
      delay(2);
      updateBuzzer();                 // keep beep timing accurate during the 40 ms sample burst
    }

    v1 = sum1 / numSamples;
    v2 = sum2 / numSamples;
    updateContacts();
    updateHookAlarm();

    Serial.printf("Hook A: %d (%.1f%%)%s   Hook B: %d (%.1f%%)%s   Batt: %.2f V (%d%%)\n",
                  v1, devA, touchA ? " CONTACT" : "", v2, devB, touchB ? " CONTACT" : "", vbat, battPct);

    if (touchA && touchB) {
      Serial.println(" -> BOTH STABLE DETECTED!");
    }

    server.handleClient();
  } else {
    delay(10);
  }

  updateLowBatteryChirp();
  updateLed();
  updateBuzzer();
}

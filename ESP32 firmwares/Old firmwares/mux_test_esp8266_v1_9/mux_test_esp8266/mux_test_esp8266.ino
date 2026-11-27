// mux-test v1.9: bench firmware for the 4051 lanyard mux (CD4051 or 74HC4051), all 4 channels live.
// v1.9 hardware: 22k pull-up 3V3->COM, COM wired to A0, and on each input a resistor || 200 pF to BOARD GND:
//   ch0 220k, ch1 47k, ch2 22k, ch3 10k. Three measurement modes on COM (D1):
//  ADC (default; identifies the lanyard resistor): reads the divider voltage on A0. D1 is left floating.
//    value = ADC counts (0-1023 = 0-3.2 V through the NodeMCU's 220k+100k divider, which also loads COM with 320k).
//    R = 1 / (1/Rg - 1/320k) - mux switch, where Rg = pull-up x V / (3.3 - V). Each channel shows its own ID.
//    An input tied to board GND (hook on earth WITH board GND strapped to earth, or a short) reads near 0 ohm.
//  RISE (no external resistor; not usable with the v1.9 resistors fitted): COM is held LOW (empties the selected channel), then released with the
//    ESP8266 internal pull-up; count CPU cycles until it reads HIGH (interrupts off, ceiling in us). The pull-up is
//    ~1000x stronger than the leakage the old method relied on, so every sample completes and each channel reads
//    its own load. Earth on an input adds capacitance or holds it LOW -> longer time. A sample that never rises
//    is counted as "saturated" and entered at the ceiling value.
//  FALL (v8.0.1 Hook A / LOW_BATCH): drive HIGH 50 us, release, count cycles until LOW (ceiling in ms), interrupts on.
//    Needs a discharge path (resistor COM->GND); without one it times out and all channels cross-couple.
// Samples rotate ch0..ch3 and are spread evenly over the frame window (default 16 samples in 20 ms = one 50 Hz cycle).
// Frame value = median (default) or mean, float; optional EMA. Between samples COM is driven LOW.
// Wiring: 4051 COM(3)->D1/GPIO5, A(11)->D2/GPIO4, B(10)->D3/GPIO0, C(9)/INH(6)/VEE(7)/VSS(8)->GND, VDD(16)->3.3V,
// ch0..ch3 = pins 13,14,15,12; inputs referenced to EARTH. Only OTA (Arduino OTA + /update) is kept.
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPUpdateServer.h>
#include <ESP8266mDNS.h>
#include <ArduinoOTA.h>
#include <stdarg.h>

const char* FIRMWARE_VERSION="mux-test-v1.9";
const int MUX_COM_PIN=5, MUX_A_PIN=4, MUX_B_PIN=0; // D1, D2, D3
const uint32_t COM_MASK=1u<<5;
const uint8_t MUX_CHANNELS=4;
const int CHARGE_US=50, DISCHARGE_US=20;
const float HOOK_BASE=3870, HOOK_DELTA=250; // v8.0.1 defaults, used in FALL mode before a baseline is captured
const uint8_t MAX_SAMPLES=64;
const uint32_t CYCLES_PER_US=F_CPU/1000000; // 80 at 80 MHz
enum Mode : uint8_t { MODE_FALL=0, MODE_RISE=1, MODE_ADC=2 };
const uint32_t ADC_MIN_GAP_US=2000; // analogRead too often disturbs Wi-Fi on the ESP8266
const uint16_t RISE_CEIL_US_DEFAULT=200, FALL_CEIL_US_DEFAULT=10000;
// ADC front end (NodeMCU 1.0): A0 goes through 220k+100k to the 1.0 V ADC, so full scale is 3.2 V and A0 loads COM with 320k.
const uint32_t A0_LOAD_OHM=320000; const uint16_t ADC_FULL_SCALE_MV=3200, SUPPLY_MV=3300;
const uint16_t ADC_SETTLE_US=200; // after a channel switch; slowest channel (220k || 200 pF) settles in ~20 us

struct Settings {
  uint8_t mode=MODE_ADC, samples=8, windowMs=40; bool median=true, emaOn=false;
  uint8_t alphaPct=20, bandPct=10; uint16_t ceilUs=RISE_CEIL_US_DEFAULT;
  // Earth on any input shifts every channel by the same amount (board-to-earth coupling, ~+37% measured);
  // the touched channel rises much further (~+90-100%). A contact limit between the two keeps channels independent.
  uint16_t contactPct=60;
  uint32_t pullOhm=22000; uint16_t ronOhm=470; // ADC mode: external pull-up and the mux switch resistance to subtract (CD4051 ~470 est.)
  uint8_t lockCh=255; // 255 = scan all; 0-3 = hold the select lines on one channel for wiring checks
} cfg;
uint32_t settingsRev=1;

ESP8266WebServer server(80);
ESP8266HTTPUpdateServer httpUpdater;
char hostName[32];
volatile bool otaBusy=false;

// ---- session event log (ring buffer; the page keeps the full history) ----
struct Event { uint32_t id, ms; char text[72]; };
const uint8_t EVENT_SLOTS=48;
Event events[EVENT_SLOTS];
uint32_t eventCount=0;
void logEvent(const char* fmt,...){
  Event& e=events[eventCount%EVENT_SLOTS];
  va_list ap;va_start(ap,fmt);vsnprintf(e.text,sizeof(e.text),fmt,ap);va_end(ap);
  for(char* p=e.text;*p;p++)if(*p=='"'||*p=='\\')*p='\'';
  e.ms=millis();e.id=++eventCount;
  Serial.printf("[EVENT %u] %u ms: %s\n",e.id,e.ms,e.text);
}

// ---- per-channel state ----
struct Channel {
  uint32_t buf[MAX_SAMPLES]; uint8_t count=0, finite=0, sat=0; uint32_t nextDue=0;
  bool valid=false; float frameValue=0, value=0, ema=-1; uint32_t p2p=0; uint8_t timeouts=0, n=0;
  uint32_t seq=0; unsigned long lastFlip=0;
  // accumulated since the last /data request, so the page sees every frame
  uint32_t aggFrames=0, aggSamples=0, aggTimeouts=0; float aggMin=0, aggMax=0; double aggSum=0;
} chans[MUX_CHANNELS];
float baseline[MUX_CHANNELS]={0,0,0,0}; // 0 = not captured
uint8_t nextChannel=0;
uint32_t totalSamples=0, samplesPerSec=0; unsigned long rateStamp=0;

inline void holdComLow(){GPOC=COM_MASK;GPES=COM_MASK;}
void applyPinMode(){
  // RISE needs the internal pull-up; FALL must not have it or the node could never fall.
  pinMode(MUX_COM_PIN,cfg.mode==MODE_RISE?INPUT_PULLUP:INPUT);
  if(cfg.mode!=MODE_ADC)holdComLow(); // ADC mode: D1 floats so it cannot load the divider
}
// Read-back of the select lines: a driven pin that reads the opposite level is shorted (e.g. to GND or 3.3 V).
// An open wire cannot be seen from here; use the channel lock and a multimeter for that.
uint32_t selFaultA=0, selFaultB=0;
void selectChannel(uint8_t ch){
  digitalWrite(MUX_A_PIN,ch&1);
  digitalWrite(MUX_B_PIN,(ch>>1)&1);
  delayMicroseconds(2); // select lines settle in well under 1 us
  uint32_t diff=GPI^GPO;
  if(diff&(1u<<MUX_A_PIN)){if(!selFaultA++)logEvent("D2 (A) reads opposite of what is driven: short on the A line");}
  if(diff&(1u<<MUX_B_PIN)){if(!selFaultB++)logEvent("D3 (B) reads opposite of what is driven: short on the B line");}
}
void resetReadings(){for(uint8_t c=0;c<MUX_CHANNELS;c++){chans[c]=Channel();baseline[c]=0;}nextChannel=0;}

// Timing loops run from IRAM: from flash each loop pass took ~20 cycles, so readings moved in 20-cycle steps.
// v8.0.1 hook sample: charge HIGH, release, time the fall. Interrupts stay on (LOW_BATCH behaviour).
uint32_t IRAM_ATTR sampleFall(uint32_t ceil){
  GPOS=COM_MASK;delayMicroseconds(CHARGE_US);
  uint32_t start=ESP.getCycleCount(),current=start;
  GPEC=COM_MASK;
  while((GPI&COM_MASK) && (current-start<ceil))current=ESP.getCycleCount();
  holdComLow();
  return current-start;
}
// Pull-up sample: empty the node, release onto the internal pull-up, time the rise. Short, so interrupts are off.
uint32_t IRAM_ATTR sampleRise(uint32_t ceil){
  holdComLow();delayMicroseconds(DISCHARGE_US);
  noInterrupts();
  uint32_t start=ESP.getCycleCount(),current=start;
  GPEC=COM_MASK;
  while(!(GPI&COM_MASK) && (current-start<ceil))current=ESP.getCycleCount();
  interrupts();
  holdComLow();
  return current-start;
}

void finishFrame(uint8_t i){
  Channel& c=chans[i];
  bool was=c.valid;
  c.n=c.count;c.timeouts=cfg.mode==MODE_RISE?c.sat:c.count-c.finite;c.valid=c.finite>0;
  c.aggSamples+=c.count;c.aggTimeouts+=c.timeouts;
  if(c.valid){
    uint32_t* b=c.buf;uint8_t f=c.finite;
    for(uint8_t k=1;k<f;k++){uint32_t v=b[k];int j=k-1;while(j>=0&&b[j]>v){b[j+1]=b[j];j--;}b[j+1]=v;}
    c.p2p=b[f-1]-b[0];
    if(cfg.median)c.frameValue=(f&1)?(float)b[f/2]:(b[f/2-1]+b[f/2])/2.0f;
    else{uint64_t t=0;for(uint8_t k=0;k<f;k++)t+=b[k];c.frameValue=(float)t/f;}
    // EMA keeps tracking the frame value while off, so switching it on starts from the current reading.
    c.ema=(!cfg.emaOn||c.ema<0)?c.frameValue:c.ema+(cfg.alphaPct/100.0f)*(c.frameValue-c.ema);
    c.value=cfg.emaOn?c.ema:c.frameValue;
    if(!c.aggFrames){c.aggMin=c.aggMax=c.value;}
    if(c.value<c.aggMin)c.aggMin=c.value;
    if(c.value>c.aggMax)c.aggMax=c.value;
    c.aggSum+=c.value;c.aggFrames++;
  }
  if(was!=c.valid && millis()-c.lastFlip>=1000){
    c.lastFlip=millis();
    logEvent(c.valid?"ch%u valid again (%u/%u samples finished)":"ch%u all %u samples timed out",i,c.valid?c.finite:c.count,c.count);
  }
  c.seq++;c.count=c.finite=c.sat=0;
}

// Samples rotate through the channels; each channel is sampled every windowMs/samples so a frame spans the window.
void advanceSensing(){
  if(cfg.lockCh<MUX_CHANNELS)nextChannel=cfg.lockCh;
  uint8_t ch=nextChannel;
  Channel& c=chans[ch];
  uint32_t now=micros();
  if((int32_t)(now-c.nextDue)<0)return;
  static uint32_t lastAdc=0;
  if(cfg.mode==MODE_ADC && now-lastAdc<ADC_MIN_GAP_US)return;
  uint32_t spacing=cfg.windowMs?(uint32_t)cfg.windowMs*1000/cfg.samples:0;
  c.nextDue=((int32_t)(now-c.nextDue)>(int32_t)spacing)?now+spacing:c.nextDue+spacing;
  nextChannel=(nextChannel+1)%MUX_CHANNELS;

  selectChannel(ch);
  uint32_t ceil=(uint32_t)cfg.ceilUs*CYCLES_PER_US;
  uint32_t cycles;
  if(cfg.mode==MODE_ADC){delayMicroseconds(ADC_SETTLE_US);cycles=analogRead(A0);lastAdc=micros();}
  else cycles=cfg.mode==MODE_RISE?sampleRise(ceil):sampleFall(ceil);
  c.count++;
  if(cfg.mode==MODE_ADC)c.buf[c.finite++]=cycles;
  else if(cfg.mode==MODE_RISE){if(cycles>=ceil){cycles=ceil;c.sat++;}c.buf[c.finite++]=cycles;}
  else if(cycles<ceil)c.buf[c.finite++]=cycles;
  totalSamples++;
  if(c.count>=cfg.samples)finishFrame(ch);

  static unsigned long lastLog=0;
  if(millis()-lastLog>=250){
    lastLog=millis();
    Serial.printf("[MUX %s]",cfg.mode==MODE_ADC?"ADC":cfg.mode==MODE_RISE?"RISE":"FALL");
    for(uint8_t i=0;i<MUX_CHANNELS;i++)Serial.printf(" ch%u=%.2f(p2p %u, to %u/%u)",i,chans[i].valid?chans[i].value:-1.0f,chans[i].p2p,chans[i].timeouts,chans[i].n);
    Serial.printf("\n");
  }
}

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Mux Test</title>
<style>
:root{--bg:#141413;--pnl:#1e1e1b;--pnl2:#292923;--field:#171714;--amb:#e2bf29;--txt:#faf9f5;--mut:#b1b1a8;--ok:#6dd58a;--bad:#ff8275;--cy:#77ccda;--br:#3b3b34}
*{box-sizing:border-box}body{margin:0;font:14px/1.5 Arial,Helvetica,sans-serif;background:var(--bg);color:var(--txt)}
header{display:flex;align-items:center;flex-wrap:wrap;gap:8px 12px;padding:12px 16px;background:var(--pnl);border-bottom:1px solid var(--br);position:sticky;top:0;z-index:5}header h1{font-size:16px;margin:0}
.dot{width:10px;height:10px;border-radius:50%;background:var(--bad)}.dot.on{background:var(--ok)}.wrap{max-width:960px;margin:auto;padding:16px}
.live{font:12px ui-monospace,Consolas,monospace;color:var(--mut);margin-left:auto}
.box{background:var(--pnl);border:1px solid var(--br);border-radius:6px;padding:16px;margin-bottom:16px;min-width:0}.box h2{font-size:12px;letter-spacing:.8px;margin:0 0 8px;color:var(--mut)}
.g4{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:16px;margin-bottom:16px}.g4 .box{margin:0;border-top:3px solid var(--c)}
.t{font-size:12px;color:var(--mut);display:flex;justify-content:space-between;gap:8px}.n{font:700 34px/1.3 ui-monospace,Consolas,monospace;margin:4px 0;font-variant-numeric:tabular-nums}.s{font-size:12px;color:var(--mut);font-variant-numeric:tabular-nums}
.dl{font:700 16px ui-monospace,Consolas,monospace}
.tag{font-size:11px;font-weight:700}.t-mut{color:var(--mut)}.t-ok{color:var(--ok)}.t-amb{color:var(--amb)}.t-cy{color:var(--cy)}.t-bad{color:var(--bad)}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center}label{color:var(--mut);font-size:12px}
button,.button,select{font:inherit;min-height:44px;padding:8px 12px;border:1px solid var(--br);background:var(--field);color:var(--txt);border-radius:4px;cursor:pointer;text-decoration:none;display:inline-flex;align-items:center}
button:hover,.button:hover{border-color:var(--amb)}.pri{background:var(--amb);color:#141413;border-color:var(--amb);font-weight:700}.tg.on{border-color:var(--ok);color:var(--ok);font-weight:700}
canvas{width:100%;height:200px;border:1px solid var(--br);border-radius:4px;display:block}.hint{color:var(--mut);font-size:12px}
.lg{display:flex;gap:12px;flex-wrap:wrap;font-size:12px;margin-top:8px}.lg span:before{content:'';display:inline-block;width:10px;height:3px;margin-right:4px;vertical-align:middle;background:var(--c)}
pre{margin:0;max-height:220px;overflow:auto;font:12px/1.5 ui-monospace,Consolas,monospace;color:var(--mut);white-space:pre-wrap}
.indep{font-weight:700}
@media(max-width:560px){.g4{grid-template-columns:1fr}.live{margin-left:0;width:100%}}
</style></head><body>
<header><div class="dot" id="conn"></div><h1>MUX TEST · 4 CHANNELS · v1.9</h1><span class="live" id="live">connecting…</span></header>
<div class="wrap">
<div class="box"><div class="row"><button class="pri" id="base">CAPTURE BASELINE (all inputs free)</button><button id="baseClr">CLEAR BASELINE</button><span class="indep" id="indep">Waiting for readings…</span></div>
<p class="hint">Baseline and Δ are for RISE and FALL modes only. In ADC mode each card shows the lanyard resistance and its ID instead.</p></div>
<div class="box"><h2>WIRING CHECK</h2><div class="row"><label for="lk">Channel lock</label><select id="lk"><option value="255">scan all (normal)</option><option value="0">hold CH0</option><option value="1">hold CH1</option><option value="2">hold CH2</option><option value="3">hold CH3</option></select><span class="s" id="lkInfo"></span></div>
<p class="hint">Holding a channel keeps D2/D3 still so you can check the 4051 with a multimeter (to GND): pin 16 = 3.3 V; pins 6, 7, 8, 9 = 0 V; pin 11 (A) and pin 10 (B) as listed; and continuity from the input's connector to the listed X pin. Other channels pause while held.</p><p class="s" id="selInfo"></p></div>
<div class="g4" id="cards"></div>
<div class="box"><canvas id="ch" width="900" height="200"></canvas><div class="lg" id="lg"></div><p class="hint" id="chartHint">Last 20 s: min–max band and mean per update.</p></div>
<div class="box"><h2>MEASUREMENT</h2><div class="row">
<label for="m">Mode</label><select id="m"><option value="2">ADC · voltage on A0 (identifies lanyard resistor)</option><option value="1">RISE · internal pull-up (remove all resistors first)</option><option value="0">FALL · v8.0.1 hook (needs COM→GND resistor)</option></select>
<label for="c">Timeout</label><select id="c"></select><label>µs</label></div>
<div class="row" style="margin-top:8px">
<label for="pu">ADC pull-up</label><select id="pu"><option>470</option><option>1000</option><option>4700</option><option>10000</option><option>15000</option><option>22000</option><option>33000</option><option>47000</option></select><label>Ω</label>
<label for="ro">Mux switch</label><select id="ro"><option>0</option><option>100</option><option>150</option><option>200</option><option>300</option><option>470</option><option>600</option><option>800</option><option>1000</option><option>1500</option></select><label>Ω</label>
<label for="n">Samples / frame</label><select id="n"><option>1</option><option>4</option><option>8</option><option>16</option><option>32</option><option>64</option></select>
<label for="w">Frame time</label><select id="w"><option value="0">as fast as possible</option><option value="17">16.7 ms (60 Hz)</option><option value="20">20 ms (50 Hz)</option><option value="40">40 ms</option><option value="100">100 ms</option></select>
<label for="f">Filter</label><select id="f"><option value="1">median</option><option value="0">mean</option></select>
<label for="b">Free band ±</label><select id="b"><option>5</option><option>10</option><option>20</option><option>50</option></select><label>%</label>
<label for="ct">Earth contact at Δ ≥</label><select id="ct"><option>30</option><option>40</option><option>50</option><option>60</option><option>70</option><option>80</option><option>100</option><option>150</option></select><label>%</label>
<button class="pri" id="apply">APPLY</button></div>
<div class="row" style="margin-top:8px"><button class="tg" id="ema" role="switch">EMA OFF</button><label for="a">EMA new-frame weight</label><select id="a"><option>50</option><option>20</option><option>10</option><option>5</option></select><label>%</label></div>
<p class="hint">ADC (v1.9 circuit): 22 kΩ pull-up from 3V3 to COM, COM to A0 (D1 may stay connected; it floats), and on each input a resistor ‖ 200 pF to board GND: CH0 220 kΩ, CH1 47 kΩ, CH2 22 kΩ, CH3 10 kΩ. Expected counts: CH0 ≈ 903, CH1 ≈ 689, CH2 ≈ 515, CH3 ≈ 333 (calculated). Each card shows the resistance it measures and tags it with the nearest ID. An input with no resistor reads ≈ 987 (OPEN). An input tied to board GND reads ≈ 22 (EARTHED / SHORT): that is what a hook on earth looks like, but only when board GND is strapped to earth. On a floating board, touching earth does not change the reading.</p>
<p class="hint">R = 1 ÷ (1/Rg − 1/320 kΩ) − mux switch, with V = counts ÷ 1023 × 3.2 V and Rg = pull-up × V ÷ (3.3 V − V). The 320 kΩ is the NodeMCU's own A0 divider. To calibrate "Mux switch": set it to 0, jumper one input straight to board GND, and enter the resistance that card then shows.</p>
<p class="hint">RISE: a sample that never reaches HIGH within the timeout is "saturated" (input held LOW, e.g. earth shorted to board GND) and counts as the timeout value. FALL: timed-out samples are dropped. Samples are spread evenly over the frame time. Changing mode, samples, frame time, filter or timeout clears the baseline. Settings reset on reboot.</p></div>
<div class="box"><h2>SESSION LOG</h2><div class="row"><span class="s" id="logInfo">-</span><button class="pri" id="dl" style="margin-left:auto">DOWNLOAD CSV</button><button id="clr">CLEAR</button></div>
<pre id="ev"></pre><p class="hint">Records every update for all 4 channels plus device and page events since this page opened. Keep only this one tab open; reloading starts a new session.</p></div>
<div class="box row"><a class="button" href="/update">FIRMWARE UPDATE</a><span class="hint">Or Arduino IDE network port (Arduino OTA).</span></div>
</div>
<script>
const $=id=>document.getElementById(id),COL=['#e2bf29','#77ccda','#6dd58a','#d98ae6'],CH=[0,1,2,3],SPAN=20000,STAB=2000,MAXROWS=1000000;
const CEILS={2:[200],1:[20,50,100,200,500],0:[1000,2000,5000,10000,20000]},NOM=[10000,22000,47000,220000],MODES=['fall','rise','adc'],R_SHORT=3000,R_OPEN=500000,ID_FACTOR=2.3;
// Lanyard resistance from the A0 reading: undo the ADC scale, the pull-up divider, the 320k A0 load and the mux switch.
function ohms(d,c){const g=d.cfg,v=c.v/1023*g.fs/1000,vcc=g.vcc/1000;if(v>=vcc-0.005)return Infinity;
const inv=(vcc-v)/(g.pull*v)-1/g.load;return inv<=0?Infinity:Math.max(0,1/inv-g.ron)}
// Nearest ID on a ratio scale; a reading more than 2.3x away from every ID is not matched.
function nearest(r){let b=null,bd=Math.log(ID_FACTOR);NOM.forEach(n=>{const x=Math.abs(Math.log(r/n));if(x<=bd){bd=x;b=n}});return b}
function fmtR(r){return r>=1000?(r/1000).toFixed(r>=100000?0:1)+' kΩ':r.toFixed(0)+' Ω'}
function adcState(d,c){const r=ohms(d,c);if(r==Infinity||r>R_OPEN)return['OPEN · NO RESISTOR','t-amb',r];if(r<R_SHORT)return['EARTHED / SHORT TO GND','t-cy',r];const n=nearest(r);return n?['ID '+fmtR(n),'t-ok',r]:['UNKNOWN R','t-amb',r]}
let evLast=0,rows=[],evs=[],cfgs={},fw='-',t0=Date.now(),lat=0,ups=0,upc=0,upStamp=Date.now(),prevUp=null,online=null,init=false,cur=null,full=false;
const hist=CH.map(()=>[]),snap=[],lastContact=[-1e12,-1e12,-1e12,-1e12];
function snapMed(a){const b=[...a].sort((x,y)=>x-y),m=b.length>>1;return b.length&1?b[m]:(b[m-1]+b[m])/2}
$('cards').innerHTML=CH.map(i=>`<div class="box" style="--c:${COL[i]}"><div class="t"><span>CH${i} · INPUT ${i+1}</span><span class="tag" id="tag${i}">-</span></div><div class="n" id="v${i}">-</div>
<div class="s"><span id="dlb${i}">Δ from baseline</span> <span class="dl" id="d${i}">-</span></div>
<div class="s"><span id="us${i}">-</span> <span id="un${i}">µs</span> · baseline <span id="bl${i}">-</span> · p2p in frame <span id="pp${i}">-</span></div>
<div class="s">stability 2 s (own): <b id="st${i}">-</b></div>
<div class="s"><span id="tl${i}">timeouts</span> <b id="to${i}">-</b> · <span id="hz${i}">-</span> frames/s</div></div>`).join('');
$('lg').innerHTML=CH.map(i=>`<span style="--c:${COL[i]}">CH${i}</span>`).join('');
function pageEvent(t){evs.push({src:'page',ms:Date.now()-t0,text:t});showEv()}
function showEv(){$('ev').textContent=evs.slice(-60).map(e=>'['+e.src+' '+(e.ms/1000).toFixed(1)+'s] '+e.text).join('\n');$('ev').scrollTop=1e9}
function fillCeil(mode,val){$('c').innerHTML=CEILS[mode].map(v=>`<option>${v}</option>`).join('');if(val)$('c').value=val}
$('m').onchange=()=>{const m=$('m').value;fillCeil(m,m==2?200:CEILS[m][3]);if(m==2){$('n').value=8;$('w').value=40}};
function draw(){const c=$('ch'),x=c.getContext('2d'),w=c.width,h=c.height,now=Date.now();x.clearRect(0,0,w,h);
let mn=Infinity,mx=-Infinity;hist.forEach(s=>s.forEach(p=>{if(now-p.t<=SPAN){mn=Math.min(mn,p.lo);mx=Math.max(mx,p.hi)}}));if(!isFinite(mn))return;
const pad=(mx-mn)*0.08||1;mn-=pad;mx+=pad;const X=t=>w-(now-t)/SPAN*w,Y=v=>h-(v-mn)/(mx-mn)*h;
hist.forEach((s,k)=>{const p=s.filter(q=>now-q.t<=SPAN);if(p.length<2)return;x.globalAlpha=.18;x.fillStyle=COL[k];x.beginPath();
p.forEach((q,i)=>i?x.lineTo(X(q.t),Y(q.hi)):x.moveTo(X(q.t),Y(q.hi)));for(let i=p.length-1;i>=0;i--)x.lineTo(X(p[i].t),Y(p[i].lo));x.fill();
x.globalAlpha=1;x.strokeStyle=COL[k];x.lineWidth=2;x.beginPath();p.forEach((q,i)=>i?x.lineTo(X(q.t),Y(q.avg)):x.moveTo(X(q.t),Y(q.avg)));x.stroke()});
x.fillStyle='#b1b1a8';x.font='11px Arial';x.fillText(mx.toFixed(0),4,12);x.fillText(mn.toFixed(0),4,h-4)}
function setUi(g){$('m').value=g.mode;fillCeil(g.mode,g.ceil);$('n').value=g.samples;$('w').value=g.window;$('f').value=g.median?1:0;$('a').value=g.alpha;$('b').value=g.band;$('ct').value=g.contact;$('pu').value=g.pull;$('ro').value=g.ron;showEma(g)}
function showEma(g){$('ema').textContent='EMA '+(g.ema?'ON':'OFF');$('ema').className='tg'+(g.ema?' on':'');$('ema').setAttribute('aria-checked',g.ema)}
async function post(path,q){try{const r=await fetch(path+'?'+q,{method:'POST'});if(!r.ok)throw new Error(await r.text());if(path=='/settings')hist.forEach(s=>s.length=0);pageEvent(path.slice(1)+' sent: '+q);return true}catch(e){pageEvent(path.slice(1)+' FAILED: '+q+' '+(e.message||''));return false}}
$('apply').onclick=async()=>{if(await post('/settings','mode='+$('m').value+'&ceil='+$('c').value+'&n='+$('n').value+'&window='+$('w').value+'&median='+$('f').value+'&band='+$('b').value+'&contact='+$('ct').value+'&pull='+$('pu').value+'&ron='+$('ro').value))init=false};
$('ema').onclick=()=>cur&&post('/settings','ema='+(cur.ema?0:1)+'&alpha='+$('a').value);
$('a').onchange=()=>cur&&cur.ema&&post('/settings','alpha='+$('a').value);
const XPIN=[13,14,15,12];
$('lk').onchange=async()=>{if(await post('/settings','lock='+$('lk').value))hist.forEach(s=>s.length=0)};
function showLock(g){const l=g.lock;if(document.activeElement!==$('lk'))$('lk').value=l;$('lkInfo').textContent=l==255?'':'expect pin 11 (A) = '+(l&1?'3.3 V':'0 V')+', pin 10 (B) = '+(l&2?'3.3 V':'0 V')+'; input '+(l+1)+' connector ↔ pin '+XPIN[l]+' (X'+l+')'}
$('base').onclick=()=>post('/baseline','action=capture');$('baseClr').onclick=()=>post('/baseline','action=clear');
function tagOf(d,c,i){if(!c.valid)return['NO READING','t-bad'];const b=d.ch[i].b;
if(d.cfg.mode==2)return adcState(d,c).slice(0,2);
if(b>0){const p=(c.v-b)/b*100;return p>=d.cfg.contact?['EARTH CONTACT','t-cy']:p>d.cfg.band?['COMMON SHIFT','t-amb']:p<-d.cfg.band?['BELOW BASE','t-mut']:['FREE','t-ok']}
if(d.cfg.mode==0){const x=c.v-3870;return x<-250?['BELOW BASE','t-cy']:x>250?['ABOVE BASE','t-amb']:['NEAR BASE','t-ok']}
return['NO BASELINE','t-mut']}
function handle(d){fw=d.fw;cur=d.cfg;cfgs[d.rev]=d.cfg;if(!init){setUi(d.cfg);init=true}else showEma(d.cfg);showLock(d.cfg);
$('selInfo').textContent=(d.sel_fault_a||d.sel_fault_b)?'Select-line read-back FAULT: A '+d.sel_fault_a+' · B '+d.sel_fault_b+' mismatches (a line is shorted)':'Select-line read-back OK (D2 and D3 read what is driven; opens are not detectable)';$('selInfo').className='s '+((d.sel_fault_a||d.sel_fault_b)?'t-bad':'t-ok');
if(prevUp!==null&&d.up<prevUp)pageEvent('device restarted (uptime went back)');
const dt=prevUp===null?0:d.up-prevUp;prevUp=d.up;
d.ev.forEach(e=>{if(e[0]>evLast){evs.push({src:'dev',ms:e[1],text:e[2]});evLast=e[0]}});if(d.ev.length)showEv();
const now=Date.now(),sms=now-t0,rise=d.cfg.mode==1,adc=d.cfg.mode==2,deltas=[];
d.ch.forEach((c,i)=>{const ok=c.af>0,sat=rise&&c.valid&&c.v>=d.cfg.ceil*d.mhz-0.5;
const paused=d.cfg.lock!=255&&d.cfg.lock!=i;$('v'+i).textContent=paused?'PAUSED':!c.valid?'—':sat?'SATURATED':c.v.toFixed(2);$('us'+i).textContent=!c.valid?'—':adc?(c.v/1023*d.cfg.fs/1000).toFixed(3):(c.v/d.mhz).toFixed(2);$('un'+i).textContent=adc?'V on A0':'µs';$('dlb'+i).textContent=adc?'lanyard resistance':'Δ from baseline';
const rOhm=adc&&c.valid?ohms(d,c):null;
$('bl'+i).textContent=c.b>0?c.b.toFixed(1):'—';$('pp'+i).textContent=c.valid?c.p2p:'—';
let dp=null;if(adc){$('d'+i).textContent=rOhm==null?'—':rOhm==Infinity||rOhm>R_OPEN?'open':fmtR(rOhm);$('d'+i).className='dl'}else if(c.valid&&c.b>0){dp=(c.v-c.b)/c.b*100;$('d'+i).textContent=(dp>0?'+':'')+dp.toFixed(1)+'%';$('d'+i).className='dl '+(dp>=d.cfg.contact?'t-cy':Math.abs(dp)<d.cfg.band?'t-ok':'t-amb')}else{$('d'+i).textContent='—';$('d'+i).className='dl'}deltas.push(dp);
const tg=tagOf(d,c,i);$('tag'+i).textContent=tg[0];$('tag'+i).className='tag '+tg[1];
$('tl'+i).textContent=rise?'saturated':adc?'dropped':'timeouts';
const tp=c.as?c.at/c.as*100:0;$('to'+i).textContent=c.at+'/'+c.as+' ('+tp.toFixed(0)+'%)';$('to'+i).className=tp>=50?'t-bad':tp>0?'t-amb':'t-ok';
if(dt>0)$('hz'+i).textContent=(c.af*1000/dt).toFixed(0);
if(ok){hist[i].push({t:now,lo:c.mn,hi:c.mx,avg:c.avg});}while(hist[i].length&&now-hist[i][0].t>SPAN)hist[i].shift();
if(!full)rows.push([sms,d.up,i,MODES[d.cfg.mode],c.valid?c.v.toFixed(3):'',c.valid?c.f.toFixed(3):'',c.valid?1:0,c.b>0?c.b.toFixed(3):'',dp==null?'':dp.toFixed(2),tg[0],ok?c.mn.toFixed(3):'',ok?c.mx.toFixed(3):'',ok?c.avg.toFixed(3):'',c.af,c.as,c.at,c.p2p,d.rev,lat.toFixed(0),rOhm==null?'':rOhm==Infinity?'open':rOhm.toFixed(1)])});
// Stability over 2 s with the common shift removed: each channel is compared with the median of the other three,
// spread = 10th-90th percentile (ignores single-update spikes). STEADY < 1%, SLIGHT DRIFT < 10%, otherwise
// FLUCTUATING only for a channel that is (or within 2 s was) in earth contact; while another channel is in contact
// the leftover movement is the shared board shift and shows as COMMON SHIFT.
if(d.ch.every(c=>c.af>0))snap.push({t:now,v:d.ch.map(c=>c.avg)});while(snap.length&&now-snap[0].t>STAB)snap.shift();
deltas.forEach((x,i)=>{if(x!=null&&x>=d.cfg.contact)lastContact[i]=now});
CH.forEach(i=>{const el=$('st'+i);if(snap.length<2){el.textContent='no valid frames';el.className='t-bad';return}
const B=CH.map(j=>d.ch[j].b>0?d.ch[j].b:snapMed(snap.map(s=>s.v[j])));
const own=snap.map(s=>{const r=s.v.map((x,j)=>x/B[j]),o=r.filter((_,j)=>j!=i).sort((a,b)=>a-b);return (r[i]-o[1])*100});
own.sort((a,b)=>a-b);const q=f=>own[Math.min(own.length-1,Math.round(f*(own.length-1)))],pc=q(.9)-q(.1);
const mine=now-lastContact[i]<=STAB,other=CH.some(j=>j!=i&&now-lastContact[j]<=STAB);
const lab=pc<1?'STEADY':pc<10?'SLIGHT DRIFT':(mine||!other)?'FLUCTUATING':'COMMON SHIFT';
el.textContent=lab+' · ±'+(pc/2).toFixed(1)+'% own';el.className=lab=='STEADY'?'t-ok':lab=='FLUCTUATING'?'t-bad':'t-amb'});
if(deltas.every(x=>x!=null)){const el=$('indep'),on=[],off=[];deltas.forEach((x,i)=>(x>=d.cfg.contact?on:off).push({i,x}));
const offMax=off.length?Math.max(...off.map(o=>o.x)):null,onMin=on.length?Math.min(...on.map(o=>o.x)):null;
if(!on.length){el.textContent=offMax>d.cfg.band?'No contact · common shift up to +'+offMax.toFixed(1)+'% (limit '+d.cfg.contact+'%)':'All channels free (max '+Math.max(...deltas.map(Math.abs)).toFixed(1)+'%)';el.className='indep '+(offMax>d.cfg.band?'t-amb':'t-ok')}
else{const m=offMax==null?null:onMin-offMax;el.textContent='EARTH CONTACT: '+on.map(o=>'CH'+o.i+' +'+o.x.toFixed(0)+'%').join(', ')+(offMax==null?'':' · others ≤ +'+offMax.toFixed(0)+'% · margin '+m.toFixed(0)+'%');el.className='indep '+(m==null||m>=20?'t-ok':'t-bad')}}
else if(adc){const t=d.ch.map((c,i)=>tagOf(d,c,i)[0]),e=CH.filter(i=>t[i].startsWith('EARTHED'));$('indep').textContent=e.length?'Earthed / shorted to GND: '+e.map(i=>'CH'+i).join(', '):'ADC mode · '+t.map((x,i)=>'CH'+i+' '+x.replace('ID ','')).join(' · ');$('indep').className='indep '+(e.length?'t-cy':t.every(x=>x.startsWith('ID '))?'t-ok':'t-amb')}
else{$('indep').textContent='Capture a baseline, then touch one input to earth.';$('indep').className='indep'}
if(rows.length>=MAXROWS&&!full){full=true;pageEvent('log full ('+MAXROWS+' rows); download and clear')}
draw();upc++;if(now-upStamp>=1000){ups=upc*1000/(now-upStamp);upc=0;upStamp=now}
$('chartHint').textContent=adc?'Last 20 s in ADC counts (1023 = '+(d.cfg.fs/1000).toFixed(1)+' V): min–max band and mean per update.':'Last 20 s in CPU cycles ('+d.mhz+' per µs): min–max band and mean per update.';
$('live').textContent='LIVE · '+MODES[d.cfg.mode].toUpperCase()+' · '+ups.toFixed(0)+' updates/s · '+lat.toFixed(0)+' ms · '+(d.sps/1000).toFixed(1)+'k samples/s · up '+(d.up/1000).toFixed(0)+' s · heap '+d.heap;
$('logInfo').textContent=rows.length.toLocaleString()+' rows · '+evs.length+' events · session '+(sms/60000).toFixed(1)+' min · '+fw}
async function tick(){const s=performance.now();try{const ac=new AbortController(),to=setTimeout(()=>ac.abort(),2000);
const r=await fetch('/data?ev='+evLast,{cache:'no-store',signal:ac.signal});const d=await r.json();clearTimeout(to);lat=performance.now()-s;
if(online!==true){online=true;$('conn').className='dot on';pageEvent('connected')}handle(d)}
catch(e){if(online!==false){online=false;$('conn').className='dot';$('live').textContent='OFFLINE · retrying';pageEvent('connection lost')}}
setTimeout(tick,Math.max(0,50-(performance.now()-s)))}
$('dl').onclick=()=>{const p=['# mux-test session log\n# firmware,'+fw+'\n# session_start,'+new Date(t0).toISOString()+'\n# downloaded,'+new Date().toISOString()+'\n'];
Object.keys(cfgs).forEach(k=>{const g=cfgs[k];p.push('# settings_rev,'+k+',lock='+(g.lock==255?'scan':'ch'+g.lock)+';mode='+MODES[g.mode]+';pull_ohm='+g.pull+';mux_ohm='+g.ron+';a0_load_ohm='+g.load+';adc_full_scale_mv='+g.fs+';timeout_us='+g.ceil+';samples='+g.samples+';window_ms='+g.window+';filter='+(g.median?'median':'mean')+';ema='+(g.ema?'on':'off')+';alpha_pct='+g.alpha+';band_pct='+g.band+';contact_pct='+g.contact+'\n')});
evs.forEach(e=>p.push('# event,'+e.src+','+e.ms+','+e.text.replace(/[,\n]/g,';')+'\n'));
p.push('session_ms,device_ms,channel,mode,value,frame_value,valid,baseline,delta_pct,state,interval_min,interval_max,interval_mean,frames,samples,timeouts_or_saturated,p2p_last_frame,settings_rev,latency_ms,resistance_ohm\n');
for(let i=0;i<rows.length;i+=5000)p.push(rows.slice(i,i+5000).map(r=>r.join(',')).join('\n')+'\n');
const a=document.createElement('a');a.href=URL.createObjectURL(new Blob(p,{type:'text/csv'}));a.download='mux_session_'+new Date(t0).toISOString().replace(/[:.]/g,'-')+'.csv';a.click();setTimeout(()=>URL.revokeObjectURL(a.href),5000)};
$('clr').onclick=()=>{if(confirm('Clear the session log?')){rows=[];evs=[];full=false;t0=Date.now();pageEvent('log cleared');showEv()}};
pageEvent('session started');tick();
</script></body></html>
)rawliteral";

void handleData(){
  uint32_t since=server.hasArg("ev")?(uint32_t)server.arg("ev").toInt():0;
  String j;j.reserve(2600);
  j="{\"fw\":\"";j+=FIRMWARE_VERSION;j+="\",\"up\":";j+=millis();j+=",\"heap\":";j+=ESP.getFreeHeap();
  j+=",\"sps\":";j+=samplesPerSec;j+=",\"rev\":";j+=settingsRev;j+=",\"mhz\":";j+=CYCLES_PER_US;
  j+=",\"cfg\":{\"mode\":";j+=cfg.mode;j+=",\"ceil\":";j+=cfg.ceilUs;j+=",\"samples\":";j+=cfg.samples;j+=",\"window\":";j+=cfg.windowMs;
  j+=",\"median\":";j+=cfg.median?"true":"false";j+=",\"ema\":";j+=cfg.emaOn?"true":"false";j+=",\"alpha\":";j+=cfg.alphaPct;
  j+=",\"band\":";j+=cfg.bandPct;j+=",\"contact\":";j+=cfg.contactPct;j+=",\"pull\":";j+=cfg.pullOhm;j+=",\"ron\":";j+=cfg.ronOhm;j+=",\"load\":";j+=A0_LOAD_OHM;j+=",\"fs\":";j+=ADC_FULL_SCALE_MV;j+=",\"vcc\":";j+=SUPPLY_MV;j+=",\"lock\":";j+=cfg.lockCh;j+="},\"sel_fault_a\":";j+=selFaultA;j+=",\"sel_fault_b\":";j+=selFaultB;j+=",\"ch\":[";
  for(uint8_t i=0;i<MUX_CHANNELS;i++){
    Channel& c=chans[i];
    if(i)j+=',';
    j+="{\"valid\":";j+=c.valid?"true":"false";j+=",\"v\":";j+=String(c.value,3);j+=",\"f\":";j+=String(c.frameValue,3);
    j+=",\"b\":";j+=String(baseline[i],3);
    j+=",\"p2p\":";j+=c.p2p;j+=",\"af\":";j+=c.aggFrames;j+=",\"as\":";j+=c.aggSamples;j+=",\"at\":";j+=c.aggTimeouts;
    j+=",\"mn\":";j+=String(c.aggMin,3);j+=",\"mx\":";j+=String(c.aggMax,3);j+=",\"avg\":";j+=String(c.aggFrames?c.aggSum/c.aggFrames:0,3);j+='}';
    c.aggFrames=c.aggSamples=c.aggTimeouts=0;c.aggSum=0;c.aggMin=c.aggMax=0;
  }
  j+="],\"ev\":[";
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

bool argInRange(const char* name,long lo,long hi,long& out){
  String s=server.arg(name);if(!s.length()||s.length()>6)return false;
  for(unsigned i=0;i<s.length();i++)if(s[i]<'0'||s[i]>'9')return false;
  out=s.toInt();return out>=lo&&out<=hi;
}
void handleSettings(){
  Settings next=cfg;long v;
  const char* bad=nullptr;
  if(server.hasArg("mode")){if(argInRange("mode",0,2,v)){if(v!=next.mode){next.mode=v;next.ceilUs=v==MODE_FALL?FALL_CEIL_US_DEFAULT:RISE_CEIL_US_DEFAULT;}}else bad="mode must be 0 (fall), 1 (rise) or 2 (adc)";}
  if(server.hasArg("pull")){if(argInRange("pull",10,100000,v))next.pullOhm=v;else bad="pull must be 10-100000 ohm";}
  if(server.hasArg("ron")){if(argInRange("ron",0,5000,v))next.ronOhm=v;else bad="ron must be 0-5000 ohm";}
  if(server.hasArg("ceil")&&next.mode!=MODE_ADC){
    long lo=next.mode==MODE_RISE?10:1000,hi=next.mode==MODE_RISE?500:20000;
    if(argInRange("ceil",lo,hi,v))next.ceilUs=v;else bad=next.mode==MODE_RISE?"rise timeout must be 10-500 us":"fall timeout must be 1000-20000 us";
  }
  if(server.hasArg("n")){if(argInRange("n",1,MAX_SAMPLES,v))next.samples=v;else bad="n must be 1-64";}
  if(server.hasArg("window")){if(argInRange("window",0,200,v))next.windowMs=v;else bad="window must be 0-200 ms";}
  if(server.hasArg("median")){if(argInRange("median",0,1,v))next.median=v;else bad="median must be 0 or 1";}
  if(server.hasArg("ema")){if(argInRange("ema",0,1,v))next.emaOn=v;else bad="ema must be 0 or 1";}
  if(server.hasArg("alpha")){if(argInRange("alpha",1,100,v))next.alphaPct=v;else bad="alpha must be 1-100";}
  if(server.hasArg("band")){if(argInRange("band",1,100,v))next.bandPct=v;else bad="band must be 1-100";}
  if(server.hasArg("contact")){if(argInRange("contact",5,1000,v))next.contactPct=v;else bad="contact must be 5-1000";}
  if(server.hasArg("lock")){if(argInRange("lock",0,255,v)&&(v<MUX_CHANNELS||v==255))next.lockCh=v;else bad="lock must be 0-3 or 255";}
  if(bad){server.send(400,"text/plain",bad);return;}
  bool measurementChanged=next.mode!=cfg.mode||next.ceilUs!=cfg.ceilUs||next.samples!=cfg.samples||next.windowMs!=cfg.windowMs||next.median!=cfg.median;
  cfg=next;settingsRev++;
  if(measurementChanged){applyPinMode();resetReadings();} // EMA and band changes keep the readings running
  if(next.lockCh!=255&&server.hasArg("lock")){selectChannel(cfg.lockCh);logEvent("locked on CH%u: A(D2)=%u B(D3)=%u",cfg.lockCh,cfg.lockCh&1,(cfg.lockCh>>1)&1);}
  else if(server.hasArg("lock"))logEvent("channel lock off, scanning all");
  logEvent("rev %u: %s pull=%u ron=%u n=%u win=%ums %s ema=%s/%u%%",settingsRev,cfg.mode==MODE_ADC?"ADC":cfg.mode==MODE_RISE?"RISE":"FALL",(unsigned)cfg.pullOhm,(unsigned)cfg.ronOhm,cfg.samples,cfg.windowMs,cfg.median?"median":"mean",cfg.emaOn?"on":"off",cfg.alphaPct);
  server.send(200,"application/json",String("{\"rev\":")+settingsRev+"}");
}

void handleBaseline(){
  String a=server.arg("action");
  if(a=="clear"){for(uint8_t i=0;i<MUX_CHANNELS;i++)baseline[i]=0;logEvent("baseline cleared");}
  else if(a=="capture"){
    for(uint8_t i=0;i<MUX_CHANNELS;i++)baseline[i]=chans[i].valid&&chans[i].value>0?chans[i].value:0;
    logEvent("baseline: %.1f %.1f %.1f %.1f",baseline[0],baseline[1],baseline[2],baseline[3]);
  }else{server.send(400,"text/plain","action must be capture or clear");return;}
  server.send(200,"application/json","{\"ok\":true}");
}

void setup(){
  Serial.begin(115200);
  pinMode(MUX_A_PIN,OUTPUT);pinMode(MUX_B_PIN,OUTPUT);
  applyPinMode();
  selectChannel(0);
  logEvent("boot %s, reset: %s",FIRMWARE_VERSION,ESP.getResetReason().c_str());

  snprintf(hostName,sizeof(hostName),"sbox-mux-%06x",ESP.getChipId());
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  WiFi.softAP((String("SBox-MuxTest-")+String(ESP.getChipId(),HEX)).c_str());

  httpUpdater.setup(&server,"/update");
  server.on("/",[](){server.sendHeader("Cache-Control","no-store");server.send_P(200,"text/html",INDEX_HTML);});
  server.on("/data",HTTP_GET,handleData);
  server.on("/settings",HTTP_POST,handleSettings);
  server.on("/baseline",HTTP_POST,handleBaseline);
  server.onNotFound([](){server.send(404,"text/plain","Open http://192.168.4.1/");});
  server.begin();

  ArduinoOTA.setHostname(hostName);
  ArduinoOTA.onStart([](){otaBusy=true;logEvent("OTA update started");});
  ArduinoOTA.onEnd([](){otaBusy=false;});
  ArduinoOTA.onError([](ota_error_t e){otaBusy=false;logEvent("OTA error %u",(unsigned)e);});
  ArduinoOTA.begin(); // also starts mDNS
  MDNS.addService("http","tcp",80);
  Serial.printf("%s ready: hotspot SBox-MuxTest-%x, http://192.168.4.1/\n",FIRMWARE_VERSION,ESP.getChipId());
}

void loop(){
  ArduinoOTA.handle();
  if(otaBusy){yield();return;}
  server.handleClient();
  MDNS.update();
  advanceSensing();
  unsigned long now=millis();
  if(now-rateStamp>=1000){
    samplesPerSec=totalSamples*1000/(now-rateStamp);totalSamples=0;rateStamp=now;
    static uint8_t lastClients=0;uint8_t clients=WiFi.softAPgetStationNum();
    if(clients!=lastClients){logEvent("hotspot clients: %u",clients);lastClients=clients;}
    static uint32_t minHeap=UINT32_MAX;uint32_t heap=ESP.getFreeHeap();
    if(heap<8000&&heap<minHeap)logEvent("low heap: %u bytes",heap);
    if(heap<minHeap)minHeap=heap;
  }
  yield();
}

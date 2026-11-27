#include <WiFi.h>
#include <WebServer.h>

const int touchPin1 = 12;
const int touchPin2 = 14;
const int threshold = 8;

// Declared above first use (Arduino IDE auto-prototype bug)
struct Rec { uint32_t ms; int16_t r1, r2, s1, s2; };

const int BUF = 256;   // readings kept for the web client between polls
const int MAXN = 50;   // max raw samples per reading
const int MAXK = 15;   // max rolling median window

Rec buf[BUF];
uint32_t seq = 0;

// Runtime settings (RAM only, reset on reboot)
int nSamples = 10;     // raw touchRead samples per reading
int gapMs = 2;         // delay between raw samples
int periodMs = 50;     // one reading every periodMs
int medK = 5;          // rolling median window, in readings
bool smoothOn = true;  // detection uses smoothed values when true

int hist1[MAXK], hist2[MAXK], hIdx = 0;
bool histInit = false;
uint32_t lastRead = 0;

WebServer server(80);

const char PAGE[] = R"rawliteral(
<!DOCTYPE html><html><head><meta name="viewport" content="width=device-width,initial-scale=1"><title>Touch</title>
<style>
body{margin:0;height:100vh;display:flex;flex-direction:column;font-family:sans-serif;background:#111;color:#eee}
.bar{display:flex;flex-wrap:wrap;gap:6px;align-items:center;padding:4px 8px;font-size:13px}
.h{padding:2px 8px;font-size:13px;height:16px}
canvas{flex:1 1 0;min-height:0;width:100%;display:block}
select,button,input{background:#222;color:#eee;border:1px solid #555;padding:3px 6px}
input[type=number]{width:52px}
</style></head><body>
<div class="bar">Window
<select id="w">
<option value="10000">10 s</option><option value="30000" selected>30 s</option><option value="60000">1 min</option>
<option value="300000">5 min</option><option value="900000">15 min</option><option value="3600000">1 h</option><option value="0">All</option>
</select>
<button onclick="dl()">Download CSV</button><button onclick="H.length=0;redraw()">Clear</button><span id="cnt"></span></div>
<div class="bar">
Samples<input id="n" type="number" min="1" max="50">
Gap ms<input id="g" type="number" min="0" max="50">
Period ms<input id="p" type="number" min="10" max="5000">
Median K<input id="k" type="number" min="1" max="15">
Poll ms<input id="poll" type="number" min="50" max="5000" value="200">
<label><input id="sm" type="checkbox" onchange="apply()"> Smoothing</label>
<button onclick="apply()">Apply</button></div>
<div class="h" id="h1" style="color:#f44"></div><canvas id="c1"></canvas>
<div class="h" id="h2" style="color:#4af"></div><canvas id="c2"></canvas>
<script>
const H=[];let OFF=null,TH=0,S=0;
const $=id=>document.getElementById(id),W=$('w');
const lab=t=>new Date(t+OFF).toTimeString().slice(0,8);

function draw(cv,a,b,col){
 const x=cv.getContext('2d'),w=cv.width=cv.clientWidth,h=cv.height=cv.clientHeight;
 const L=50,R=10,T=8,B=22,pw=w-L-R,ph=h-T-B;
 x.clearRect(0,0,w,h);
 if(!H.length||pw<10||ph<10)return;
 const sm=$('sm').checked,now=H[H.length-1][0],win=+W.value,t0=win?now-win:H[0][0],span=now-t0||1;
 const d=H.filter(r=>r[0]>=t0),ks=sm?[a,b]:[a];
 let lo=Infinity,hi=-Infinity;
 for(const r of d)for(const k of ks){if(r[k]<lo)lo=r[k];if(r[k]>hi)hi=r[k];}
 lo-=2;hi+=2;
 const X=t=>L+(t-t0)/span*pw,Y=v=>T+ph-(v-lo)/(hi-lo)*ph;

 x.strokeStyle='#333';x.fillStyle='#aaa';x.font='11px sans-serif';x.lineWidth=1;
 x.textAlign='right';x.textBaseline='middle';
 for(let i=0;i<=4;i++){const v=lo+(hi-lo)*i/4,y=Y(v);x.beginPath();x.moveTo(L,y);x.lineTo(L+pw,y);x.stroke();x.fillText(v.toFixed(0),L-4,y);}
 x.textAlign='center';x.textBaseline='top';
 for(let i=0;i<=5;i++){const t=t0+span*i/5,px=X(t);x.beginPath();x.moveTo(px,T);x.lineTo(px,T+ph);x.stroke();x.fillText(lab(t),px,T+ph+4);}
 x.strokeStyle='#888';x.strokeRect(L,T,pw,ph);
 if(TH>lo&&TH<hi){x.strokeStyle='#ff0';x.setLineDash([4,4]);x.beginPath();x.moveTo(L,Y(TH));x.lineTo(L+pw,Y(TH));x.stroke();x.setLineDash([]);}

 const line=(k,c,lw)=>{
  x.strokeStyle=c;x.lineWidth=lw;x.beginPath();x.moveTo(X(d[0][0]),Y(d[0][k]));
  let px0=null,mn,mx;
  const flush=()=>{x.lineTo(px0,Y(mn));x.lineTo(px0,Y(mx));};
  for(const r of d){
   const px=Math.round(X(r[0]));
   if(px!==px0){if(px0!==null)flush();px0=px;mn=mx=r[k];}
   else{if(r[k]<mn)mn=r[k];if(r[k]>mx)mx=r[k];}
  }
  flush();x.stroke();
 };
 if(sm){line(a,'#666',1);line(b,col,2);}else line(a,col,1.5);
}
function redraw(){draw($('c1'),1,3,'#f44');draw($('c2'),2,4,'#4af');}

function dl(){
 const tz=new Date().getTimezoneOffset()*60000;
 let s='esp_ms,pc_time,pin12_raw,pin14_raw,pin12_smooth,pin14_smooth\n';
 for(const r of H)s+=r[0]+','+new Date(r[0]+OFF-tz).toISOString().slice(0,23).replace('T',' ')+','+r[1]+','+r[2]+','+r[3]+','+r[4]+'\n';
 const a=document.createElement('a');
 a.href=URL.createObjectURL(new Blob([s],{type:'text/csv'}));
 a.download='touch_log.csv';a.click();
}

function load(t){
 const v=t.split(',');
 ['n','g','p','k'].forEach((id,i)=>$(id).value=v[i]);
 $('sm').checked=v[4]=='1';TH=+v[5];redraw();
}
async function apply(){
 const q=['n','g','p','k'].map(i=>i+'='+$(i).value).join('&')+'&sm='+($('sm').checked?1:0);
 try{load(await (await fetch('/set?'+q)).text());}catch(e){}
}

async function tick(){
 try{
  const L=(await (await fetch('/d?s='+S)).text()).trim().split('\n');
  S=+L[0];
  for(let i=1;i<L.length;i++){
   const v=L[i].split(',').map(Number);
   if(H.length&&v[0]<H[H.length-1][0]){H.length=0;OFF=null;}
   H.push(v);
  }
  if(H.length){
   const r=H[H.length-1];
   if(OFF===null)OFF=Date.now()-r[0];
   $('h1').textContent='Pin 12  raw '+r[1]+'  smooth '+r[3];
   $('h2').textContent='Pin 14  raw '+r[2]+'  smooth '+r[4];
  }
  $('cnt').textContent=H.length+' pts';
  redraw();
 }catch(e){}
 setTimeout(tick,Math.max(50,+$('poll').value||200));
}
W.onchange=redraw;onresize=redraw;
fetch('/cfg').then(r=>r.text()).then(load).catch(()=>{});
tick();
</script></body></html>
)rawliteral";

int medianOf(const int *a, int n) {
  int t[MAXN];
  for (int i = 0; i < n; i++) {
    int v = a[i], j = i;
    while (j > 0 && t[j - 1] > v) { t[j] = t[j - 1]; j--; }
    t[j] = v;
  }
  return t[n / 2];
}

void takeReading() {
  int a1[MAXN], a2[MAXN];
  long sum1 = 0, sum2 = 0;

  for (int i = 0; i < nSamples; i++) {
    a1[i] = touchRead(touchPin1); sum1 += a1[i]; delay(gapMs);
    a2[i] = touchRead(touchPin2); sum2 += a2[i]; delay(gapMs);
  }

  int r1 = sum1 / nSamples;            // raw: plain mean, same as before
  int r2 = sum2 / nSamples;
  int m1 = medianOf(a1, nSamples);     // stage 1: median of raw samples
  int m2 = medianOf(a2, nSamples);

  if (!histInit) {                     // seed with real values, never zeros (zero reads as touched)
    for (int i = 0; i < MAXK; i++) { hist1[i] = m1; hist2[i] = m2; }
    hIdx = 0;
    histInit = true;
  }
  hist1[hIdx] = m1;
  hist2[hIdx] = m2;
  hIdx = (hIdx + 1) % medK;
  int s1 = medianOf(hist1, medK);      // stage 2: rolling median over readings
  int s2 = medianOf(hist2, medK);

  Rec &r = buf[seq % BUF];
  r.ms = millis(); r.r1 = r1; r.r2 = r2; r.s1 = s1; r.s2 = s2;
  seq++;

  int d1 = smoothOn ? s1 : r1;
  int d2 = smoothOn ? s2 : r2;
  Serial.print(d1);
  Serial.print("\t");
  Serial.println(d2);
  if (d1 < threshold && d2 < threshold) {
    Serial.println(" -> BOTH STABLE DETECTED!");
  }
}

String cfg() {
  return String(nSamples) + "," + gapMs + "," + periodMs + "," + medK + "," + (smoothOn ? 1 : 0) + "," + threshold;
}

void handleData() {
  uint32_t from = server.arg("s").toInt();
  if (from > seq || seq - from > (uint32_t)BUF) from = seq > (uint32_t)BUF ? seq - BUF : 0;
  String out;
  out.reserve(16 + (seq - from) * 28);
  out += String(seq) + "\n";
  for (uint32_t i = from; i < seq; i++) {
    const Rec &r = buf[i % BUF];
    out += String(r.ms) + "," + r.r1 + "," + r.r2 + "," + r.s1 + "," + r.s2 + "\n";
  }
  server.send(200, "text/plain", out);
}

void handleSet() {
  if (server.hasArg("n")) nSamples = constrain(server.arg("n").toInt(), 1, MAXN);
  if (server.hasArg("g")) gapMs = constrain(server.arg("g").toInt(), 0, 50);
  if (server.hasArg("p")) periodMs = constrain(server.arg("p").toInt(), 10, 5000);
  if (server.hasArg("k")) medK = constrain(server.arg("k").toInt(), 1, MAXK);
  if (server.hasArg("sm")) smoothOn = server.arg("sm").toInt() != 0;
  histInit = false;
  server.send(200, "text/plain", cfg());
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  IPAddress ip(192, 168, 5, 1);
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(ip, ip, IPAddress(255, 255, 255, 0));
  WiFi.softAP("Elevox-Touch", "");

  server.on("/", []() { server.send(200, "text/html", PAGE); });
  server.on("/d", handleData);
  server.on("/cfg", []() { server.send(200, "text/plain", cfg()); });
  server.on("/set", handleSet);
  server.begin();
}

void loop() {
  server.handleClient();
  if (millis() - lastRead >= (uint32_t)periodMs) {
    lastRead = millis();
    takeReading();
  }
}

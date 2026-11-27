// Web page served at /. Kept in a header so the Arduino prototype generator does not scan the JavaScript.
#pragma once
#include <pgmspace.h>
const char PAGE_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Elevox touch</title>
<style>
body{margin:0;padding:14px;font-family:system-ui,sans-serif;background:#111;color:#eee;max-width:900px}
h1{font-size:20px;margin:0 0 10px}h2{font-size:15px;margin:18px 0 6px;color:#aaa}
.row{display:flex;flex-wrap:wrap;gap:10px}
.card{background:#1c1c1c;border:1px solid #333;border-radius:6px;padding:10px 12px;min-width:150px;flex:1}
.big{font-size:26px;font-variant-numeric:tabular-nums}.m{color:#999;font-size:13px}
.free{color:#6c6}.contact{color:#f55;font-weight:600}
canvas{width:100%;height:200px;margin-bottom:8px;background:#0b0b0b;border:1px solid #333;border-radius:6px;display:block}
input,button{background:#222;color:#eee;border:1px solid #555;border-radius:4px;padding:6px 9px;font-size:14px}
button{cursor:pointer}a{color:#6af}.key{display:inline-block;width:12px;height:3px;margin:0 4px 3px 0;vertical-align:middle}
</style></head><body>
<h1>Elevox touch hooks</h1>
<div class="row">
 <div class="card"><div class="m"><span class="key" style="background:#4af"></span>Hook A (GPIO12)</div>
  <div class="big" id="av">-</div><div class="m" id="ad">-</div><div id="as">-</div></div>
 <div class="card"><div class="m"><span class="key" style="background:#fa4"></span>Hook B (GPIO14)</div>
  <div class="big" id="bv">-</div><div class="m" id="bd">-</div><div id="bs">-</div></div>
 <div class="card"><div class="m">Battery</div><div class="big" id="bp">-</div><div class="m" id="bt">-</div></div>
</div>
<h2>Live graph, one panel per hook</h2>
<div class="row" style="align-items:center;margin-bottom:6px">
 <span class="m">Zoom:</span>
 <button class="zm" data-z="auto">Auto (last 10 s)</button>
 <button class="zm" data-z="all">Whole 30 s</button>
 <button class="zm" data-z="refs">Fit calibration lines</button>
 <span class="m" style="margin-left:10px">Smoothing:</span>
 <button class="sm" data-l="0">Off</button><button class="sm" data-l="1">Low</button>
 <button class="sm" data-l="2">Medium</button><button class="sm" data-l="3">High</button>
 <label class="m"><input type="checkbox" id="showRaw" checked> raw frames</label>
 <span class="m">dashed = free/baseline · dash-dot = grounded · dotted = contact switch point</span>
</div>
<canvas id="ga"></canvas><canvas id="gb"></canvas>
<p class="m" id="info">Connecting...</p>
<div class="row">
 <button id="base">Take baseline (hooks free)</button>
 <span>Contact when value drops <input id="thr" type="number" min="2" max="90" style="width:60px">% below baseline
 <button id="thrSave">Save</button></span>
 <button id="pause">Pause graph</button>
</div>
<h2>Calibration (free / grounded)</h2>
<p class="m">Do the three captures in order, 2 s each, with the box on the power source it will use.
Ground a hook the same way it will be grounded in use. A calibrated hook shows a level: 0% = free, 100% = grounded,
CONTACT above 60%.</p>
<div class="row">
 <button class="cal" data-s="free">1. Capture FREE (both hooks free)</button>
 <button class="cal" data-s="gnd_a">2. Capture GROUNDED A (A grounded, B free)</button>
 <button class="cal" data-s="gnd_b">3. Capture GROUNDED B (B grounded, A free)</button>
 <button class="cal" data-s="clear">Clear calibration</button>
</div>
<p id="calmsg" class="m">-</p>
<p id="caltab" class="m">-</p>
<h2>Wi-Fi</h2>
<p class="m" id="wifi">-</p>
<form id="wf" class="row"><input id="ssid" placeholder="Network name (SSID)" maxlength="32">
<input id="pass" type="password" placeholder="Password (blank keeps the saved one)" maxlength="64">
<button>Connect</button></form>
<h2>Firmware update</h2>
<p class="m">Upload a .bin at <a href="/update">/update</a>, or use the network port in the Arduino IDE. <span id="fw"></span></p>
<script>
const $=id=>document.getElementById(id);
const N=300, A=[], B=[], AR=[], BR=[];let last=null, paused=false, thrSet=false;
// Each hook gets its own panel and its own auto zoom, so a small change on one hook is not
// flattened by a big offset on the other. The scale eases toward its target to stop jitter.
// Auto zoom: each hook's panel scales to its own smoothed line (last 10 s by default), with a minimum
// span so the noise floor is not blown up, and eases toward the new range so it zooms in and out smoothly.
let zoom='auto';const view={a:null,b:null};const MIN_SPAN=12;
function refLines(h){return h.cal.ok?[[h.cal.free,[6,4]],[h.cal.gnd,[12,3,2,3]],[h.cal.free+(h.cal.gnd-h.cal.free)*0.6,[2,4]]]
 :[[h.base,[6,4]],[h.base*(1-last.thr/100),[2,4]]]}
function panel(id,key,data,raw,col,title){
 const c=$(id),r=c.getBoundingClientRect(),dpr=window.devicePixelRatio||1;
 c.width=r.width*dpr;c.height=r.height*dpr;const x=c.getContext('2d');x.scale(dpr,dpr);
 const W=r.width,H=r.height;x.clearRect(0,0,W,H);
 if(!last||!data.length)return;
 const hk=last[key],refs=refLines(hk).filter(l=>l[0]>0);
 const win=zoom==='auto'?data.slice(-100):data;
 let lo=Math.min(...win),hi=Math.max(...win);
 if(zoom==='refs')refs.forEach(l=>{lo=Math.min(lo,l[0]);hi=Math.max(hi,l[0])});
 if(hi-lo<MIN_SPAN){const m=(hi+lo)/2;lo=m-MIN_SPAN/2;hi=m+MIN_SPAN/2}
 const pad=(hi-lo)*0.15;lo-=pad;hi+=pad;
 const v=view[key];
 if(!v)view[key]={lo,hi};else{
  // zoom out fast when the line leaves the view, zoom in slowly
  const out=lo<v.lo||hi>v.hi,k=out?0.5:0.08;v.lo+=(lo-v.lo)*k;v.hi+=(hi-v.hi)*k;lo=v.lo;hi=v.hi}
 const span=hi-lo,Y=y=>H-14-(y-lo)/span*(H-30),X=i=>46+i*(W-54)/(N-1);
 x.font='11px system-ui';
 for(let k=0;k<=4;k++){const yv=lo+span*k/4,yy=Y(yv);x.fillStyle='#777';
  x.fillText(yv.toFixed(span<40?1:0),4,yy+4);x.strokeStyle='#222';x.beginPath();x.moveTo(46,yy);x.lineTo(W,yy);x.stroke()}
 x.save();x.beginPath();x.rect(46,0,W-46,H);x.clip();
 refs.forEach(([yv,dash])=>{x.strokeStyle=col+'9';x.setLineDash(dash);x.beginPath();x.moveTo(46,Y(yv));x.lineTo(W,Y(yv));x.stroke()});
 x.setLineDash([]);
 refs.forEach(([yv])=>{if(yv>hi||yv<lo){x.fillStyle=col+'9';x.fillText(yv>hi?'▲ '+yv.toFixed(0):'▼ '+yv.toFixed(0),W-60,yv>hi?24:H-18)}});
 const off=N-data.length,line=(d,w,c)=>{x.strokeStyle=c;x.lineWidth=w;x.beginPath();
  d.forEach((yv,i)=>i?x.lineTo(X(i+off),Y(yv)):x.moveTo(X(i+off),Y(yv)));x.stroke()};
 if($('showRaw').checked)line(raw,1,col+'55');
 line(data,2.2,col);x.lineWidth=1;x.restore();
 const st=hk.gnd?'GROUNDED':last.linked?'LINKED':hk.contact?'CONTACT':'free';
 x.fillStyle=col;x.font='600 12px system-ui';
 x.fillText(title+' · '+data[data.length-1].toFixed(1)+' · '+st+(hk.cal.ok?' · level '+hk.cal.level+'%':''),50,13);
}
function draw(){panel('ga','a',A,AR,'#4af','Hook A (GPIO12)');panel('gb','b',B,BR,'#fa4','Hook B (GPIO14)')}
function setZoom(z){zoom=z;view.a=view.b=null;document.querySelectorAll('.zm').forEach(b=>b.style.borderColor=b.dataset.z===z?'#4af':'#555');draw()}
function hook(p,h,running,linked){$(p+'v').textContent=h.v.toFixed(1);
 $(p+'d').textContent=h.cal.ok?'level '+h.cal.level+'% (free '+h.cal.free.toFixed(1)+' → grounded '+h.cal.gnd.toFixed(1)+')':
  running?'taking baseline...':'not calibrated · baseline '+h.base.toFixed(1)+' · drop '+h.drop.toFixed(1)+'%';
 const s=$(p+'s'),bad=h.gnd||linked||h.contact;
 s.textContent=h.gnd?'GROUNDED (wire to GND)':linked?'LINKED to the other hook':running?'-':h.contact?'CONTACT (touch)':'free';
 s.className=bad?'contact':'free'}
async function poll(){
 try{const d=await(await fetch('/data',{cache:'no-store'})).json();
  if(!last||d.seq!==last.seq){if(!paused){A.push(d.a.v);B.push(d.b.v);AR.push(d.a.raw);BR.push(d.b.raw);if(A.length>N){A.shift();B.shift();AR.shift();BR.shift()}}}
  last=d;hook('a',d.a,d.baseline_running,d.linked);hook('b',d.b,d.baseline_running,d.linked);
  $('bp').textContent=d.bat.ok?d.bat.pct+'%':'-';
  $('bt').textContent=d.bat.ok?d.bat.v.toFixed(2)+' V · LED '+d.bat.led:'no battery reading';
  if(!thrSet){$('thr').value=d.thr;thrSet=true}
  const wf=d.wifi;$('wifi').textContent=(wf.sta?'Connected to '+wf.ssid+' at '+wf.ip+' ('+wf.rssi+' dBm)':'Not on a network')+' · hotspot '+wf.ap+' · '+wf.host;
  $('calmsg').textContent=d.cal_msg||(d.cal_step?'capturing...':'');
  const ct=(n,h)=>n+': '+(h.cal.free>0?'free '+h.cal.free.toFixed(1):'free -')+', '+(h.cal.gnd>0?'grounded '+h.cal.gnd.toFixed(1):'grounded -')+(h.cal.ok?' ✓':'');
  $('caltab').textContent=ct('A',d.a)+'   ·   '+ct('B',d.b)+'   ·   crosstalk correction '+
   (d.xtalk.ok?'ON (separation '+d.xtalk.sep+'%)':d.xtalk.sep>0?'OFF: hooks too coupled ('+d.xtalk.sep+'%)':'off (needs all 3 captures)');
  document.querySelectorAll('.cal').forEach(b=>b.disabled=!!d.cal_step&&b.dataset.s!=='clear');
  document.querySelectorAll('.sm').forEach(b=>b.style.borderColor=+b.dataset.l===d.smooth?'#4af':'#555');
  $('fw').textContent=d.fw;$('info').textContent='Contacts since ON: '+d.contacts+' · uptime '+Math.round(d.up/1000)+' s';
  if(!paused)draw();
 }catch(e){$('info').textContent='No connection to the box...'}
 setTimeout(poll,100);
}
const post=(u,b)=>fetch(u,{method:'POST',body:new URLSearchParams(b)}).then(async r=>{if(!r.ok)alert(await r.text())});
$('base').onclick=()=>post('/baseline',{});
$('thrSave').onclick=()=>post('/threshold',{pct:$('thr').value});
$('pause').onclick=()=>{paused=!paused;$('pause').textContent=paused?'Resume graph':'Pause graph'};
$('wf').onsubmit=e=>{e.preventDefault();post('/wifi',{ssid:$('ssid').value.trim(),pass:$('pass').value});$('pass').value=''};
document.querySelectorAll('.cal').forEach(b=>b.onclick=()=>{
 if(b.dataset.s==='clear'&&!confirm('Clear the saved calibration for both hooks?'))return;post('/cal',{step:b.dataset.s})});
document.querySelectorAll('.zm').forEach(b=>b.onclick=()=>setZoom(b.dataset.z));setZoom('auto');
document.querySelectorAll('.sm').forEach(b=>b.onclick=()=>post('/smooth',{level:b.dataset.l}));
$('showRaw').onchange=draw;
window.onresize=draw;poll();
</script></body></html>)rawliteral";

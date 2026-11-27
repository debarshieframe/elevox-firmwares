// Auto-generated from index.html — run: python tools/embed_html.py
#include "index_html.h"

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
<header><div class="dot" id="conn"></div><h1>MUX TEST · 4 CHANNELS · v1.16</h1><span class="live" id="live">connecting…</span></header>
<div class="wrap">
<div class="box"><div class="row"><button class="pri" id="base">CAPTURE BASELINE (all inputs free)</button><button id="baseClr">CLEAR BASELINE</button><span class="indep" id="indep">Waiting for readings…</span></div>
<p class="hint">Capture baseline with all inputs free, then touch one input to earth. Δ and tags use that baseline.</p></div>
<div class="box"><h2>WIRING CHECK</h2><div class="row"><label for="lk">Channel lock</label><select id="lk"><option value="255">scan all (normal)</option><option value="0">hold CH0</option><option value="1">hold CH1</option><option value="2">hold CH2</option><option value="3">hold CH3</option></select><span class="s" id="lkInfo"></span></div>
<p class="hint">Holding a channel keeps D2/D3 still so you can check the 4051 with a multimeter (to GND): pin 16 = 3.3 V; pins 6, 7, 8, 9 = 0 V; pin 11 (A) and pin 10 (B) as listed; continuity from the input connector to the listed X pin. COM is on D1 (sense/charge). Fit 22 nF between 3V3 and GND. Other channels pause while held. Note: D3 is GPIO0 (boot pin) — do not hold it LOW at power-up.</p><p class="s" id="selInfo"></p></div>
<div class="g4" id="cards"></div>
<div class="box"><canvas id="ch" width="900" height="200"></canvas><div class="lg" id="lg"></div><p class="hint" id="chartHint">Last 20 s: min–max band and mean per update.</p></div>
<div class="box"><h2>MEASUREMENT</h2><div class="row">
<label for="m">Mode</label><select id="m"><option value="1">RISE · internal pull-up on D1</option><option value="0">FALL · charge then time fall (needs COM→GND path)</option></select>
<label for="c">Timeout</label><select id="c"></select><label>µs</label></div>
<div class="row" style="margin-top:8px">
<label for="n">Samples / frame</label><select id="n"><option>1</option><option>4</option><option>8</option><option>16</option><option>32</option><option>64</option></select>
<label for="w">Frame time</label><select id="w"><option value="0">as fast as possible</option><option value="17">16.7 ms (60 Hz)</option><option value="20">20 ms (50 Hz)</option><option value="40">40 ms</option><option value="100">100 ms</option></select>
<label for="f">Filter</label><select id="f"><option value="1">median</option><option value="0">mean</option></select>
<label for="b">Free band ±</label><select id="b"><option>5</option><option>10</option><option>20</option><option>50</option></select><label>%</label>
<label for="ct">Earth contact at Δ ≥</label><select id="ct"><option>30</option><option>40</option><option>50</option><option>60</option><option>70</option><option>80</option><option>100</option><option>150</option></select><label>%</label>
<button class="pri" id="apply">APPLY</button></div>
<div class="row" style="margin-top:8px"><button class="tg" id="ema" role="switch">EMA OFF</button><label for="a">EMA new-frame weight</label><select id="a"><option>50</option><option>20</option><option>10</option><option>5</option></select><label>%</label></div>
<p class="hint">Wiring: 4051 A (pin 11) → D2, B (pin 10) → D3, COM (pin 3) → D1. No A0. Decoupling: 22 nF (223) from 3V3 to GND. Inputs (R‖200 pF to GND): CH0/X0 10 kΩ, CH1/X1 22 kΩ, CH2/X2 47 kΩ, CH3/X3 220 kΩ. RISE uses the ESP8266 internal pull-up on D1 (no external pull-up on COM). Optional 1 kΩ series on the D1–COM wire limits pin current if an input is shorted to GND. Changing mode/samples/window/filter/timeout clears the baseline.</p></div>
<div class="box"><h2>SESSION LOG</h2><div class="row"><span class="s" id="logInfo">-</span><button class="pri" id="dl" style="margin-left:auto">DOWNLOAD CSV</button><button id="clr">CLEAR</button></div>
<pre id="ev"></pre><p class="hint">Records every update for all 4 channels plus device and page events since this page opened. Keep only this one tab open; reloading starts a new session.</p></div>
<div class="box row"><a class="button" href="/update">FIRMWARE UPDATE</a><span class="hint">HTTP upload at /update.</span></div>
</div>
<script>
const $=id=>document.getElementById(id),COL=['#e2bf29','#77ccda','#6dd58a','#d98ae6'],CH=[0,1,2,3],SPAN=20000,STAB=2000,MAXROWS=1000000;
const CEILS={1:[20,50,100,200,500],0:[1000,2000,5000,10000,20000]},MODES=['fall','rise'];
let evLast=0,rows=[],evs=[],cfgs={},fw='-',t0=Date.now(),lat=0,ups=0,upc=0,upStamp=Date.now(),prevUp=null,online=null,init=false,cur=null,full=false;
const hist=CH.map(()=>[]),snap=[],lastContact=[-1e12,-1e12,-1e12,-1e12];
function snapMed(a){const b=[...a].sort((x,y)=>x-y),m=b.length>>1;return b.length&1?b[m]:(b[m-1]+b[m])/2}
$('cards').innerHTML=CH.map(i=>`<div class="box" style="--c:${COL[i]}"><div class="t"><span>CH${i} · INPUT ${i+1}</span><span class="tag" id="tag${i}">-</span></div><div class="n" id="v${i}">-</div>
<div class="s"><span id="dlb${i}">Δ from baseline</span> <span class="dl" id="d${i}">-</span></div>
<div class="s"><span id="us${i}">-</span> µs · baseline <span id="bl${i}">-</span> · p2p in frame <span id="pp${i}">-</span></div>
<div class="s">stability 2 s (own): <b id="st${i}">-</b></div>
<div class="s"><span id="tl${i}">timeouts</span> <b id="to${i}">-</b> · <span id="hz${i}">-</span> frames/s</div></div>`).join('');
$('lg').innerHTML=CH.map(i=>`<span style="--c:${COL[i]}">CH${i}</span>`).join('');
function pageEvent(t){evs.push({src:'page',ms:Date.now()-t0,text:t});showEv()}
function showEv(){$('ev').textContent=evs.slice(-60).map(e=>'['+e.src+' '+(e.ms/1000).toFixed(1)+'s] '+e.text).join('\n');$('ev').scrollTop=1e9}
function fillCeil(mode,val){$('c').innerHTML=CEILS[mode].map(v=>`<option>${v}</option>`).join('');if(val)$('c').value=val}
$('m').onchange=()=>{const m=$('m').value;fillCeil(m,CEILS[m][3])};
function draw(){const c=$('ch'),x=c.getContext('2d'),w=c.width,h=c.height,now=Date.now();x.clearRect(0,0,w,h);
let mn=Infinity,mx=-Infinity;hist.forEach(s=>s.forEach(p=>{if(now-p.t<=SPAN){mn=Math.min(mn,p.lo);mx=Math.max(mx,p.hi)}}));if(!isFinite(mn))return;
const pad=(mx-mn)*0.08||1;mn-=pad;mx+=pad;const X=t=>w-(now-t)/SPAN*w,Y=v=>h-(v-mn)/(mx-mn)*h;
hist.forEach((s,k)=>{const p=s.filter(q=>now-q.t<=SPAN);if(p.length<2)return;x.globalAlpha=.18;x.fillStyle=COL[k];x.beginPath();
p.forEach((q,i)=>i?x.lineTo(X(q.t),Y(q.hi)):x.moveTo(X(q.t),Y(q.hi)));for(let i=p.length-1;i>=0;i--)x.lineTo(X(p[i].t),Y(p[i].lo));x.fill();
x.globalAlpha=1;x.strokeStyle=COL[k];x.lineWidth=2;x.beginPath();p.forEach((q,i)=>i?x.lineTo(X(q.t),Y(q.avg)):x.moveTo(X(q.t),Y(q.avg)));x.stroke()});
x.fillStyle='#b1b1a8';x.font='11px Arial';x.fillText(mx.toFixed(0),4,12);x.fillText(mn.toFixed(0),4,h-4)}
function setUi(g){$('m').value=g.mode;fillCeil(g.mode,g.ceil);$('n').value=g.samples;$('w').value=g.window;$('f').value=g.median?1:0;$('a').value=g.alpha;$('b').value=g.band;$('ct').value=g.contact;showEma(g)}
function showEma(g){$('ema').textContent='EMA '+(g.ema?'ON':'OFF');$('ema').className='tg'+(g.ema?' on':'');$('ema').setAttribute('aria-checked',g.ema)}
async function post(path,q){try{const r=await fetch(path+'?'+q,{method:'POST'});if(!r.ok)throw new Error(await r.text());if(path=='/settings')hist.forEach(s=>s.length=0);pageEvent(path.slice(1)+' sent: '+q);return true}catch(e){pageEvent(path.slice(1)+' FAILED: '+q+' '+(e.message||''));return false}}
$('apply').onclick=async()=>{if(await post('/settings','mode='+$('m').value+'&ceil='+$('c').value+'&n='+$('n').value+'&window='+$('w').value+'&median='+$('f').value+'&band='+$('b').value+'&contact='+$('ct').value))init=false};
$('ema').onclick=()=>cur&&post('/settings','ema='+(cur.ema?0:1)+'&alpha='+$('a').value);
$('a').onchange=()=>cur&&cur.ema&&post('/settings','alpha='+$('a').value);
const XPIN=[13,14,15,12];
$('lk').onchange=async()=>{if(await post('/settings','lock='+$('lk').value))hist.forEach(s=>s.length=0)};
function showLock(g){const l=g.lock;if(document.activeElement!==$('lk'))$('lk').value=l;$('lkInfo').textContent=l==255?'':'expect pin 11 (A) = '+(l&1?'3.3 V':'0 V')+', pin 10 (B) = '+(l&2?'3.3 V':'0 V')+'; input '+(l+1)+' connector ↔ pin '+XPIN[l]+' (X'+l+')'}
$('base').onclick=()=>post('/baseline','action=capture');$('baseClr').onclick=()=>post('/baseline','action=clear');
function tagOf(d,c,i){if(!c.valid)return['NO READING','t-bad'];const b=d.ch[i].b;
if(b>0){const p=(c.v-b)/b*100;return p>=d.cfg.contact?['EARTH CONTACT','t-cy']:p>d.cfg.band?['COMMON SHIFT','t-amb']:p<-d.cfg.band?['BELOW BASE','t-mut']:['FREE','t-ok']}
if(d.cfg.mode==0){const x=c.v-3870;return x<-250?['BELOW BASE','t-cy']:x>250?['ABOVE BASE','t-amb']:['NEAR BASE','t-ok']}
return['NO BASELINE','t-mut']}
function handle(d){fw=d.fw;cur=d.cfg;cfgs[d.rev]=d.cfg;if(!init){setUi(d.cfg);init=true}else showEma(d.cfg);showLock(d.cfg);
$('selInfo').textContent=(d.sel_fault_a||d.sel_fault_b)?'Select-line read-back FAULT: A '+d.sel_fault_a+' · B '+d.sel_fault_b+' mismatches (a line is shorted)':'Select-line read-back OK (D2 and D3 read what is driven; opens are not detectable)';$('selInfo').className='s '+((d.sel_fault_a||d.sel_fault_b)?'t-bad':'t-ok');
if(prevUp!==null&&d.up<prevUp)pageEvent('device restarted (uptime went back)');
const dt=prevUp===null?0:d.up-prevUp;prevUp=d.up;
d.ev.forEach(e=>{if(e[0]>evLast){evs.push({src:'dev',ms:e[1],text:e[2]});evLast=e[0]}});if(d.ev.length)showEv();
const now=Date.now(),sms=now-t0,rise=d.cfg.mode==1,deltas=[];
d.ch.forEach((c,i)=>{const ok=c.af>0,sat=rise&&c.valid&&c.v>=d.cfg.ceil*d.mhz-0.5;
const paused=d.cfg.lock!=255&&d.cfg.lock!=i;$('v'+i).textContent=paused?'PAUSED':!c.valid?'—':sat?'SATURATED':c.v.toFixed(2);$('us'+i).textContent=!c.valid?'—':(c.v/d.mhz).toFixed(2);
$('bl'+i).textContent=c.b>0?c.b.toFixed(1):'—';$('pp'+i).textContent=c.valid?c.p2p:'—';
let dp=null;if(c.valid&&c.b>0){dp=(c.v-c.b)/c.b*100;$('d'+i).textContent=(dp>0?'+':'')+dp.toFixed(1)+'%';$('d'+i).className='dl '+(dp>=d.cfg.contact?'t-cy':Math.abs(dp)<d.cfg.band?'t-ok':'t-amb')}else{$('d'+i).textContent='—';$('d'+i).className='dl'}deltas.push(dp);
const tg=tagOf(d,c,i);$('tag'+i).textContent=tg[0];$('tag'+i).className='tag '+tg[1];
$('tl'+i).textContent=rise?'saturated':'timeouts';
const tp=c.as?c.at/c.as*100:0;$('to'+i).textContent=c.at+'/'+c.as+' ('+tp.toFixed(0)+'%)';$('to'+i).className=tp>=50?'t-bad':tp>0?'t-amb':'t-ok';
if(dt>0)$('hz'+i).textContent=(c.af*1000/dt).toFixed(0);
if(ok){hist[i].push({t:now,lo:c.mn,hi:c.mx,avg:c.avg});}while(hist[i].length&&now-hist[i][0].t>SPAN)hist[i].shift();
if(!full)rows.push([sms,d.up,i,MODES[d.cfg.mode],c.valid?c.v.toFixed(3):'',c.valid?c.f.toFixed(3):'',c.valid?1:0,c.b>0?c.b.toFixed(3):'',dp==null?'':dp.toFixed(2),tg[0],ok?c.mn.toFixed(3):'',ok?c.mx.toFixed(3):'',ok?c.avg.toFixed(3):'',c.af,c.as,c.at,c.p2p,d.rev,lat.toFixed(0)])});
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
else{$('indep').textContent='Capture a baseline, then touch one input to earth.';$('indep').className='indep'}
if(rows.length>=MAXROWS&&!full){full=true;pageEvent('log full ('+MAXROWS+' rows); download and clear')}
draw();upc++;if(now-upStamp>=1000){ups=upc*1000/(now-upStamp);upc=0;upStamp=now}
$('chartHint').textContent='Last 20 s in CPU cycles ('+d.mhz+' per µs): min–max band and mean per update.';
$('live').textContent='LIVE · '+MODES[d.cfg.mode].toUpperCase()+' · '+ups.toFixed(0)+' updates/s · '+lat.toFixed(0)+' ms · '+(d.sps/1000).toFixed(1)+'k samples/s · up '+(d.up/1000).toFixed(0)+' s · heap '+d.heap;
$('logInfo').textContent=rows.length.toLocaleString()+' rows · '+evs.length+' events · session '+(sms/60000).toFixed(1)+' min · '+fw}
async function tick(){const s=performance.now();try{const ac=new AbortController(),to=setTimeout(()=>ac.abort(),2000);
const r=await fetch('/data?ev='+evLast,{cache:'no-store',signal:ac.signal});const d=await r.json();clearTimeout(to);lat=performance.now()-s;
if(online!==true){online=true;$('conn').className='dot on';pageEvent('connected')}handle(d)}
catch(e){if(online!==false){online=false;$('conn').className='dot';$('live').textContent='OFFLINE · retrying';pageEvent('connection lost')}}
setTimeout(tick,Math.max(0,50-(performance.now()-s)))}
$('dl').onclick=()=>{const p=['# mux-test session log\n# firmware,'+fw+'\n# session_start,'+new Date(t0).toISOString()+'\n# downloaded,'+new Date().toISOString()+'\n'];
Object.keys(cfgs).forEach(k=>{const g=cfgs[k];p.push('# settings_rev,'+k+',lock='+(g.lock==255?'scan':'ch'+g.lock)+';mode='+MODES[g.mode]+';timeout_us='+g.ceil+',samples='+g.samples+',window_ms='+g.window+',filter='+(g.median?'median':'mean')+',ema='+(g.ema?'on':'off')+',alpha_pct='+g.alpha+',band_pct='+g.band+',contact_pct='+g.contact+'\n')});
evs.forEach(e=>p.push('# event,'+e.src+','+e.ms+','+e.text.replace(/[,\n]/g,';')+'\n'));
p.push('session_ms,device_ms,channel,mode,value,frame_value,valid,baseline,delta_pct,state,interval_min,interval_max,interval_mean,frames,samples,timeouts_or_saturated,p2p_last_frame,settings_rev,latency_ms\n');
for(let i=0;i<rows.length;i+=5000)p.push(rows.slice(i,i+5000).map(r=>r.join(',')).join('\n')+'\n');
const a=document.createElement('a');a.href=URL.createObjectURL(new Blob(p,{type:'text/csv'}));a.download='mux_session_'+new Date(t0).toISOString().replace(/[:.]/g,'-')+'.csv';a.click();setTimeout(()=>URL.revokeObjectURL(a.href),5000)};
$('clr').onclick=()=>{if(confirm('Clear the session log?')){rows=[];evs=[];full=false;t0=Date.now();pageEvent('log cleared');showEv()}};
pageEvent('session started');tick();
</script></body></html>
)rawliteral";

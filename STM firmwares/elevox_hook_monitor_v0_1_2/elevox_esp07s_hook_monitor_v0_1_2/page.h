// Generated from page.html by make_page_h.py. Edit page.html, then re-run the script.
#pragma once
#include <pgmspace.h>
static const char PAGE_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Elevox Hook Monitor</title>
<style>
:root{color-scheme:only light;--bg:#f4f5f7;--ln:#e3e6ea;--tx:#1d2330;--mu:#6b7380;--ac:#e8590c;--A:#e03131;--B:#1c7ed6}
*{box-sizing:border-box;margin:0}
body{font:14px/1.4 system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--tx)}
.w{max-width:560px;margin:auto;padding:16px}
header{display:flex;justify-content:space-between;align-items:center;margin-bottom:12px}
header b{font-size:17px}header b i{color:var(--ac);font-style:normal}
#st{font-size:12px;color:var(--mu);text-align:right}
nav{display:grid;grid-template-columns:repeat(4,1fr);background:#e9ebef;border-radius:10px;padding:3px;margin-bottom:12px}
nav a{text-align:center;padding:7px 0;border-radius:8px;color:var(--mu);cursor:pointer}
nav a.on{background:#fff;color:var(--tx);font-weight:600;box-shadow:0 1px 2px #0001}
.p{display:none}.p.on{display:block}
.c{background:#fff;border:1px solid var(--ln);border-radius:12px;padding:16px;margin-bottom:12px}
h2{font-size:11px;font-weight:600;letter-spacing:.06em;text-transform:uppercase;color:var(--mu);margin-bottom:12px;display:flex;justify-content:space-between;align-items:center}
.g{display:grid;gap:8px}.g2{grid-template-columns:1fr 1fr}.g3{grid-template-columns:repeat(3,1fr)}.g4{grid-template-columns:repeat(4,1fr)}
.v{text-align:center;border:1px solid var(--ln);border-radius:10px;padding:10px}
.v small{font-size:12px;font-weight:600}.v div{font:600 30px ui-monospace,Consolas,monospace}
button{font:inherit;height:36px;padding:0 12px;border:1px solid var(--ln);border-radius:8px;background:#fff;color:var(--tx);cursor:pointer}
button:disabled{opacity:.4;cursor:default}button.k{background:var(--tx);border-color:var(--tx);color:#fff}
button.on{background:var(--ac);border-color:var(--ac);color:#fff}
button.s{height:28px;padding:0 10px;font-size:12px}
input,select{font:inherit;color:var(--tx);height:36px;padding:0 10px;border:1px solid var(--ln);border-radius:8px;background:#fff;width:100%;min-width:0}option{background:#fff;color:var(--tx)}
canvas{width:100%;height:170px;display:block}
.seg{display:grid;grid-template-columns:44px repeat(5,1fr);gap:4px;align-items:center;margin-top:8px}
.seg button{height:32px;padding:0 2px;font-size:12px}
.m{font-size:12px;color:var(--mu);margin-top:10px}
.mono{font:12px ui-monospace,Consolas,monospace;word-break:break-all}
table{width:100%;border-collapse:collapse}td{padding:6px 4px;border-top:1px solid var(--ln)}
tr.sel td{background:#fff4e6}.nw td:first-child{cursor:pointer}
.rg td{padding:4px 2px}.rg th{font-size:11px;color:var(--mu);font-weight:600;text-align:left;padding:0 2px 4px}.rg input,.rg select{height:32px;padding:0 6px}.rr{display:grid;grid-template-columns:18px 76px 1fr 14px 1fr 1fr 14px 1fr;gap:4px;align-items:center;padding:4px;border-radius:8px;margin-bottom:4px}.rr input,.rr select{height:32px;padding:0 6px}.rr .to,.rr .h{font-size:12px;color:var(--mu);text-align:center}.rr .h{display:none}.rh{font-size:11px;font-weight:600;color:var(--mu);padding:0 4px}.rh span{grid-column:span 3}.rh i{font-style:normal}@media(max-width:480px){.rr{grid-template-columns:18px 1fr 14px 1fr}.rr select{grid-column:span 3}.rr .h{display:block}.rh{display:none}}
.sp{width:14px;height:14px;border:2px solid var(--ln);border-top-color:var(--ac);border-radius:50%;display:inline-block;vertical-align:-2px;animation:r .7s linear infinite}
@keyframes r{to{transform:rotate(1turn)}}
.sw{display:flex;align-items:center;justify-content:space-between}
.tg{width:44px;height:24px;border-radius:12px;background:#ccd1d8;position:relative;cursor:pointer;transition:.2s}
.tg:after{content:'';position:absolute;left:3px;top:3px;width:18px;height:18px;border-radius:50%;background:#fff;transition:.2s}
.tg.on{background:var(--ac)}.tg.on:after{left:23px}
.v .dw{display:none;grid-template-columns:repeat(5,1fr);gap:1px 2px;font:10px/1.3 ui-monospace,Consolas,monospace;color:var(--mu);margin-top:6px}.v .dw.on{display:grid}.dw b{font-weight:400;opacity:.7}
.spl canvas{height:170px}.spl.dbg canvas{height:280px}.spl small{font-size:11px;font-weight:600}
.bad{color:var(--A);font-weight:600}.ok{color:#2b8a3e;font-weight:600}
</style></head><body><div class="w">
<header><b><i>ELEVOX</i> Hook Monitor</b><div id="st"></div></header>
<nav><a class="on">Hooks</a><a>Connectivity</a><a>Alarm</a><a>Update</a></nav>

<div class="p on">
<div class="c g g2"><div class="sw m" style="grid-column:span 2;margin-top:0">Debug · per-circuit ticks<div class="tg" id="dg"></div></div>
<div class="v"><small style="color:var(--A)">HOOK A</small><div id="va" style="color:var(--A)">-</div><div class="dw" id="wa"></div></div>
<div class="v"><small style="color:var(--B)">HOOK B</small><div id="vb" style="color:var(--B)">-</div><div class="dw" id="wb"></div></div></div>
<div class="c"><h2>Live · 30 s<span><span id="rng"></span> <button class="s on" id="g0">Combined</button><button class="s" id="g1">Split</button></span></h2><canvas id="cv"></canvas>
<div class="g g2 spl" id="sp" style="display:none"><div><small style="color:var(--A)">HOOK A</small><canvas id="ca"></canvas></div><div><small style="color:var(--B)">HOOK B</small><canvas id="cb"></canvas></div></div></div>
<div class="c"><h2>Record<span id="rs"></span></h2>
<div class="g g3"><button class="k" id="b0">Start</button><button id="b1" disabled>Stop</button><button id="b2" disabled>Download</button></div>
<div id="la" class="seg"></div><div id="lb" class="seg"></div>
<div class="m mono" id="fn"></div></div>
</div>

<div class="p">
<div class="c"><h2>Wi-Fi<button class="s" id="sc">Scan</button></h2>
<div class="g g2"><input id="ss" placeholder="SSID"><input id="pw" type="password" placeholder="Password"></div>
<div class="g g3" style="margin-top:8px"><button class="k" id="w0">Connect</button><button id="w1">Set default</button><button id="w2">Delete</button></div>
<table class="nw" id="nl" style="margin-top:12px"></table>
<div class="m" id="wm"></div></div>
<div class="c"><h2>Radio</h2>
<div class="g g2"><select id="rch"><option value="0">Auto channel</option></select><div class="sw" style="padding:0 4px">802.11b (range)<div class="tg" id="rb"></div></div></div>
<div class="m" id="rm"></div></div>
<div class="c"><h2>/data output<span><button class="s" id="f0">+</button> <button class="s" id="f1">&minus;</button></span></h2>
<div class="sw"><span>Box ID</span><input id="bid" style="width:60%"></div>
<table id="fl" class="rg" style="margin-top:8px"></table>
<div class="m mono" id="dj"></div>
<div class="g g2" style="margin-top:12px"><button class="k" id="f2">Save</button><button id="f3">Default</button></div></div>
</div>

<div class="p">
<div class="c"><div class="sw"><b>Alarm</b><div class="tg" id="en"></div></div>
<div class="g g2" style="margin-top:12px"><select id="snd"><option value="0">Continuous</option><option value="1">Fast beep</option><option value="2">Slow beep</option><option value="3">Chirp</option></select><button id="tst">Test</button></div></div>
<div class="c"><h2>Ranges (pF)<span><button class="s" id="r0">+</button> <button class="s" id="r1">&minus;</button></span></h2>
<div id="rl"></div>
<div class="m">A row matches when both hooks are in range. Alarm rows win; outside every Safe row is an alarm.</div>
<div class="m" id="now"></div>
<button class="k" id="r2" style="width:100%;margin-top:12px">Save to box</button></div>
</div>

<div class="p">
<div class="c"><h2>STM32</h2>
<div class="g g3"><input type="file" id="uf" accept=".bin" style="grid-column:span 3;padding-top:6px"><button id="u0">Upload</button><button class="k" id="u1">Flash</button><button id="u2">Probe</button></div>
<button id="u3" style="width:100%;margin-top:8px">Restart STM32</button>
<div class="m" id="um">Hooks and alarm stop while flashing. SW5 must be ON.</div></div>
<div class="c"><h2>ESP-07S</h2>
<div class="g g2"><input type="file" id="ef" accept=".bin" style="padding-top:6px"><button class="k" id="e0">Update</button></div>
<div class="m" id="em"></div></div>
</div>
</div>
<script>
const $=i=>document.getElementById(i),J=u=>fetch(u).then(r=>r.ok?r.json():Promise.reject(r.status)),
P=(u,d)=>fetch(u,{method:'POST',body:d instanceof FormData?d:new URLSearchParams(d)}).then(r=>r.text()),
p2=n=>(n<10?'0':'')+n,f1=v=>v<0?'fault':(v/10).toFixed(1),tabs=document.querySelectorAll('nav a'),pg=document.querySelectorAll('.p');
let T=0;tabs.forEach((a,i)=>a.onclick=()=>{T=i;tabs.forEach((x,j)=>{x.className=j==i?'on':'';pg[j].className=j==i?'p on':'p'});[0,wLoad,cLoad,0][i]&&[0,wLoad,cLoad,0][i]()});

// ---- live values, graph, header
let q=0,A=[],B=[],S={},busy=0,GM=0,lastDg=0;const DA=[[],[],[],[],[]],DB=[[],[],[],[],[]];const C5=['3.3k','20k','100k','200k','680k'];const N=600,cv=$('cv'),cx=cv.getContext('2d');
function tick(){if(busy)return;busy=1;J('/s?q='+q).then(s=>{S=s;q=s.q;s.v.forEach(x=>{A.push(x[0]);B.push(x[1]);for(let i=0;i<5;i++){DA[i].push(x.length>11?x[2+i]:null);DB[i].push(x.length>11?x[7+i]:null)}if(rec)rows.push(x)});
 for(let i=0;i<5;i++){DA[i]=DA[i].slice(-N);DB[i]=DB[i].slice(-N)}if(s.dg&&!lastDg)gm(1);lastDg=s.dg;
 A=A.slice(-N);B=B.slice(-N);if(A.length){$('va').textContent=f1(A.at(-1));$('vb').textContent=f1(B.at(-1))}
 const w=s.v.filter(x=>x.length>11).at(-1);$('dg').className='tg'+(s.dg?' on':'');['wa','wb'].forEach((id,h)=>{$(id).className='dw'+(s.dg?' on':'');
 if(w)$(id).innerHTML=C5.map(c=>'<b>'+c+'</b>').join('')+w.slice(2+h*5,7+h*5).map(v=>'<span>'+v+'</span>').join('')});
 $('st').innerHTML=s.bp+'% · '+(s.ip?s.ss+' '+s.ip:'Hotspot only');if(rec)$('rs').innerHTML='<span class="bad">● '+rows.length+'</span>';
 $('now').innerHTML='Now: <span class="'+(s.al?'bad">ALARM':s.m=='MANUAL'?'bad">MANUAL':'ok">quiet')+'</span>'+(!s.lk?' · STM32 not responding':s.m=='SENSOR'?' · sensor fault':'')+(s.en?'':' · alarm off');
 if(T==0)redraw()}).catch(()=>$('st').textContent='No link').finally(()=>busy=0)}
setInterval(tick,250);
// ---- split view: one graph per hook; with debug on, 5 bands per hook (one per circuit, own scale)
function gm(m){GM=m;$('g0').className='s'+(m?'':' on');$('g1').className='s'+(m?' on':'');$('cv').style.display=m?'none':'';$('sp').style.display=m?'':'none';$('rng').style.display=m?'none':'';redraw()}
$('g0').onclick=()=>gm(0);$('g1').onclick=()=>gm(1);
function redraw(){if(!GM)return draw();const d=!!S.dg;$('sp').className='g g2 spl'+(d?' dbg':'');
 bands($('ca'),d?DA.map((s,i)=>[s,'#e03131',C5[i],0]):[[A,'#e03131','pF',1]]);bands($('cb'),d?DB.map((s,i)=>[s,'#1c7ed6',C5[i],0]):[[B,'#1c7ed6','pF',1]])}
function bands(c,L){const w=c.width=c.clientWidth*2,h=c.height=c.clientHeight*2,x=c.getContext('2d'),H=h/L.length;x.clearRect(0,0,w,h);x.font='18px system-ui';x.lineWidth=2.5;
 L.forEach(([s,col,lab,pf],k)=>{const t=k*H,v=s.filter(e=>e!=null&&e>=0);if(k){x.strokeStyle='#e3e6ea';x.beginPath();x.moveTo(0,t);x.lineTo(w,t);x.stroke()}if(!v.length)return;
  let lo=Math.min(...v),hi=Math.max(...v);const fl=pf?100:Math.max(8,hi*.025);if(hi-lo<fl){lo=(lo+hi-fl)/2;hi=lo+fl}const pd=(hi-lo)*.1;lo-=pd;hi+=pd;
  const cur=s[s.length-1];x.fillStyle='#6b7380';x.font='18px system-ui';x.fillText(lab,6,t+20);const lw=x.measureText(lab).width;x.fillStyle='#1d2330';x.font='600 20px ui-monospace,Consolas,monospace';x.fillText(cur==null?'-':pf?f1(cur):cur,lw+16,t+20);
  x.strokeStyle=col;x.beginPath();let m=0;s.forEach((e,i)=>{if(e==null||e<0){m=0;return}const X=w-(s.length-1-i)*w/(N-1),Y=t+H-4-(e-lo)/(hi-lo)*(H-30);m?x.lineTo(X,Y):x.moveTo(X,Y);m=1});x.stroke()})}
function draw(){const w=cv.width=cv.clientWidth*2,h=cv.height=cv.clientHeight*2,a=A.concat(B).filter(v=>v>=0);cx.clearRect(0,0,w,h);if(!a.length)return;
 let lo=Math.min(...a),hi=Math.max(...a);if(hi-lo<20){lo=(lo+hi)/2-10;hi=lo+20}$('rng').textContent=f1(lo)+' – '+f1(hi);
 cx.lineWidth=3;[[A,'#e03131'],[B,'#1c7ed6']].forEach(([s,c])=>{cx.strokeStyle=c;cx.beginPath();let m=0;
 s.forEach((v,i)=>{if(v<0){m=0;return}const x=w-(s.length-1-i)*w/(N-1),y=h-4-(v-lo)/(hi-lo)*(h-8);m?cx.lineTo(x,y):cx.moveTo(x,y);m=1});cx.stroke()})}

// ---- record
const L=[['free','Free'],['gnd-metal','Gnd metal'],['hand','Hand'],['body','Body'],['ng-metal','Non-gnd']],sel={a:'free',b:'free'};
let rec=0,rows=[],t0,file;
function seg(h){const d=$('l'+h);d.innerHTML='<b>'+h.toUpperCase()+'</b>';L.forEach(([v,t])=>{const b=document.createElement('button');b.textContent=t;
 b.onclick=()=>{if(!rec){sel[h]=v;segs()}};b.dataset.v=v;d.appendChild(b)})}
function fname(){const d=t0||new Date();return'A-'+sel.a+'_B-'+sel.b+'_'+d.getFullYear()+p2(d.getMonth()+1)+p2(d.getDate())+'-'+p2(d.getHours())+p2(d.getMinutes())+p2(d.getSeconds())+'.csv'}
function segs(){['a','b'].forEach(h=>$('l'+h).querySelectorAll('button').forEach(b=>{b.className=b.dataset.v==sel[h]?'on':'';b.disabled=rec&&!b.className}));$('fn').textContent=file?file.n:fname()}
seg('a');seg('b');segs();
$('b0').onclick=()=>{rows=[];file=0;t0=new Date();rec=1;$('b0').disabled=1;$('b1').disabled=0;$('b2').disabled=1;segs()};
$('b1').onclick=()=>{rec=0;const dc=rows.some(r=>r.length>11);file={n:fname(),c:'hook_a,hook_b'+(dc?',a_3k3,a_20k,a_100k,a_200k,a_680k,b_3k3,b_20k,b_100k,b_200k,b_680k':'')+'\n'+
 rows.map(r=>f1(r[0])+','+f1(r[1])+(dc?','+(r.length>11?r.slice(2,12).join(','):',,,,,,,,,'):'')).join('\n')+'\n'};t0=0;
 $('rs').textContent=rows.length+' rows';$('b0').disabled=0;$('b1').disabled=1;$('b2').disabled=0;segs()};
$('dg').onclick=()=>P('/debug',{en:$('dg').classList.contains('on')?0:1});
$('b2').onclick=()=>{const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([file.c],{type:'text/csv'}));a.download=file.n;a.click()};

// ---- wi-fi
let W={s:[]},sc=[];
function wLoad(){J('/wifi').then(w=>{W=w;wDraw()});oLoad()}
function wDraw(){const m={};sc.forEach(n=>m[n.s]={s:n.s,r:n.r,c:n.c});W.s.forEach(n=>{m[n.s]=Object.assign(m[n.s]||{s:n.s},{k:1,d:n.d})});
 $('nl').innerHTML=Object.values(m).sort((x,y)=>(y.r||-999)-(x.r||-999)).map(n=>'<tr class="'+(n.s==$('ss').value?'sel':'')+'"><td>'+n.s.replace(/</g,'&lt;')+(n.s==W.c?' ✓':'')+
 '</td><td>'+(n.r?n.r+' dBm':'')+(n.c?' · ch '+n.c:'')+'</td><td style="text-align:right">'+(n.d?'★':n.k?'saved':'')+'</td></tr>').join('');
 $('nl').querySelectorAll('tr').forEach(t=>t.onclick=()=>{$('ss').value=t.cells[0].textContent.replace(' ✓','');wDraw()});
 $('wm').textContent=W.c?'Connected to '+W.c+' · '+W.ip:'Not connected';
 $('rch').value=W.cm||0;$('rb').className='tg'+(W.b?' on':'');$('rm').textContent=W.c?'Following '+W.c+' on channel '+W.ch:'Hotspot on channel '+W.ch+(W.cm?'':' (auto)')}
function scan(){$('sc').innerHTML='<span class="sp"></span>';$('sc').disabled=1;J('/scan').then(r=>{if(r.busy)return setTimeout(scan,800);sc=r.n;wDraw();
 $('sc').textContent='Scan';$('sc').disabled=0}).catch(()=>{$('sc').textContent='Scan';$('sc').disabled=0})}
$('sc').onclick=scan;
const rad=()=>{$('rm').innerHTML='<span class="sp"></span>';P('/radio',{ch:$('rch').value,b:$('rb').classList.contains('on')?1:0}).then(t=>{$('rm').textContent=t;setTimeout(wLoad,4000)})};
for(let c=1;c<14;c++)$('rch').add(new Option('Channel '+c,c));$('rch').onchange=rad;$('rb').onclick=()=>{$('rb').classList.toggle('on');rad()};
['c','d','x'].forEach((a,i)=>$('w'+i).onclick=()=>{const s=$('ss').value.trim();if(!s)return;$('wm').innerHTML='<span class="sp"></span>';
 P('/wifi',{a,s,p:$('pw').value}).then(t=>{$('wm').textContent=t;$('pw').value='';setTimeout(wLoad,a=='c'?6000:300)})});

// ---- /data output
const SRC=[['id','Box ID'],['a','Hook A'],['b','Hook B'],['mode','Mode'],['alarm','Alarm'],['bp','Battery %'],['bv','Battery V'],['on','true'],['txt','Text']];
let F=[];
function oLoad(){J('/out').then(o=>{$('bid').value=o.id;F=o.f;oDraw()})}
function oDraw(){$('fl').innerHTML=F.map((f,i)=>'<tr><td><input type="checkbox" style="height:16px"></td><td><input value="'+f[0]+'" data-i="'+i+'" data-k="0"></td><td><select data-i="'+i+'" data-k="1">'+
 SRC.map(([v,t])=>'<option value="'+v+'"'+(v==f[1]?' selected':'')+'>'+t+'</option>').join('')+'</select></td><td>'+(f[1]=='txt'?'<input value="'+(f[2]||'')+'" data-i="'+i+'" data-k="2">':'')+'</td></tr>').join('');
 $('fl').querySelectorAll('[data-i]').forEach(e=>e.onchange=()=>{F[e.dataset.i][e.dataset.k]=e.value.replace(/[;:"\\]/g,'');oDraw()})}
setInterval(()=>{if(T==1)fetch('/data').then(r=>r.text()).then(t=>$('dj').textContent=t).catch(()=>{})},1000);
$('f0').onclick=()=>{if(F.length<12){F.push(['site','txt','']);oDraw()}};
$('f1').onclick=()=>{const c=$('fl').querySelectorAll('input[type=checkbox]');F=F.filter((f,i)=>!c[i].checked);oDraw()};
$('f2').onclick=()=>P('/out',{id:$('bid').value,f:F.map(f=>f.join(':')).join(';')}).then(t=>{$('dj').textContent=t;oLoad()});
$('f3').onclick=()=>P('/out',{reset:1}).then(oLoad);

// ---- alarm + ranges (values in pF, sent x10)
let R=[];
function cLoad(){J('/cfg').then(c=>{$('en').className='tg'+(c.en?' on':'');$('snd').value=c.snd;R=c.r.map(r=>[r[0],...r.slice(1).map(v=>v/10)]);rDraw()})}
const num=(i,k)=>'<input type="number" step="0.1" value="'+R[i][k]+'" data-i="'+i+'" data-k="'+k+'">';
function rDraw(){$('rl').innerHTML=R.length?'<div class="rr rh"><i></i><i>Type</i><span>Hook A</span><span>Hook B</span></div>'+R.map((r,i)=>'<div class="rr" style="background:'+(r[0]?'#fff0f0':'#f0faf2')+'"><input type="checkbox" style="height:16px"><select data-i="'+i+'" data-k="0"><option value="0">Safe</option><option value="1"'+(r[0]?' selected':'')+'>Alarm</option></select><b class="h">A</b>'+num(i,1)+'<span class="to">to</span>'+num(i,2)+'<b class="h">B</b>'+num(i,3)+'<span class="to">to</span>'+num(i,4)+'</div>').join(''):'<div class="m">No ranges</div>';
 $('rl').querySelectorAll('[data-i]').forEach(e=>e.onchange=()=>{R[e.dataset.i][e.dataset.k]=+e.value;rDraw()})}
const al=()=>P('/alarm',{en:$('en').className.includes('on')?1:0,snd:$('snd').value});
$('en').onclick=()=>{$('en').classList.toggle('on');al()};$('snd').onchange=al;$('tst').onclick=()=>P('/test',{snd:$('snd').value});
$('r0').onclick=()=>{if(R.length<8){R.push(R.length?[...R.at(-1)]:[0,350,450,380,460]);rDraw()}};
$('r1').onclick=()=>{const c=$('rl').querySelectorAll('input[type=checkbox]');R=R.filter((r,i)=>!c[i].checked);rDraw()};
$('r2').onclick=()=>{if(R.some(r=>r[1]>r[2]||r[3]>r[4]))return alert('A "from" value is above its "to" value');
 P('/ranges',{r:R.map(r=>[r[0],...r.slice(1).map(v=>Math.round(v*10))].join(',')).join(';')}).then(t=>{$('now').textContent=t;cLoad()})};

// ---- update
const um=t=>$('um').textContent=t;
function uPoll(){J('/stm').then(s=>{um(s.st+(s.p?' '+s.p+' %':'')+' · '+s.r);if(s.busy)setTimeout(uPoll,500)})}
$('u0').onclick=()=>{const f=$('uf').files[0];if(!f)return;const d=new FormData();d.append('bin',f);um('Uploading…');P('/stm/upload',d).then(um)};
[['u1','flash'],['u2','probe'],['u3','run']].forEach(([b,a])=>$(b).onclick=()=>P('/stm/'+a).then(t=>{um(t);setTimeout(uPoll,300)}));
$('e0').onclick=()=>{const f=$('ef').files[0];if(!f)return;const d=new FormData();d.append('firmware',f);$('em').innerHTML='<span class="sp"></span> Updating…';
 P('/update',d).then(t=>$('em').textContent=/success/i.test(t)?'Done. Restarting, reconnect in ~10 s.':'Failed: '+t.replace(/<[^>]*>/g,'').slice(0,80))};
</script></body></html>
)rawliteral";

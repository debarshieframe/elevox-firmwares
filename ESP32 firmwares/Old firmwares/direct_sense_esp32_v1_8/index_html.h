// Direct Sense bench page (v1.7). Served at / by direct_sense_esp32_v1_7.ino.
// Kept in a header so the Arduino prototype generator does not scan the JavaScript.
#pragma once
#include <pgmspace.h>
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<script>
(function(){var t=null;try{t=localStorage.getItem('ds-theme')}catch(e){}
if(t!=='light'&&t!=='dark')t=matchMedia('(prefers-color-scheme: dark)').matches?'dark':'light';
document.documentElement.setAttribute('data-theme',t)})();
</script>
<meta name="viewport" content="width=device-width,initial-scale=1"><meta name="color-scheme" content="light dark"><title>Elevox · Harness</title>
<style>
:root{
--navy:#0B1735;--navy-2:#16244A;--navy-3:#24345F;
--orange:#F4821F;--orange-hover:#E06F0D;--orange-text:#A9500A;
--page:#F4F6FA;--surface:#FFFFFF;--inset:#EEF1F6;--hover:#E6EAF2;
--border:#D5DBE5;--border-strong:#A9B3C4;
--text:#0B1735;--text-2:#44506B;--text-3:#66718A;
--on-navy:#FFFFFF;--on-navy-2:#B9C3D9;--on-orange:#0B1735;
--ok:#127A3E;--ok-bg:#E6F4EC;--ok-bd:#9ED2B2;
--warn:#8A5A00;--warn-bg:#FFF4D6;--warn-bd:#F2CE6B;
--bad:#B42318;--bad-bg:#FDECEA;--bad-bd:#F2A8A1;--bad-fill:#D92D20;
--info:#1D4ED8;--info-bg:#E8EEFD;--info-bd:#A9BEF5;
--neu:#44506B;--neu-bg:#EEF1F6;--neu-bd:#D5DBE5;
--ch0:#2456D6;--ch1:#C2185B;--ch2:#0F8B7A;--ch3:#7B3FC4;
--ch4:#B4540A;--ch5:#4F6A8F;--ch6:#8C7A00;--ch7:#D2452E;
--ax-x:#D2452E;--ax-y:#0F8B7A;--ax-z:#2456D6;--ax-mag:#0B1735;
--grid:#E3E7EE;--guide:#A9B3C4;
--sans:system-ui,-apple-system,"Segoe UI",Roboto,Arial,sans-serif;
--mono:ui-monospace,"SF Mono",Consolas,"Roboto Mono",monospace;
--s1:4px;--s2:8px;--s3:12px;--s4:16px;--s5:24px;--s6:32px;
--r-ctl:6px;--r-card:10px;--r-chip:4px;
--ctl-h:40px;--header-h:56px;--controls-w:360px;
--band-alpha:.15;
--hdr:var(--navy);--hdr-chip:var(--navy-3);--hdr-bd:var(--navy-3);--hdr-text:var(--on-navy);--hdr-text-2:var(--on-navy-2);
--hdr-ok:#9ED2B2;--hdr-warn:#F2CE6B;--sw-on:var(--navy);--sw-knob:#FFFFFF}
:root{color-scheme:light}
:root[data-theme="dark"]{
color-scheme:dark;
--hdr:#13161B;--hdr-chip:#1D2129;--hdr-bd:#2F3540;--hdr-text:#E8EAED;--hdr-text-2:#AEB4BE;
--orange-text:#F4821F;
--page:#0C0E12;--inset:#101318;--surface:#15181E;--hover:#1D2129;
--border:#2A2F39;--border-strong:#616A7A;
--text:#E8EAED;--text-2:#AEB4BE;--text-3:#8A919C;
--ok:#5CCB86;--ok-bg:#12261C;--ok-bd:#235238;
--warn:#E9C25A;--warn-bg:#272213;--warn-bd:#665318;
--bad:#FF8F85;--bad-bg:#2C1618;--bad-bd:#73302F;--bad-fill:#D92D20;
--info:#8DB2FF;--info-bg:#16203A;--info-bd:#2E4478;
--neu:#AEB4BE;--neu-bg:#1D2129;--neu-bd:#2F3540;
--ch0:#6F9BFF;--ch1:#F06DA2;--ch2:#3DC6B2;--ch3:#B38DFF;
--ch4:#F2A15E;--ch5:#A7B0BF;--ch6:#D8C24C;--ch7:#FF7B67;
--ax-x:#FF7B67;--ax-y:#3DC6B2;--ax-z:#6F9BFF;--ax-mag:#E8EAED;
--grid:#22262E;--guide:#4E5664;
--band-alpha:.22;
--hdr-ok:#5CCB86;--hdr-warn:#E9C25A;--sw-on:#AEB4BE;--sw-knob:#15181E}
@media (pointer:coarse){:root{--ctl-h:44px}}
*{box-sizing:border-box}
body{margin:0;background:var(--page);color:var(--text);font:14px/1.5 var(--sans)}
h2{margin:0;font-size:15px;line-height:22px;font-weight:600}
a{color:var(--info)}
b{font-weight:600}
.hdr{position:sticky;top:0;z-index:10;height:calc(var(--header-h) + 3px);display:flex;align-items:center;gap:var(--s3);padding:0 var(--s4);background:var(--hdr);color:var(--hdr-text);border-bottom:3px solid var(--orange)}
.brand{display:flex;align-items:center;gap:6px;font-size:16px;line-height:24px;white-space:nowrap}
.brand span{color:var(--hdr-text-2)}
.brand code{font:11px/1 var(--mono);background:var(--hdr-chip);color:var(--hdr-text);padding:4px 6px;border-radius:var(--r-chip)}
.mode{margin:0 auto;background:var(--hdr-chip);color:var(--hdr-text);padding:6px 10px;border-radius:var(--r-chip);font:600 11px/1 var(--sans);letter-spacing:.04em;white-space:nowrap}
.pill{display:inline-flex;align-items:center;gap:6px;height:28px;padding:0 10px;border:1px solid var(--hdr-bd);border-radius:var(--r-chip);font:12px/1 var(--sans);color:var(--hdr-text-2);white-space:nowrap;font-variant-numeric:tabular-nums}
.dot{width:8px;height:8px;border-radius:50%;background:var(--hdr-text-2);flex:none}
.pill.ok,.pill.on,.pill.re{color:var(--hdr-text)}
.pill.ok,.pill.on{border-color:var(--hdr-ok)}.pill.ok .dot,.pill.on .dot{background:var(--hdr-ok)}
.pill.re{border-color:var(--hdr-warn)}.pill.re .dot{background:var(--hdr-warn)}
.iconbtn{width:32px;height:32px;display:inline-flex;align-items:center;justify-content:center;flex:none;padding:0;border:1px solid var(--hdr-bd);border-radius:var(--r-chip);background:transparent;color:var(--hdr-text-2);cursor:pointer}
.iconbtn:hover{color:var(--hdr-text);border-color:var(--hdr-text-2)}
@media (pointer:coarse){.iconbtn{width:44px;height:44px}}
.pill.lo{background:var(--warn-bg);color:var(--warn);border-color:var(--warn-bd)}.pill.lo .dot{background:var(--warn)}
.pill.cr,.pill.off{background:var(--bad-fill);color:#fff;border-color:var(--bad-fill)}.pill.cr .dot,.pill.off .dot{background:#fff}
.banner{display:flex;align-items:center;gap:var(--s2);min-height:48px;padding:var(--s2) var(--s4);border-bottom:1px solid var(--border)}
.banner[hidden]{display:none}
.banner.alarm{background:var(--bad-fill);color:#fff;border-color:var(--bad-fill)}
.banner.bad{background:var(--bad-bg);color:var(--bad);border-color:var(--bad-bd)}
.banner.warn{background:var(--warn-bg);color:var(--warn);border-color:var(--warn-bd)}
.banner .btn{margin-left:auto;background:transparent;color:#fff;border-color:#fff}.banner .btn:hover{background:rgba(0,0,0,.18)}
.seg{display:none}
.wrap{max-width:1440px;margin:0 auto;padding:var(--s4);display:flex;flex-direction:column;gap:var(--s4)}
.bench{display:grid;grid-template-columns:minmax(0,1fr) var(--controls-w);gap:var(--s4);align-items:start}
.live{display:flex;flex-direction:column;gap:var(--s4);min-width:0}
.controls{position:sticky;top:calc(var(--header-h) + 3px + var(--s4));max-height:calc(100vh - var(--header-h) - 3px - 2*var(--s4));display:flex;flex-direction:column;background:var(--surface);border:1px solid var(--border);border-radius:var(--r-card);overflow:hidden}
.controls .scroll{overflow:auto;flex:1}
.card{background:var(--surface);border:1px solid var(--border);border-radius:var(--r-card);padding:var(--s4);min-width:0}
.row{display:flex;flex-wrap:wrap;align-items:center;gap:var(--s2)}.sp{flex:1}
.meta{font-size:12px;line-height:17px;color:var(--text-3)}.meta b{color:var(--text);font-family:var(--mono);font-variant-numeric:tabular-nums}
.ov{font:600 11px/16px var(--sans);letter-spacing:.06em;text-transform:uppercase;color:var(--text-2)}
.verdict{display:flex;align-items:center;gap:var(--s2);background:var(--surface);border:1px solid var(--border);border-radius:var(--r-card);padding:var(--s3) var(--s4);color:var(--text-2)}
.verdict::before{content:"";width:10px;height:10px;border-radius:50%;flex:none;background:var(--border-strong)}
.verdict.info{color:var(--info);border-color:var(--info-bd)}.verdict.info::before{background:var(--info)}
.verdict.warn{color:var(--warn);border-color:var(--warn-bd);background:var(--warn-bg)}.verdict.warn::before{background:var(--warn)}
.tiles{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:var(--s3)}
.tile{background:var(--surface);border:1px solid var(--border);border-radius:var(--r-card);padding:var(--s3) var(--s4);position:relative;overflow:hidden}
.tile::before,.axg>div::before{content:"";position:absolute;left:0;top:0;bottom:0;width:4px;background:var(--c)}
.th{display:flex;justify-content:space-between;align-items:center;gap:var(--s2)}
.val{font:600 30px/36px var(--mono);font-variant-numeric:tabular-nums;margin:var(--s2) 0 2px;overflow-wrap:anywhere}
.sub{display:flex;gap:var(--s3);font:12px/17px var(--mono);color:var(--text-3);font-variant-numeric:tabular-nums}
.sub .us{margin-left:auto}.dl{font-weight:600;color:var(--text-2)}.dl.info{color:var(--info)}.dl.warn{color:var(--warn)}.dl.bad{color:var(--bad)}
.tile hr{border:0;border-top:1px solid var(--border);margin:var(--s2) 0}
.kv{display:grid;grid-template-columns:auto 1fr auto 1fr;gap:2px var(--s3);margin:0;font:12px/17px var(--mono);color:var(--text-2);font-variant-numeric:tabular-nums;align-items:center}
.kv dt{color:var(--text-3);font-family:var(--sans)}.kv dd{margin:0;color:var(--text)}.kv .w{grid-column:span 3}
.chip{display:inline-flex;align-items:center;height:22px;padding:0 8px;border-radius:var(--r-chip);border:1px solid;font:600 11px/1 var(--sans);letter-spacing:.04em;text-transform:uppercase;white-space:nowrap}
.chip.neu{color:var(--neu);background:var(--neu-bg);border-color:var(--neu-bd)}
.chip.info{color:var(--info);background:var(--info-bg);border-color:var(--info-bd)}
.chip.warn{color:var(--warn);background:var(--warn-bg);border-color:var(--warn-bd)}
.chip.bad{color:var(--bad);background:var(--bad-bg);border-color:var(--bad-bd)}
.chip.ok{color:var(--ok);background:var(--ok-bg);border-color:var(--ok-bd)}
.chip.alarm{color:#fff;background:var(--bad-fill);border-color:var(--bad-fill)}
.chip.outline{background:transparent}
.chip.sm{height:18px;padding:0 6px;font-size:10px}
.chip.mst{height:auto;padding:2px 12px;font:600 22px/28px var(--mono);letter-spacing:0;text-transform:none;border-radius:var(--r-ctl)}
.stale .tile,.stale .axg>div{border-style:dashed;border-color:var(--neu-bd)}
.stale .val,.stale .axv,.stale .dl{color:var(--text-3)}
canvas{display:block;width:100%;height:200px;margin-top:var(--s2)}canvas.mc{height:160px}
.lg{display:flex;gap:var(--s3);flex-wrap:wrap;font-size:12px;color:var(--text-2);margin-top:var(--s2)}
.lg span::before{content:"";display:inline-block;width:12px;height:3px;margin-right:6px;vertical-align:middle;background:var(--c)}
#mbox.falling{border:2px solid var(--bad-fill)}
#mrate{margin-left:auto}
.axg{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:var(--s2);margin:var(--s3) 0 var(--s2)}
.axg>div{position:relative;overflow:hidden;background:var(--inset);border:1px solid var(--border);border-radius:var(--r-card);padding:var(--s2) var(--s3) var(--s2) var(--s4);min-width:0}
.axv{font:600 22px/28px var(--mono);font-variant-numeric:tabular-nums}.axv small{font:12px var(--sans);color:var(--text-3)}
.axb{position:relative;height:6px;background:var(--surface);border:1px solid var(--border);border-radius:3px;margin-top:4px;overflow:hidden}
.axb i{position:absolute;top:0;bottom:0;background:var(--c)}.axb::after{content:"";position:absolute;left:50%;top:0;bottom:0;width:1px;background:var(--guide)}.axb.z::after{display:none}
.mcharts{display:grid;grid-template-columns:1fr 1fr;gap:var(--s3);margin-top:var(--s2)}
.acc{border-bottom:1px solid var(--border)}
.acc>summary{display:flex;align-items:center;gap:var(--s2);min-height:calc(var(--ctl-h) + 8px);padding:var(--s2) var(--s4);cursor:pointer;list-style:none;font-size:15px;line-height:22px;font-weight:600}
.acc>summary::-webkit-details-marker,.info summary::-webkit-details-marker{display:none}
.acc>summary::before{content:"▸";width:12px;font-size:12px;color:var(--text-3)}.acc[open]>summary::before{content:"▾"}
.acc>summary:hover{background:var(--hover)}
.sum{margin-left:auto;max-width:65%;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font:400 12px/17px var(--mono);color:var(--text-3)}
.body{padding:var(--s1) var(--s4) var(--s4)}
.grid2{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:var(--s3)}.full{grid-column:1/-1}
.field{display:flex;flex-direction:column;gap:4px;min-width:0}
.field label{font-size:13px;line-height:18px;color:var(--text-2)}
select,input[type=text],input[type=password]{height:var(--ctl-h);padding:0 10px;font:14px var(--sans);color:var(--text);background:var(--surface);border:1px solid var(--border-strong);border-radius:var(--r-ctl);min-width:0}
select{width:100%}select:disabled{background:var(--inset);color:var(--text-3)}
select:focus-visible,input:focus-visible,button:focus-visible,a:focus-visible,summary:focus-visible{outline:2px solid var(--orange);outline-offset:1px}
.field.dirty select,.field.dirty input{border-color:var(--orange);box-shadow:inset 0 0 0 1px var(--orange)}
.field .reset-note{font-size:11px;line-height:16px;color:var(--warn)}
.sw{display:inline-flex;align-items:center;gap:var(--s2);height:var(--ctl-h);padding:0;border:0;background:none;font:14px var(--sans);color:var(--text);cursor:pointer}
.sw i{position:relative;width:36px;height:20px;border-radius:10px;background:var(--border-strong);flex:none}
.sw i::after{content:"";position:absolute;top:2px;left:2px;width:16px;height:16px;border-radius:50%;background:var(--sw-knob)}
.sw[aria-checked=true] i{background:var(--sw-on)}.sw[aria-checked=true] i::after{left:18px}
.field.dirty .sw i{box-shadow:0 0 0 2px var(--orange)}
.info{font-size:12px;color:var(--text-3);margin-top:var(--s2)}
.info summary{cursor:pointer;list-style:none;display:flex;gap:6px;align-items:flex-start;line-height:17px}
.info summary::before{content:"i";flex:none;width:16px;height:16px;border-radius:50%;border:1px solid var(--border-strong);font:600 10px/14px var(--sans);text-align:center;color:var(--text-2)}
.info[open] summary{color:var(--text-2)}
.info>div{padding:var(--s2) 0 0 22px;line-height:1.55}
.applybar{display:flex;align-items:center;gap:var(--s2);min-height:64px;padding:var(--s3) var(--s4);border-top:1px solid var(--border);background:var(--surface)}
.applybar .msg{flex:1;font-size:13px;color:var(--text-2)}.applybar .msg b{color:var(--warn)}
.applybar:not(.pending) .msg{color:var(--text-3)}
.applybar.err{background:var(--bad-bg)}.applybar.err .msg{color:var(--bad)}
.btn{display:inline-flex;align-items:center;height:var(--ctl-h);padding:0 14px;border-radius:var(--r-ctl);border:1px solid var(--border-strong);background:var(--surface);color:var(--text);font:600 14px var(--sans);cursor:pointer;text-decoration:none;white-space:nowrap}
.btn:hover{background:var(--hover)}
.btn.primary{background:var(--orange);border-color:var(--orange);color:var(--on-orange)}
.btn.primary:hover{background:var(--orange-hover);border-color:var(--orange-hover)}
.btn.ghost{border-color:transparent;background:transparent;color:var(--text-2)}
.btn.danger{color:var(--bad);border-color:var(--bad-bd)}
.btn:disabled{background:var(--inset);border-color:var(--border);color:var(--text-3);cursor:default}
.btn[hidden]{display:none}
.tabs{padding:0}
.tablist{display:flex;border-bottom:1px solid var(--border);overflow-x:auto}
.tablist button,.seg button{height:44px;padding:0 var(--s4);border:0;border-bottom:3px solid transparent;background:none;font:600 14px var(--sans);color:var(--text-2);cursor:pointer;white-space:nowrap}
.tablist button[aria-selected=true],.seg button[aria-selected=true]{color:var(--text);border-bottom-color:var(--orange)}
.tabp{padding:var(--s4)}.tabp[hidden]{display:none}
#ev{margin:var(--s3) 0 0;max-height:320px;overflow:auto;background:var(--inset);border-radius:var(--r-ctl);padding:var(--s3);font:12px/17px var(--mono);color:var(--text-2);white-space:pre-wrap}
#ev .bad{color:var(--bad)}#ev .warn{color:var(--warn)}
.nst,.metrics{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:var(--s2)}.metrics{grid-template-columns:repeat(4,minmax(0,1fr))}
.nst>div,.metrics>div{background:var(--inset);border:1px solid var(--border);border-radius:var(--r-ctl);padding:var(--s2) var(--s3);min-width:0}
.nst b,.metrics b{display:block;font:600 11px/16px var(--sans);letter-spacing:.06em;text-transform:uppercase;color:var(--text-3)}
.nst span{font:12px/17px var(--mono);overflow-wrap:anywhere}
.metrics span{font:600 22px/28px var(--mono);font-variant-numeric:tabular-nums}.metrics span.md{color:var(--warn)}.metrics span.hi{color:var(--bad)}
.metrics small{font-size:12px;color:var(--text-3)}
.dkv{display:grid;grid-template-columns:auto 1fr;gap:4px var(--s4);margin:var(--s4) 0;font:12px/17px var(--mono)}.dkv dt{font-family:var(--sans);color:var(--text-3)}.dkv dd{margin:0}
.wcv{border:1px solid var(--border);border-radius:var(--r-card);min-height:140px;max-height:280px;overflow:auto;margin-top:var(--s3)}
.wrow{display:flex;align-items:center;gap:var(--s2);padding:var(--s3);border-bottom:1px solid var(--border);cursor:pointer}
.wrow:hover{background:var(--hover)}.wrow.sel{background:var(--hover);box-shadow:inset 0 0 0 2px var(--orange)}
.wrow .nm{font-weight:600;overflow-wrap:anywhere}
.wempty{padding:48px var(--s3);text-align:center;font-size:12px;color:var(--text-3)}
.wadd{display:none;flex-wrap:wrap;gap:var(--s2);padding:var(--s3);border-bottom:1px solid var(--border);background:var(--inset)}.wadd.open{display:flex}.wadd input{flex:1 1 180px}
table{border-collapse:collapse;margin-top:var(--s3);font-size:13px}
th,td{padding:6px var(--s5) 6px 0;text-align:left;border-bottom:1px solid var(--border)}
th{font:600 11px/16px var(--sans);letter-spacing:.06em;text-transform:uppercase;color:var(--text-3)}td{font-family:var(--mono)}
@media (prefers-reduced-motion:reduce){*{transition:none!important;animation:none!important}}
@media (max-width:1099px){:root{--controls-w:300px}.brand span{display:none}.mcharts{grid-template-columns:1fr}.tile .kv{grid-template-columns:auto 1fr}.kv .w{grid-column:auto}}
@media (max-width:719px){
.mode,.brand span,.brand code,.pill .xs{display:none}#bat{margin-left:auto}.hdr{gap:var(--s2)}
.seg{display:flex;position:sticky;top:calc(var(--header-h) + 3px);z-index:9;background:var(--surface);border-bottom:1px solid var(--border);overflow-x:auto}.seg button{flex:1;padding:0 var(--s2);font-size:13px}
.wrap{padding:var(--s3)}.bench{grid-template-columns:1fr;gap:0}
body:not([data-seg=live]) #liveCol{display:none}
.controls{position:static;max-height:none;border:0;background:none;overflow:visible}
body:not([data-seg=ctl]) .controls .scroll{display:none}
body[data-seg=ctl] .controls .scroll{background:var(--surface);border:1px solid var(--border);border-radius:var(--r-card)}
.applybar{position:fixed;left:0;right:0;bottom:0;z-index:20}.applybar:not(.pending){display:none}
body.haspend .wrap{padding-bottom:88px}
body[data-seg=live] #tabs,body[data-seg=ctl] #tabs{display:none}
body[data-seg=log] .tablist,body[data-seg=net] .tablist{display:none}
body[data-seg=more] .tablist [data-tab=log],body[data-seg=more] .tablist [data-tab=net]{display:none}
.val{font-size:24px;line-height:30px}
.axg{grid-template-columns:repeat(2,minmax(0,1fr))}.nst,.metrics{grid-template-columns:repeat(2,minmax(0,1fr))}}
@media (max-width:359px){.tiles{grid-template-columns:1fr}}
</style></head><body data-seg="live">
<header class="hdr"><div class="brand"><b>Elevox</b><span>· Harness</span><code id="fwv">v1.8</code></div>
<span class="mode" id="modeChip">-</span>
<span class="pill na" id="bat" title="Battery voltage, GPIO34 through a 100k/100k divider"><i class="dot"></i><span id="batT">BAT -</span></span>
<span class="pill" id="connPill"><i class="dot" id="conn"></i><span id="live">Connecting…</span></span>
<button class="iconbtn" id="themeBtn" type="button" aria-label="Dark mode" aria-pressed="false"></button></header>
<div id="banner" class="banner" hidden><span id="bnT"></span><span id="bnA" aria-hidden="true"></span><button class="btn" id="bnClr" hidden>Clear fall alert</button></div>
<nav class="seg" id="seg" aria-label="Sections"><button data-seg="live" aria-selected="true">Live</button><button data-seg="ctl">Controls</button><button data-seg="log">Log</button><button data-seg="net">Network</button><button data-seg="more">More</button></nav>
<main class="wrap">
<div class="bench">
<section class="live" id="liveCol">
<div class="verdict" id="indep">Waiting for readings…</div>
<div class="tiles" id="cards"></div>
<div class="card"><div class="row"><h2>Buckles</h2><span class="sp"></span><span class="meta">Pull-up input. HIGH = open = alarm. A broken wire alarms.</span></div><div class="tiles" id="buckles" style="margin-top:12px"></div></div>
<div class="card"><div class="row"><h2>Alarm</h2><span class="chip mst neu" id="alarmChip">NONE</span><span class="sp"></span><button class="btn" id="trig" type="button">Trigger</button><button class="btn" id="buckleNow" type="button">Buckle alarm on</button></div>
<div class="meta" id="alarmNote">Experimental electrical classification. Not proof that a hook is fastened.</div></div>
<div class="card" id="chartCard"><div class="row"><h2>Lanyard</h2><span class="sp"></span><span class="meta" id="chartUnit">-</span></div>
<canvas id="ch" role="img" aria-label="Lanyard chart"></canvas><div class="lg" id="lg"></div>
<details class="info"><summary id="chartHint">Last 20 s, min to max band and mean per update.</summary><div>Each page update draws the lowest and highest frame value since the previous update as a band, and their mean as the line. RISE and FALL values are CPU cycles; PASSIVE values are the pin level, 0 or 1. The device keeps sampling between updates, so no frame is lost when polling is slow.</div></details></div>
<div class="card" id="mbox">
<div class="row"><h2>Motion</h2><span class="chip mst neu" id="mst">-</span><span class="meta">free fall <b id="mc0">0</b> · impact <b id="mc1">0</b> · fall <b id="mc2">0</b> · rapid <b id="mc3">0</b> · rash <b id="mc4">0</b></span><span class="meta" id="mrate">-</span><button class="btn" id="mclr">Clear fall alert</button></div>
<div class="meta" id="minfo"></div>
<div class="axg">
<div style="--c:var(--ax-x)"><span class="ov">X</span><div class="axv"><span id="ax">-</span> <small>g</small></div><div class="axb"><i id="axb"></i></div></div>
<div style="--c:var(--ax-y)"><span class="ov">Y</span><div class="axv"><span id="ay">-</span> <small>g</small></div><div class="axb"><i id="ayb"></i></div></div>
<div style="--c:var(--ax-z)"><span class="ov">Z</span><div class="axv"><span id="az">-</span> <small>g</small></div><div class="axb"><i id="azb"></i></div></div>
<div style="--c:var(--ax-mag)"><span class="ov">|a| total</span><div class="axv"><span id="mmag">-</span> <small>g</small></div><div class="axb z"><i id="amb"></i></div></div></div>
<div class="meta">tilt pitch <b id="mpit">-</b>° · roll <b id="mrol">-</b>° · |a| min <b id="mmn">-</b> max <b id="mmx">-</b> g · movement <b id="mrms">-</b> g rms · change max <b id="mjk">-</b> g/s</div>
<div class="mcharts"><div><canvas id="mxc" class="mc" role="img" aria-label="X, Y and Z acceleration chart"></canvas><div class="lg"><span style="--c:var(--ax-x)">X</span><span style="--c:var(--ax-y)">Y</span><span style="--c:var(--ax-z)">Z</span></div></div>
<div><canvas id="mch" class="mc" role="img" aria-label="Total acceleration chart"></canvas><div class="lg"><span style="--c:var(--ax-mag)">|a| min to max</span><span style="--c:var(--ch3)">movement rms</span></div></div></div>
<details class="info"><summary>VCC 3V3, GND, SDA GPIO21, SCL GPIO22, AD0 GND.</summary><div>MPU6050 VCC to 3V3, GND to GND, SDA to GPIO21, SCL to GPIO22, AD0 to GND. INT, XDA and XCL not connected. The sensor is read at the motion rate whatever the orientation; at rest |a| reads 1.00 g. Lying flat and still, Z reads about +1 g and X, Y about 0. Axis bars span −2 g to +2 g (total: 0 to 4 g). The left chart shows X, Y and Z at each page update. The right chart shows the |a| min to max band and the movement rms, with dashed lines at 1 g, the free-fall limit and the impact limit.</div></details>
</div>
</section>
<aside class="controls" id="ctlCol"><div class="scroll">
<details class="acc" open id="accMeas"><summary>Measurement<span class="sum" id="sMeas">-</span></summary><div class="body grid2">
<div class="field full"><label for="m">Mode</label><select id="m"><option value="1">low-batch · guard LOW</option><option value="0">v6-high · guard HIGH</option><option value="2">low-alternating · guard LOW</option><option value="3">touch · pins not driven</option></select><span class="reset-note">Resets baseline</span>
<details class="info"><summary id="mhS">-</summary><div id="mhB"></div></details></div>
<div class="field"><label for="c">Timeout (µs)</label><select id="c"></select><span class="reset-note">Resets baseline</span></div>
<div class="field"><label for="n">Samples per frame</label><select id="n"><option>8</option><option>16</option><option>24</option><option>32</option><option>64</option></select><span class="reset-note">Resets baseline</span></div>
<div class="field"><label for="f">Filter</label><select id="f"><option value="1">median</option><option value="0">mean</option></select><span class="reset-note">Resets baseline</span></div>
<div class="field"><label for="b">Free band ± (%)</label><select id="b"><option>1</option><option>2</option><option>3</option><option>5</option><option>10</option><option>20</option></select></div>
<div class="field full"><label for="ct">Contact at Δ ≥ (%)</label><select id="ct"><option>2</option><option>3</option><option>5</option><option>8</option><option>10</option><option>15</option><option>20</option><option>30</option><option>50</option><option>100</option></select><span class="meta">Display only. The hook-case label is separate, and neither is proof of fastening.</span></div>
<div class="field"><label for="ema">EMA filter</label><button class="sw" id="ema" type="button" role="switch" aria-checked="false"><i></i><span id="emaT">Off</span></button></div>
<div class="field"><label for="a">EMA new-frame weight (%)</label><select id="a"><option>50</option><option>20</option><option>10</option><option>5</option></select></div>
<div class="full">
<details class="info"><summary>A sample that hits the timeout is counted at ceiling and shown at the timeout value.</summary><div>A sample that stops at the timeout is counted as "at ceiling" and entered at the timeout value (RISE and FALL only). Changing mode, timeout, samples, lanyard rate or filter clears the baseline. Settings reset on reboot; saved Wi-Fi networks do not.</div></details>
<details class="info"><summary>On USB or mains, board GND is earthed: a hook on earth reads at the timeout.</summary><div>From a PC or mains charger, board GND is usually earthed, so a hook on earth is a direct return path and the reading goes to the timeout. On a battery or power bank a hook on earth only adds capacitance.</div></details></div>
</div></details>
<details class="acc" id="accRates"><summary>Data rates<span class="sum" id="sRates">-</span></summary><div class="body grid2">
<div class="field"><label for="rs">Lanyard rate (/s per input)</label><select id="rs"><option>200</option><option>400</option><option>800</option><option>1600</option></select><span class="reset-note">Resets baseline</span></div>
<div class="field"><label for="ri">Motion rate (/s)</label><select id="ri"><option>50</option><option>100</option><option>200</option></select></div>
<div class="field full"><label for="rp">Page polling</label><select id="rp"><option value="50">20 per s</option><option value="100">10 per s</option><option value="200">5 per s</option><option value="500">2 per s</option><option value="1000">1 per s</option><option value="2000">every 2 s</option></select></div>
<div class="full meta" id="rinfo">-</div>
<div class="full"><details class="info"><summary>Frame time = samples ÷ rate. Keep it a multiple of 20 ms so mains hum averages out.</summary><div>Lanyard rate sets how often each input is measured. Lower means less CPU and a slower response: a frame takes samples per frame ÷ rate (16 at 400/s = 40 ms). Keep the frame a multiple of 20 ms so 50 Hz mains hum averages out. 25, 50 and 100/s are not offered: they put every sample at the same one or two points of the mains cycle, and the hum then shows as a slow swing (seen at 50/s on 13 Oct). Changing it clears the baseline. Motion rates below 200/s narrow the accelerometer low-pass (100/s: 44 Hz, 50/s: 21 Hz), so short impact peaks read lower; retune the impact limit if you lower it. Page polling only changes how often this page asks for data. The device keeps sampling at the set rates and the page receives every frame's min, max and mean in between; slower polling means less Wi-Fi and JSON work.</div></details></div>
</div></details>
<details class="acc" id="accBase"><summary>Baseline<span class="sum" id="sBase">not captured</span></summary><div class="body">
<div class="row"><button class="btn" id="base">Capture baseline</button><button class="btn" id="baseClr">Clear baseline</button></div>
<details class="info"><summary>Capture with both hooks free. Each input stores its own reading.</summary><div>Capture with both hooks free, or at the levels you want as reference. Each input stores its own reading. The Δ tag is a display only. The hook-case label above is the classifier, and neither is proof that a hook is fastened. These buttons act at once; they are not queued in the apply bar.</div></details></div></details>
<details class="acc" id="accMotion"><summary>Motion limits<span class="sum" id="sMot">-</span></summary><div class="body grid2">
<div class="field"><label for="mff">Free fall below (g)</label><select id="mff"><option value="300">0.30</option><option value="400">0.40</option><option value="500">0.50</option><option value="600">0.60</option></select></div>
<div class="field"><label for="mffms">for (ms)</label><select id="mffms"><option>100</option><option>200</option><option>300</option><option>400</option><option>500</option></select></div>
<div class="field"><label for="mimp">Impact above (g)</label><select id="mimp"><option value="20">2.0</option><option value="25">2.5</option><option value="30">3.0</option><option value="40">4.0</option><option value="60">6.0</option><option value="80">8.0</option></select></div>
<div class="field"><label for="mjkt">Rapid change above (g/s)</label><select id="mjkt"><option>20</option><option>30</option><option>50</option><option>80</option><option>120</option><option>200</option></select></div>
<div class="field"><label for="mrash">Rash above (g rms)</label><select id="mrash"><option value="30">0.30</option><option value="40">0.40</option><option value="50">0.50</option><option value="60">0.60</option><option value="80">0.80</option><option value="100">1.00</option></select></div>
<div class="field"><label for="mrashms">for</label><select id="mrashms"><option value="1000">1 s</option><option value="2000">2 s</option><option value="3000">3 s</option><option value="5000">5 s</option></select></div>
<div class="full"><details class="info"><summary>Starting points, not validated against real falls. Tune from recordings.</summary><div>FREE FALL: |a| stays below the limit for the set time. IMPACT: |a| goes above the limit. FALL: an impact within 1.5 s after a free fall, or a free fall lasting twice the set time on its own. A FALL stays on until it is cleared, also across page reloads. A fall is shown and logged. It does not sound the buzzer. RAPID CHANGE: the acceleration changes faster than the limit. RASH MOVEMENT: the movement (gravity removed) stays above the limit for the set time.</div></details></div>
</div></details>
<details class="acc" id="accAlarm"><summary>Alarm<span class="sum" id="sAlarm">-</span></summary><div class="body grid2">
<div class="field"><label for="buzz">Buzzer</label><button class="sw" id="buzz" type="button" role="switch" aria-checked="true"><i></i><span id="buzzT">On</span></button></div>
<div class="field"><label for="vol">Volume (%)</label><select id="vol"><option>0</option><option>25</option><option>50</option><option>75</option><option>100</option></select></div>
<div class="field"><label for="pb">Buckle pattern</label><select id="pb"><option value="0">Continuous</option><option value="1">Double</option><option value="2">Long</option><option value="3">Chirp</option><option value="4">Triple</option><option value="5">Slow</option><option value="6">SOS</option><option value="7">Urgent</option></select></div>
<div class="field"><label for="ph">Hook pattern</label><select id="ph"><option value="0">Continuous</option><option value="1">Double</option><option value="2">Long</option><option value="3">Chirp</option><option value="4">Triple</option><option value="5">Slow</option><option value="6">SOS</option><option value="7">Urgent</option></select></div>
<div class="field"><label for="pm">Manual pattern</label><select id="pm"><option value="0">Continuous</option><option value="1">Double</option><option value="2">Long</option><option value="3">Chirp</option><option value="4">Triple</option><option value="5">Slow</option><option value="6">SOS</option><option value="7">Urgent</option></select></div>
<div class="full"><details class="info"><summary>Buckle alarm is forced on at every boot.</summary><div>Priority is buckle, then sensor fault, then hook range, then the manual trigger. No reading, a stale frame, a lost motion sensor or an invalid pin map is a sensor alarm. The live Buckle alarm button applies immediately.</div></details></div>
</div></details>
<details class="acc" id="accRanges"><summary>Hook ranges<span class="sum" id="sRanges">-</span></summary><div class="body grid2">
<div class="field"><label for="a0min">Hook A low min</label><input id="a0min" type="number" min="0" max="1000000"></div>
<div class="field"><label for="a0max">Hook A low max</label><input id="a0max" type="number" min="0" max="1000000"></div>
<div class="field"><label for="a1min">Hook A high min</label><input id="a1min" type="number" min="0" max="1000000"></div>
<div class="field"><label for="a1max">Hook A high max</label><input id="a1max" type="number" min="0" max="1000000"></div>
<div class="field"><label for="b0min">Hook B low min</label><input id="b0min" type="number" min="0" max="1000000"></div>
<div class="field"><label for="b0max">Hook B low max</label><input id="b0max" type="number" min="0" max="1000000"></div>
<div class="field"><label for="b1min">Hook B high min</label><input id="b1min" type="number" min="0" max="1000000"></div>
<div class="field"><label for="b1max">Hook B high max</label><input id="b1max" type="number" min="0" max="1000000"></div>
<div class="full"><details class="info"><summary>Unvalidated on ESP32. Recapture from a CSV.</summary><div>Both hooks inside either band raises the hook alarm on the next frame. It clears only after 7 clean frames. Defaults are the ESP8266 numbers times 3. The top bound stays at 1,000,000.</div></details></div>
</div></details>
<details class="acc" id="accCase"><summary>Classifier<span class="sum" id="sCase">-</span></summary><div class="body grid2">
<div class="field"><label for="predict">Prediction</label><button class="sw" id="predict" type="button" role="switch" aria-checked="true"><i></i><span id="predictT">On</span></button></div>
<div class="field"><label for="msh">Strong link below</label><input id="msh" type="number" min="1" max="36000"></div>
<div class="field"><label for="mbr">Weak link below</label><input id="mbr" type="number" min="1" max="36000"></div>
<div class="field"><label for="baseA">Predict base A</label><input id="baseA" type="number" min="1" max="1000000"></div>
<div class="field"><label for="baseB">Predict base B</label><input id="baseB" type="number" min="1" max="1000000"></div>
<div class="field"><label for="hd">Hook delta</label><input id="hd" type="number" min="20" max="100000"></div>
<div class="field"><label for="gain">Gain</label><select id="gain"><option>1</option><option>2</option><option>4</option><option>8</option></select></div>
<div class="field"><label for="lshort">Shared metal below</label><input id="lshort" type="number" min="1" max="100000"></div>
<div class="field"><label for="lmetal">Metal from</label><input id="lmetal" type="number" min="1" max="1000000"></div>
<div class="field"><label for="lmixed">Mixed from</label><input id="lmixed" type="number" min="1" max="1000000"></div>
<div class="field"><label for="lbridge">Bridge from</label><input id="lbridge" type="number" min="1" max="1000000"></div>
<div class="field"><label for="lheld">Both held from</label><input id="lheld" type="number" min="0" max="1000000"></div>
<div class="field"><label for="lmdiff">Metal difference</label><input id="lmdiff" type="number" min="1" max="100000"></div>
<div class="field"><label for="lhanda">Hand A difference</label><input id="lhanda" type="number" min="1" max="100000"></div>
<div class="field"><label for="lhandb">Hand B difference</label><input id="lhandb" type="number" max="-1"></div>
<div class="field"><label for="lbody">Body drop</label><input id="lbody" type="number" min="1" max="100000"></div>
<div class="full"><button class="btn" id="relearn" type="button">Relearn free baseline</button></div>
<div class="full"><details class="info"><summary>Unvalidated on ESP32. Not proof of fastening.</summary><div>The classifier runs in low-batch only. An unsafe label shows after 3 frames. An anchored metal label needs 10 frames and 2 seconds. Invalid or stale readings show a sensor fault, never FREE.</div></details></div>
</div></details>
<details class="acc" id="accCal"><summary>Calibration<span class="sum" id="sCal">-</span></summary><div class="body">
<div class="field"><label for="calMode">Reference</label><select id="calMode"><option value="1">Hand</option><option value="2">Metal</option></select></div>
<div class="row" style="margin-top:8px"><button class="btn" id="cal1" type="button">1 Free</button><button class="btn" id="cal2" type="button">2 Hook A</button><button class="btn" id="cal3" type="button">3 Hook B</button><button class="btn ghost" id="calX" type="button">Cancel</button><button class="btn danger" id="calC" type="button">Clear</button></div>
<div class="meta" id="calStat" style="margin-top:8px">Idle. These buttons start a step immediately.</div>
</div></details>
</div>
<div class="applybar" id="ab"><span class="msg" id="abMsg">All settings applied</span><button class="btn ghost" id="abDiscard" hidden>Discard</button><button class="btn primary" id="abApply" hidden>Apply</button></div>
</aside>
</div>
<section class="card tabs" id="tabs">
<div class="tablist" role="tablist"><button role="tab" data-tab="log" aria-selected="true">Session log</button><button role="tab" data-tab="net" aria-selected="false">Network</button><button role="tab" data-tab="wire" aria-selected="false">Wiring</button><button role="tab" data-tab="dev" aria-selected="false">Device</button></div>
<div class="tabp" role="tabpanel" id="tabLog"><div class="row"><span class="meta" id="logInfo">-</span><span class="sp"></span><button class="btn" id="dl">Download CSV</button><button class="btn danger" id="clr">Clear log</button></div>
<pre id="ev"></pre><details class="info"><summary>Keep one tab open. Reloading starts a new session.</summary><div>Records every update for all channels plus device and page events since this page opened. The CSV holds every row; the box above shows the last 60 events.</div></details></div>
<div class="tabp" role="tabpanel" id="tabNet" hidden>
<div class="nst"><div><b>Hotspot</b><span id="nAp">-</span></div><div><b>Wi-Fi</b><span id="nSta">-</span></div><div><b>Local name (mDNS)</b><span id="nHost">-</span></div></div>
<div class="row" style="margin-top:12px"><button class="btn" id="wadd">Add network</button><button class="btn" id="wconn" disabled>Connect</button><button class="btn" id="wdef" disabled>Set as default</button><button class="btn danger" id="wdel" disabled>Delete</button><span class="sp"></span><span class="meta" id="wcount">-</span></div>
<div class="wcv"><div class="wadd" id="wform"><input id="wssid" type="text" maxlength="32" placeholder="SSID (network name)" autocomplete="off" spellcheck="false" aria-label="SSID"><input id="wpass" type="password" maxlength="64" placeholder="Password (blank for open)" autocomplete="new-password" aria-label="Password"><button class="btn" id="wsave">Save</button><button class="btn ghost" id="wcancel">Cancel</button></div>
<div id="wlist"><div class="wempty">No saved networks yet. Use Add network.</div></div></div>
<div class="field" style="max-width:360px;margin-top:12px"><label for="apKeep">Hotspot settings</label><select id="apKeep"><option value="0">Turn off when connected to Wi-Fi</option><option value="1">Keep it on always</option></select></div>
<details class="info"><summary>Default network is joined on boot and retried every 30 s.</summary><div>Click a network to select it. Set as default makes the ESP join it on every boot and retry every 30 s if it drops. Saving an SSID that is already in the list updates its password. Up to 5 networks. The page is served on the hotspot and on the ESP's Wi-Fi address, so any device on that network can open it. The local name works on Windows, macOS and iOS; on Android use the IP address. If the hotspot is set to turn off and the Wi-Fi is lost, the hotspot comes back on by itself. The hotspot setting applies as soon as you change it.</div></details><p class="meta" style="margin-top:10px"><a href="/report">Report to the Elevox server</a>: lets the Elevox website's Scan Wi-Fi find this box without typing its IP.</p></div>
<div class="tabp" role="tabpanel" id="tabWire" hidden><div class="row"><button class="btn" id="chk">Run wiring check</button><span class="meta">Results appear in the session log. Run it with both hooks free.</span></div>
<table id="pins"></table>
<details class="info"><summary>Each hook: 100 kΩ bleed from the pin to board GND. No pull-up.</summary><div>The pin is charged HIGH and the time to fall through the 100 kΩ bleed is the reading. The other hook is held as a guard. Three buckle inputs use a pull-up; HIGH means open. GPIO 34-39 have no internal pull-up, so a buckle on one of those pins needs an external resistor to 3V3. This check is an electrical reading, not a fastening test.</div></details></div>
<div class="tabp" role="tabpanel" id="tabDev" hidden><div class="metrics" id="sys"></div><dl class="dkv" id="devInfo"></dl>
<div class="row" style="margin:12px 0"><input id="devName" type="text" maxlength="32" placeholder="Device name" aria-label="Device name"><button class="btn" id="devSave" type="button">Save name</button></div>
<div class="row"><button class="btn" id="bench">Run timing test</button><a class="btn" href="/update">Firmware update</a><span class="meta">Timing reports JSON cost in the session log. Upload a compiled .bin, or use the Arduino IDE network port (Arduino OTA).</span></div></div>
</section>
</main>
<script>
const $=id=>document.getElementById(id),FONT='11px '+getComputedStyle(document.documentElement).getPropertyValue('--sans').trim();
// Canvases do not follow CSS, so chart colours are cached here and re-read on every theme change.
let P={};
function readPalette(){const s=getComputedStyle(document.documentElement),v=n=>s.getPropertyValue(n).trim();
P={ch:[0,1,2,3,4,5,6,7].map(i=>v('--ch'+i)),ax:[v('--ax-x'),v('--ax-y'),v('--ax-z')],axMag:v('--ax-mag'),rms:v('--ch3'),
grid:v('--grid'),guide:v('--guide'),text3:v('--text-3'),surface:v('--surface'),bandAlpha:parseFloat(v('--band-alpha'))||.15}}
readPalette();
const SPAN=20000,STAB=2000,MAXROWS=1000000;
const MSN=['NO SENSOR','STILL','ACTIVE','RAPID CHANGE','RASH MOVEMENT','IMPACT','FREE FALL','FALL DETECTED'],MCL=['bad','neu','neu','warn','warn','warn','bad','alarm'];
const CEILS={0:[500,1000,2000,4000],1:[500,1000,2000,4000],2:[500,1000,2000,4000],3:[2000]},CDEF={0:2000,1:2000,2:2000,3:2000},MODES=['v6-high','low-batch','low-alternating','touch'],MNAME=['v6-high','low-batch','low-alternating','touch'];
const IDR=['4.7 kΩ','10 kΩ','22 kΩ','47 kΩ'];
const HELP={1:['Charge HIGH, time the fall through the 100 kΩ bleed. Guard on the other hook is LOW.','low-batch measures all of hook A, then all of hook B. There is no pull-up on this board. A sample that reaches the timeout is invalid. These cycle defaults were scaled from an 80 MHz ESP8266 and are not validated on the ESP32.'],
0:['Same discharge measurement. The idle hook is driven HIGH.','v6-high holds the other hook HIGH while one is timed. Recapture the baseline before trusting a limit.'],
2:['Same discharge measurement, alternating A and B. Guard is LOW.','low-alternating takes one sample from each hook in turn, then the A-B link. Recapture the baseline before trusting a limit.'],
3:['Capacitive touch read. Neither pin is charged or discharged.','touch reads GPIO 12 and GPIO 14 with the ESP32 touch sensor. A lower count means a hand is nearer. Capture a baseline with both hooks free. This is not the discharge classifier and it does not prove fastening.']};
const esc=s=>String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
let CH=[],PINS=[],hist=[],lastContact=[],mhist=[],mrow=null,mlast=null,cur=null,lastD=null,pollMs=200,rangeRev=1;const snap=[],mcfgs={},CID=Math.random().toString(36).slice(2,10);
let evLast=0,rows=[],evs=[],cfgs={},fw='-',t0=Date.now(),lat=0,ups=0,upc=0,upStamp=Date.now(),prevUp=null,online=null,full=false,lastRev=0,fails=0,lostAt=0,slow=0,batV='',wifiSel='',baseKey=null,ariaAt=0,curTab='log';
function snapMed(a){const b=[...a].sort((x,y)=>x-y),m=b.length>>1;return b.length&1?b[m]:(b[m-1]+b[m])/2}
function fmtR(r){return r>=1000?(r/1000).toFixed(r>=100000?0:1)+' kΩ':r.toFixed(0)+' Ω'}
function retOhm(d,c){return c.v/d.mhz*1e-6/(d.cfg.cpf*1e-12*d.cfg.fk/100)}
const chip=(el,t,c)=>{el.textContent=t;el.className='chip '+c};
function build(n,pins){CH=[...Array(n).keys()];PINS=pins;hist=CH.map(()=>[]);lastContact=CH.map(()=>-1e12);snap.length=0;
const HNAME=['Hook A','Hook B'];
$('cards').innerHTML=CH.map(i=>`<div class="tile" style="--c:var(--ch${i})"><div class="th"><span class="ov">${HNAME[i]||('CH'+i)} · GPIO${pins[i]}</span><span class="chip neu" id="tag${i}">-</span></div>
<div class="val" id="v${i}">-</div><div class="sub"><span id="dlb${i}">Δ</span><span class="dl" id="d${i}">-</span><span class="us" id="us${i}">-</span></div><hr>
<dl class="kv"><dt>baseline</dt><dd id="bl${i}">-</dd><dt>p2p</dt><dd id="pp${i}">-</dd><dt>stability</dt><dd class="w" id="st${i}">-</dd><dt>at ceiling</dt><dd id="to${i}">-</dd><dt>frames/s</dt><dd id="hz${i}">-</dd></dl></div>`).join('');
$('lg').innerHTML=CH.map(i=>`<span style="--c:var(--ch${i})">${HNAME[i]||('CH'+i)}</span>`).join('');
$('pins').innerHTML='<tr><th>Input</th><th>GPIO</th></tr>'+CH.map(i=>'<tr><td>'+(HNAME[i]||('CH'+i))+'</td><td>'+pins[i]+'</td></tr>').join('');
$('buckles').innerHTML=[0,1,2].map(i=>`<div class="tile"><div class="th"><span class="ov">Buckle ${i+1}</span><span class="chip neu" id="bk${i}">-</span></div><div class="val" id="bkv${i}">-</div></div>`).join('')}
function evCls(t){return /FALL DETECTED|BATTERY CRITICAL|\blost\b/.test(t)?'bad':/IMPACT|RAPID|RASH|\blow\b/.test(t)?'warn':''}
function pageEvent(t){evs.push({src:'page',ms:Date.now()-t0,text:t});showEv()}
function showEv(){$('ev').innerHTML=evs.slice(-60).map(e=>{const s=esc('['+e.src+' '+(e.ms/1000).toFixed(1)+'s] '+e.text),c=evCls(e.text);return c?'<span class="'+c+'">'+s+'</span>':s}).join('\n');$('ev').scrollTop=1e9}
let ceilKey='';
function fillCeil(mode,val){const l=CEILS[mode].slice();if(val!=null&&!l.includes(+val))l.push(+val);const k=l.join();
if(k!=ceilKey){ceilKey=k;$('c').innerHTML=l.map(v=>`<option>${v}</option>`).join('')}if(val!=null&&$('c').value!=String(val))$('c').value=val}
// ---- settings: every field is queued until Apply. A field the user touched is never overwritten by polling.
const F={};
function fld(id,grp,param,dev,reset){F[id]={grp,param,dev,reset,touched:false,sent:0}}
fld('m','s','mode',g=>g.mode,1);fld('c','s','ceil',g=>g.ceil,1);fld('n','s','n',g=>g.samples,1);fld('f','s','median',g=>g.median?1:0,1);
fld('b','s','band',g=>g.band);fld('ct','s','contact',g=>g.contact);fld('ema','s','ema',g=>g.ema?1:0);fld('a','s','alpha',g=>g.alpha);
fld('rs','s','hz',g=>g.hz,1);fld('rp','s','poll',g=>g.poll);
fld('ri','m','imuhz',g=>g.imuhz);fld('mff','m','ff',g=>g.ff);fld('mffms','m','ffms',g=>g.ffms);fld('mimp','m','imp',g=>g.imp);fld('mjkt','m','jerk',g=>g.jerk);fld('mrash','m','rash',g=>g.rash);fld('mrashms','m','rashms',g=>g.rashms);
fld('buzz','c','buzz',g=>g.buzz?1:0);fld('vol','c','vol',g=>g.vol);fld('pb','c','pb',g=>g.pb);fld('ph','c','ph',g=>g.ph);fld('pm','c','pm',g=>g.pm);
fld('predict','c','predict',g=>g.predict?1:0);fld('msh','c','msh',g=>g.msh);fld('mbr','c','mbr',g=>g.mbr);fld('baseA','c','baseA',g=>g.baseA);fld('baseB','c','baseB',g=>g.baseB);fld('hd','c','hd',g=>g.hd);fld('gain','c','gain',g=>g.gain);
fld('a0min','r','a0_min',g=>g.hook_alarm_ranges.a[0][0]);fld('a0max','r','a0_max',g=>g.hook_alarm_ranges.a[0][1]);fld('a1min','r','a1_min',g=>g.hook_alarm_ranges.a[1][0]);fld('a1max','r','a1_max',g=>g.hook_alarm_ranges.a[1][1]);
fld('b0min','r','b0_min',g=>g.hook_alarm_ranges.b[0][0]);fld('b0max','r','b0_max',g=>g.hook_alarm_ranges.b[0][1]);fld('b1min','r','b1_min',g=>g.hook_alarm_ranges.b[1][0]);fld('b1max','r','b1_max',g=>g.hook_alarm_ranges.b[1][1]);
fld('lshort','l','short',g=>g.limits.short);fld('lmetal','l','metal',g=>g.limits.metal);fld('lmixed','l','mixed',g=>g.limits.mixed);fld('lbridge','l','bridge',g=>g.limits.bridge);fld('lheld','l','held',g=>g.limits.held);fld('lmdiff','l','mdiff',g=>g.limits.mdiff);fld('lhanda','l','handa',g=>g.limits.handa);fld('lhandb','l','handb',g=>g.limits.handb);fld('lbody','l','body',g=>g.limits.body);
const SW={'ema':1,'buzz':1,'predict':1};
const uiGet=id=>SW[id]?($(id).getAttribute('aria-checked')=='true'?'1':'0'):$(id).value;
function uiSet(id,v){v=String(v);if(SW[id]){const on=v=='1'||v=='true';$(id).setAttribute('aria-checked',on);const t=$(id+'T');if(t)t.textContent=on?'On':'Off';return}
if(id=='c'){fillCeil($('m').value,v);return}const el=$(id);if(!el)return;if(el.tagName=='INPUT'){el.value=v;return}if(![...el.options].some(o=>o.value==v))el.add(new Option(v,v));el.value=v}
let abErr='',abBusy=false;
function sync(){let n=0,rs=0;const now=Date.now();
for(const id in F){const f=F[id],g=f.grp=='s'?cur:f.grp=='m'?(mlast&&mlast.cfg):lastD;if(!g)continue;let dv;try{dv=String(f.dev(g))}catch(e){continue}
if(f.touched&&uiGet(id)==dv)f.touched=false;
if(f.touched&&f.sent&&now-f.sent>3000)f.touched=false;
if(!f.touched)uiSet(id,dv);
const p=f.touched&&!f.sent;const box=$(id).closest('.field');if(box)box.classList.toggle('dirty',p);if(p){n++;if(f.reset)rs++}}
abShow(n,rs);modeHelp()}
function abShow(n,rs){const ab=$('ab'),on=n>0||abBusy,er=!!abErr&&n>0;
ab.classList.toggle('pending',on);ab.classList.toggle('err',er);document.body.classList.toggle('haspend',on);
$('abApply').hidden=!on;$('abApply').disabled=abBusy;$('abApply').textContent=er?'Retry':'Apply';$('abDiscard').hidden=!n||abBusy;
$('abMsg').innerHTML=abBusy?'Applying…':er?esc("Couldn't apply. "+abErr):n?n+' change'+(n>1?'s':'')+(rs?' · <b>resets baseline</b>':''):'All settings applied';if(!n)abErr=''}
function touch(id){F[id].touched=true;F[id].sent=0;sync()}
function friendly(t){if(/^hz must/.test(t))return 'Lanyard rate must give 4 points per mains cycle: use 200, 400, 800 or 1600.';t=String(t||'No answer from the device').trim();return t.charAt(0).toUpperCase()+t.slice(1)+(/[.]$/.test(t)?'':'.')}
async function apply(){if(abBusy)return;const q={s:[],m:[],c:[],l:[]},sent=[];
for(const id in F){const f=F[id];if(!f.touched||f.sent)continue;sent.push(f);if(f.grp=='r')continue;q[f.grp].push(f.param+'='+encodeURIComponent(uiGet(id)))}
if(!sent.length)return;abBusy=true;abErr='';sync();
const path={s:'/settings',m:'/motion',c:'/config',l:'/limits'};
for(const g of['s','m','c','l']){const fs=sent.filter(f=>f.grp==g);if(!fs.length)continue;
if(q[g].length){const r=await req(path[g],q[g].join('&'));if(!r.ok){abErr=friendly(r.msg);break}}
const t=Date.now();fs.forEach(f=>f.sent=t)}
const rs=sent.filter(f=>f.grp=='r');
if(rs.length&&!abErr){const ids=['a0min','a0max','a1min','a1max','b0min','b0max','b1min','b1max'];
const r=await req('/hook-ranges',ids.map(id=>F[id].param+'='+encodeURIComponent(uiGet(id))).join('&')+'&expected_revision='+rangeRev);
if(!r.ok)abErr=friendly(r.msg);else{const t=Date.now();rs.forEach(f=>f.sent=t)}}
abBusy=false;sync()}
function discard(){for(const id in F){const f=F[id];if(f.touched&&!f.sent)f.touched=false}abErr='';sync()}
function modeHelp(){const m=$('m').value,h=HELP[m]||HELP[1];if($('mhS').textContent!=h[0]){$('mhS').textContent=h[0];$('mhB').textContent=h[1]}$('c').disabled=m=='3'}
for(const id in F)if(id!='ema'&&id!='m')$(id).addEventListener('change',()=>touch(id));
$('m').addEventListener('change',()=>{const m=$('m').value;fillCeil(m,CDEF[m]);F.c.touched=true;F.c.sent=0;touch('m')});
function bindSw(id){$(id).onclick=()=>{const on=uiGet(id)!='1';$(id).setAttribute('aria-checked',on);$(id+'T').textContent=on?'On':'Off';touch(id)}}
bindSw('ema');bindSw('buzz');bindSw('predict');
$('abApply').onclick=apply;$('abDiscard').onclick=discard;
$('ctlCol').addEventListener('keydown',e=>{if(e.key=='Enter'&&(e.ctrlKey||e.metaKey)){e.preventDefault();apply()}});
async function req(path,q){const lq=q.replace(/pass=[^&]*/,'pass=***');try{const r=await fetch(path+'?'+q,{method:'POST'}),t=await r.text();if(!r.ok)throw new Error(t);if(path=='/settings')hist.forEach(s=>s.length=0);pageEvent(path.slice(1)+' sent: '+lq);return{ok:true}}
catch(e){pageEvent(path.slice(1)+' FAILED: '+lq+' '+(e.message||''));return{ok:false,msg:e.message}}}
const post=async(p,q)=>(await req(p,q)).ok;
$('chk').onclick=()=>post('/check','run=1');
$('bench').onclick=async()=>{try{const r=await fetch('/bench',{cache:'no-store'});const b=await r.json();
pageEvent('timing: JSON '+b.jsonUs+' us / '+b.jsonBytes+' B · sense '+b.sensePct+'% · heap '+b.heap);
}catch(e){pageEvent('timing test failed')}};
$('base').onclick=()=>post('/baseline','action=capture');$('baseClr').onclick=()=>post('/baseline','action=clear');
$('mclr').onclick=$('bnClr').onclick=()=>post('/motion','clear=1');
$('trig').onclick=()=>post('/trigger','ack=1');
$('buckleNow').onclick=()=>post('/buckle-alarm','enabled='+(lastD&&lastD.buckle_alarm_enabled?'0':'1'));
$('relearn').onclick=()=>post('/case-baseline','relearn=1');
$('cal1').onclick=()=>post('/calibration','action=step&step=1&mode='+$('calMode').value);
$('cal2').onclick=()=>post('/calibration','action=step&step=2&mode='+$('calMode').value);
$('cal3').onclick=()=>post('/calibration','action=step&step=3&mode='+$('calMode').value);
$('calX').onclick=()=>post('/calibration','action=cancel');
$('calC').onclick=()=>post('/calibration','action=clear');
$('devSave').onclick=()=>post('/device','name='+encodeURIComponent($('devName').value));
// ---- layout: accordion memory, tabs, phone segments
document.querySelectorAll('.acc').forEach(d=>{try{const v=localStorage.getItem('acc_'+d.id);if(v!==null)d.open=v=='1'}catch(e){}
d.addEventListener('toggle',()=>{try{localStorage.setItem('acc_'+d.id,d.open?'1':'0')}catch(e){}})});
const TP={log:'tabLog',net:'tabNet',wire:'tabWire',dev:'tabDev'};
function selTab(t){curTab=t;document.querySelectorAll('.tablist button').forEach(b=>b.setAttribute('aria-selected',b.dataset.tab==t));for(const k in TP)$(TP[k]).hidden=k!=t}
document.querySelectorAll('.tablist button').forEach(b=>b.onclick=()=>selTab(b.dataset.tab));
function selSeg(s){document.body.dataset.seg=s;$('seg').querySelectorAll('button').forEach(b=>b.setAttribute('aria-selected',b.dataset.seg==s));
if(s=='log'||s=='net')selTab(s);else if(s=='more'&&curTab!='wire'&&curTab!='dev')selTab('wire');window.scrollTo(0,0);redraw()}
$('seg').querySelectorAll('button').forEach(b=>b.onclick=()=>selSeg(b.dataset.seg));
// ---- charts: drawn at device pixel ratio, colours from the CSS tokens
function fit(c){const w=c.clientWidth,h=c.clientHeight,r=window.devicePixelRatio||1;if(!w)return null;
if(c.width!=Math.round(w*r)||c.height!=Math.round(h*r)){c.width=Math.round(w*r);c.height=Math.round(h*r)}
const x=c.getContext('2d');x.setTransform(r,0,0,r,0,0);x.clearRect(0,0,w,h);x.lineWidth=1;x.strokeStyle=P.grid;x.setLineDash([]);
for(let i=0;i<=4;i++){const y=Math.round(i*(h-1)/4)+.5;x.beginPath();x.moveTo(0,y);x.lineTo(w,y);x.stroke()}x.font=FONT;return[x,w,h]}
function lbl(x,t,px,py,al){x.fillStyle=P.text3;x.textAlign=al||'left';x.fillText(t,px,py);x.textAlign='left'}
function guide(x,w,y,t){x.strokeStyle=P.guide;x.lineWidth=1;x.setLineDash([4,4]);x.beginPath();x.moveTo(0,y);x.lineTo(w,y);x.stroke();x.setLineDash([]);if(t)lbl(x,t,w-4,y-3,'right')}
function band(x,p,X,Y,lo,hi,col){x.globalAlpha=P.bandAlpha;x.fillStyle=col;x.beginPath();p.forEach((q,i)=>i?x.lineTo(X(q.t),Y(q[hi])):x.moveTo(X(q.t),Y(q[hi])));for(let i=p.length-1;i>=0;i--)x.lineTo(X(p[i].t),Y(p[i][lo]));x.fill();x.globalAlpha=1}
function line(x,p,X,Y,k,col){x.strokeStyle=col;x.lineWidth=2;x.beginPath();p.forEach((q,i)=>{const y=Y(typeof k=='function'?k(q):q[k]);i?x.lineTo(X(q.t),y):x.moveTo(X(q.t),y)});x.stroke()}
function draw(){const f=fit($('ch'));if(!f)return;const[x,w,h]=f,now=Date.now();
let mn=Infinity,mx=-Infinity;hist.forEach(s=>s.forEach(p=>{if(now-p.t<=SPAN){mn=Math.min(mn,p.lo);mx=Math.max(mx,p.hi)}}));if(!isFinite(mn))return;
const pad=(mx-mn)*.08||.1;mn-=pad;mx+=pad;const X=t=>w-(now-t)/SPAN*w,Y=v=>h-(v-mn)/(mx-mn)*h,dg=mx-mn<10?2:0;
hist.forEach((s,k)=>{const p=s.filter(q=>now-q.t<=SPAN);if(p.length<2)return;band(x,p,X,Y,'lo','hi',P.ch[k]);line(x,p,X,Y,'avg',P.ch[k])});
lbl(x,mx.toFixed(dg),4,12);lbl(x,mn.toFixed(dg),4,h-4)}
function drawM(){const f=fit($('mch'));if(!f||!mlast)return;const[x,w,h]=f,now=Date.now(),g=mlast.cfg,p=mhist.filter(q=>now-q.t<=SPAN);
let mx=Math.max(2,g.imp/10*1.25);p.forEach(q=>mx=Math.max(mx,q.hi*1.05));const X=t=>w-(now-t)/SPAN*w,Y=v=>h-v/mx*h;
[[1,'1 g'],[g.ff/1000,'free fall'],[g.imp/10,'impact']].forEach(l=>guide(x,w,Math.round(Y(l[0]))+.5,l[1]+' '+l[0].toFixed(2)));
if(p.length>1){band(x,p,X,Y,'lo','hi',P.axMag);line(x,p,X,Y,'r',P.rms)}lbl(x,mx.toFixed(1)+' g',4,12);lbl(x,'0 g',4,h-4)}
function drawXyz(){const f=fit($('mxc'));if(!f)return;const[x,w,h]=f,now=Date.now(),p=mhist.filter(q=>now-q.t<=SPAN&&q.xyz);
let mx=1.5;p.forEach(q=>q.xyz.forEach(v=>mx=Math.max(mx,Math.abs(v)*1.1)));const X=t=>w-(now-t)/SPAN*w,Y=v=>h/2-v/mx*(h/2);
[0,1,-1].forEach(v=>guide(x,w,Math.round(Y(v))+.5,v?(v>0?'+1 g':'-1 g'):''));
lbl(x,'+'+mx.toFixed(1)+' g',4,12);lbl(x,'0',4,h/2-3);lbl(x,'-'+mx.toFixed(1)+' g',4,h-4);
if(p.length>1)P.ax.forEach((col,k)=>line(x,p,X,Y,q=>q.xyz[k],col))}
function redraw(){draw();drawM();drawXyz()}
let rzT=0;window.addEventListener('resize',()=>{clearTimeout(rzT);rzT=setTimeout(redraw,100)});
function axBar(id,v,lim,fromZero){const el=$(id);if(v==null){el.style.width='0';return}
if(fromZero){el.style.left='0';el.style.width=Math.min(100,v/(2*lim)*100)+'%';return}
const f=Math.max(-1,Math.min(1,v/lim))*50;el.style.left=(f<0?50+f:50)+'%';el.style.width=Math.abs(f)+'%'}
const ago=ms=>ms<60000?(ms/1000).toFixed(0)+' s ago':(ms/60000).toFixed(0)+' min ago';
function handleImu(m){mlast=m;mcfgs[m.rev]=m.cfg;const now=Date.now();
const st=$('mst');st.textContent=MSN[m.st];st.className='chip mst '+MCL[m.st];$('mbox').classList.toggle('falling',!!m.fall);
$('minfo').textContent=m.fall?'Fall: free fall '+m.fallFf+' ms'+(m.fallPeak>0?', impact '+m.fallPeak.toFixed(1)+' g':'')+', '+ago(m.fallAgo)+'. Stays until cleared.':m.ok?'':'Check wiring: VCC 3V3, GND, SDA GPIO21, SCL GPIO22.';
$('mmag').textContent=m.ok?m.mag.toFixed(2):'-';$('mmn').textContent=m.n?m.mn.toFixed(2):'-';$('mmx').textContent=m.n?m.mx.toFixed(2):'-';$('mrms').textContent=m.ok?m.rms.toFixed(2):'-';$('mjk').textContent=m.n?m.jk.toFixed(0):'-';
[['ax',m.ax],['ay',m.ay],['az',m.az]].forEach(([id,v])=>{$(id).textContent=m.ok?(v>=0?'+':'')+v.toFixed(2):'-';axBar(id+'b',m.ok?v:null,2,false)});
axBar('amb',m.ok?m.mag:null,2,true);
$('mpit').textContent=m.ok?(Math.atan2(-m.ax,Math.hypot(m.ay,m.az))*180/Math.PI).toFixed(1):'-';
$('mrol').textContent=m.ok?(Math.atan2(m.ay,m.az)*180/Math.PI).toFixed(1):'-';
m.cnt.forEach((v,i)=>$('mc'+i).textContent=v);
$('mrate').textContent=m.ok?m.rate+' /s · FIFO overflows '+m.ovf+' · WHO_AM_I 0x'+m.who.toString(16).toUpperCase():'sensor not found';
if(m.n)mhist.push({t:now,lo:m.mn,hi:m.mx,r:m.rms,xyz:m.ok?[m.ax,m.ay,m.az]:null});while(mhist.length&&now-mhist[0].t>SPAN)mhist.shift();drawM();drawXyz();
mrow=[MSN[m.st],m.ok?m.ax.toFixed(3):'',m.ok?m.ay.toFixed(3):'',m.ok?m.az.toFixed(3):'',m.n?m.mn.toFixed(3):'',m.n?m.mx.toFixed(3):'',m.ok?m.rms.toFixed(3):'',m.n?m.jk.toFixed(1):'',m.fall?1:0,m.n]}
const lvl=v=>v>=85?'hi':v>=60?'md':'';
function showSys(d){const s=d.sys;if(!s)return;const ru=s.ht?Math.round((s.ht-s.hf)*100/s.ht):0,cell=(k,v,t,u)=>'<div><b>'+k+'</b><span class="'+lvl(v)+'">'+t+'</span> <small>'+u+'</small></div>';
$('sys').innerHTML=cell('CPU0 · Wi-Fi',s.c0,s.c0,'%')+cell('CPU1 · sensing, web',s.c1,s.c1,'%')+cell('Lanyard sampling',s.sn,s.sn.toFixed(1),'%')+cell('RAM used',ru,ru,'% · '+(s.hf/1024).toFixed(0)+' of '+(s.ht/1024).toFixed(0)+' KB free');
const kv=[['Firmware',d.fw],['Reset reason',d.rst||'-'],['Uptime',(d.up/1000).toFixed(0)+' s'],['Lanyard samples',d.sps+' /s measured, '+(d.cfg.hz*d.ch.length)+' /s target'],['Lowest free RAM',(s.hm/1024).toFixed(0)+' KB'],['Idle sockets dropped',s.ds],['CPU clock',d.mhz+' MHz']];
if(!s.ok)kv.push(['Note','CPU load unavailable: idle hooks not registered']);
$('devInfo').innerHTML=kv.map(r=>'<dt>'+r[0]+'</dt><dd>'+esc(r[1])+'</dd>').join('')}
const LI=[[4.20,100],[4.10,90],[4.00,80],[3.90,65],[3.80,50],[3.70,35],[3.60,20],[3.50,10],[3.40,5],[3.30,0]];
function liPct(v){if(v>=LI[0][0])return 100;for(let k=1;k<LI.length;k++)if(v>=LI[k][0]){const a=LI[k-1],b=LI[k];return b[1]+(v-b[0])/(a[0]-b[0])*(a[1]-b[1])}return 0}
function showBat(d){const b=d.bat,el=$('bat'),t=$('batT');
if(!b||b.pin<0||!b.ok){t.textContent=!b?'BAT -':b.pin<0?'BAT off':'BAT no reading';el.className='pill na';batV='';return}
batV=b.v.toFixed(3);t.textContent='BAT '+b.v.toFixed(2)+' V · ~'+liPct(b.v).toFixed(0)+'%';el.className='pill '+(b.v<b.cr?'cr':b.v<b.lo?'lo':'ok')}
function showRates(d){const fm=d.cfg.samples*1000/d.cfg.hz,r20=fm%20,hum=r20>0.01&&r20<19.99;
$('rinfo').textContent='Frame '+d.cfg.samples+' ÷ '+d.cfg.hz+'/s = '+fm.toFixed(1)+' ms ('+(1000/fm).toFixed(1)+' frames/s per input) · lanyard '+(d.cfg.hz*d.ch.length)+'/s total, measured '+d.sps+(hum?' · frame is not a multiple of 20 ms, 50 Hz hum is not averaged out':'')}
const pollTxt=p=>p>=2000?'every '+(p/1000)+' s':+(1000/p).toFixed(1)+'/s';
function sums(d){const g=d.cfg;$('sMeas').textContent=g.mode==3?MNAME[3]+' · '+g.samples+' · '+(g.median?'median':'mean')+(g.ema?' · EMA':''):MNAME[g.mode]+' · '+g.ceil+' µs · '+g.samples+' · '+(g.median?'median':'mean')+(g.ema?' · EMA':'');
$('sRates').textContent=g.hz+'/s · motion '+(d.imu?d.imu.cfg.imuhz:'-')+'/s · poll '+pollTxt(g.poll);
$('modeChip').textContent=MNAME[g.mode].toUpperCase()+' · '+g.hz+'/s · '+g.samples+' per frame';
if($('sAlarm'))$('sAlarm').textContent=(d.buzz?'buzzer on':'muted')+' · vol '+d.vol;
if(d.hook_alarm_ranges&&$('sRanges')){const a=d.hook_alarm_ranges.a;$('sRanges').textContent=a[0][0]+'–'+a[0][1]+' / '+a[1][0]+'–'+a[1][1]}
if(d.limits&&$('sCase'))$('sCase').textContent='metal '+d.limits.metal+' · bridge '+d.limits.bridge;
if($('sCal'))$('sCal').textContent=d.calibration_running?('step '+d.calibration_step):(d.prediction_calibrated?d.calibration_mode:'not calibrated');
if($('calStat'))$('calStat').textContent=d.calibration_error||(d.calibration_running?('Step '+d.calibration_step+', '+d.calibration_remaining_ms+' ms left'):'Idle');
if(d.imu){const m=d.imu.cfg;$('sMot').textContent='ff '+(m.ff/1000).toFixed(2)+' g '+m.ffms+' ms · impact '+(m.imp/10).toFixed(1)+' g'}
const key=d.baseAt!=null?d.baseAt:d.ch.some(c=>c.b>0)?-1:0;
if(key!==baseKey){baseKey=key;$('sBase').textContent=key>0?'captured '+new Date(Date.now()-(d.up-key)).toLocaleTimeString([],{hour12:false}):key<0?'captured':'not captured'}}
// ---- banner: one at a time, highest priority wins
function banner(){let t='',a='',cls='',btn=false,al=false;const m=mlast,b=lastD&&lastD.bat,s=lastD&&lastD.sys,bOk=b&&b.pin>=0&&b.ok;
if(m&&m.fall){cls='alarm';al=btn=true;t='Fall detected · free fall '+m.fallFf+' ms'+(m.fallPeak>0?', impact '+m.fallPeak.toFixed(1)+' g':'');a=' · '+ago(m.fallAgo)}
else if(online===false){cls='alarm';al=true;t='Connection lost · readings below are stale'}
else if(bOk&&b.v<b.cr){cls='alarm';al=true;t='Battery critical · '+b.v.toFixed(2)+' V'}
else if(lastD&&lastD.pin_check&&lastD.pin_check.ok===false){cls='alarm';al=true;t='Pin map invalid · '+(lastD.pin_check.reason||'assign the pins')}
else if(lastD&&lastD.mode==='SENSOR'){cls='alarm';al=true;t='Sensor alarm · no safe reading'}
else if(lastD&&lastD.buckle_alarm_enabled&&lastD.buckles&&lastD.buckles.some(Boolean)){cls='alarm';al=true;t='Buckle open'}
else if(m&&!m.ok){cls='bad';t='Motion sensor not responding · check SDA GPIO21, SCL GPIO22'}
else if(bOk&&b.v<b.lo){cls='warn';t='Battery low · '+b.v.toFixed(2)+' V'}
else if(s&&s.hf<20480){cls='warn';t='Device memory low · '+(s.hf/1024).toFixed(0)+' KB free'}
else if(lastD&&lastD.esp32_defaults_unvalidated){cls='warn';t='Scaled defaults are unvalidated on ESP32. Recapture a baseline.'}
const el=$('banner');el.hidden=!t;if(!t)return;el.className='banner '+cls;const role=al?'alert':'status';if(el.getAttribute('role')!=role)el.setAttribute('role',role);
if($('bnT').textContent!=t)$('bnT').textContent=t;$('bnA').textContent=a;$('bnClr').hidden=!btn}
function conn(){const p=$('connPill'),l=$('live');
if(online===false){p.className='pill off';l.textContent='Offline · '+((Date.now()-lostAt)/1000).toFixed(0)+' s'}
else if(fails>0){p.className='pill re';l.textContent='Retrying'}
else if(online){p.className='pill on';l.innerHTML='Live<span class="xs"> · '+ups.toFixed(0)+'/s · '+lat.toFixed(0)+' ms</span>'}}
function goStale(){$('liveCol').classList.add('stale');CH.forEach(i=>chip($('tag'+i),'STALE','neu'));
$('indep').textContent='Readings are stale · waiting for the device';$('indep').className='verdict';chip($('mst'),'STALE','mst neu')}
// Lanyard chips: never green. Signal quality (stability) may be.
function tagOf(d,c,sat){if(!c.valid)return['NO READING','bad'];
if(c.b>0){const p=(c.v-c.b)/c.b*100;return p>=d.cfg.contact?['ABOVE BASE','info']:p>d.cfg.band?['SHIFT','warn']:p<-d.cfg.band?['BELOW BASE','warn']:['NEAR BASE','neu']}
return sat?['AT TIMEOUT','warn']:['NO BASELINE','neu outline']}
const STC={'STEADY':'ok','SLIGHT DRIFT':'neu','COMMON SHIFT':'warn','FLUCTUATING':'warn','MOSTLY HIGH':'neu','MOSTLY LOW':'neu','MIXED':'warn'};
const stab=(el,lab,tail)=>{el.innerHTML='<span class="chip sm '+STC[lab]+'">'+lab+'</span> '+tail};
function handle(d){lastD=d;if(d.hook_ranges_revision)rangeRev=d.hook_ranges_revision;fw=d.fw;cur=d.cfg;cfgs[d.rev]=d.cfg;pollMs=d.cfg.poll||200;$('liveCol').classList.remove('stale');
$('fwv').textContent=fw.replace(/^direct-esp32-/,'');$('fwv').title=fw;
if(CH.length!=d.ch.length)build(d.ch.length,d.pins);if(d.rev!==lastRev){snap.length=0;lastRev=d.rev}
if(d.imu)handleImu(d.imu);sync();sums(d);showSys(d);showRates(d);showBat(d);if(d.wifi)showWifi(d.wifi);
if(d.buckles)d.buckles.forEach((open,i)=>{const el=$('bk'+i);if(!el)return;const pin=d.buckle_pins?d.buckle_pins[i]:-1;if(pin<0){chip(el,'NOT FITTED','neu');$('bkv'+i).textContent='—';return}chip(el,open?'OPEN':'CLOSED',open?'bad':'ok');$('bkv'+i).textContent=open?'OPEN':'CLOSED'});
if($('alarmChip'))chip($('alarmChip'),d.mode||'-',d.alarm?'bad':'ok');
if($('buckleNow'))$('buckleNow').textContent=d.buckle_alarm_enabled?'Buckle alarm on':'Buckle alarm off';
if(prevUp!==null&&d.up<prevUp)pageEvent('device restarted (uptime went back)');
const dt=prevUp===null?0:d.up-prevUp;prevUp=d.up;
d.ev.forEach(e=>{if(e[0]>evLast){evs.push({src:'dev',ms:e[1],text:e[2]});evLast=e[0]}});if(d.ev.length)showEv();
const now=Date.now(),sms=now-t0,fall=false,pass=false,touch=d.cfg.mode==3,deltas=[],rets=[];
d.ch.forEach((c,i)=>{const ok=c.af>0,sat=!pass&&c.valid&&c.v>=d.cfg.ceil*d.mhz-0.5;
const tg=tagOf(d,c,sat),dc={info:' info',warn:' warn',bad:' bad'}[tg[1]]||'';chip($('tag'+i),tg[0],tg[1]);
$('v'+i).textContent=!c.valid?'-':(sat&&fall)?'NO FALL':pass?(c.v>=0.5?'HIGH':'LOW'):c.v.toFixed(2);
$('us'+i).textContent=!c.valid?'-':touch?'touch count':pass?'level '+(c.v>=0.5?'1':'0'):(c.v/d.mhz).toFixed(1)+' µs';
$('dlb'+i).textContent=touch?'vs free':fall?'return path':pass?'level':'Δ';
const r=fall&&c.valid&&!sat?retOhm(d,c):null;rets.push(r);
$('bl'+i).textContent=c.b>0?c.b.toFixed(pass?2:1):'-';$('pp'+i).textContent=c.valid?c.p2p:'-';
let dp=null,dtx='-';if(fall){if(c.valid)dtx=sat?'none':'≈ '+fmtR(r)}
else if(pass){if(c.valid)dtx=c.v>=0.5?'HIGH':'LOW'}
else if(c.valid&&c.b>0){dp=(c.v-c.b)/c.b*100;dtx=(dp>0?'+':'')+dp.toFixed(1)+' %'}
$('d'+i).textContent=dtx;$('d'+i).className='dl'+dc;deltas.push(dp);
const tp=c.as?c.at/c.as*100:0;$('to'+i).textContent=pass?'-':c.at+'/'+c.as+' ('+tp.toFixed(0)+'%)';
if(dt>0)$('hz'+i).textContent=(c.af*1000/dt).toFixed(1);
if(ok)hist[i].push({t:now,lo:c.mn,hi:c.mx,avg:c.avg});while(hist[i].length&&now-hist[i][0].t>SPAN)hist[i].shift();
if(!full)rows.push([sms,d.up,i,PINS[i],MODES[d.cfg.mode],c.valid?c.v.toFixed(3):'',c.valid?c.f.toFixed(3):'',c.valid?(pass?c.v.toFixed(0):(c.v/d.mhz).toFixed(4)):'',c.valid?1:0,c.b>0?c.b.toFixed(3):'',dp==null?'':dp.toFixed(2),tg[0],ok?c.mn.toFixed(3):'',ok?c.mx.toFixed(3):'',ok?c.avg.toFixed(3):'',c.af,c.as,c.at,c.p2p,d.rev,lat.toFixed(0),r==null?'':r.toFixed(0),...(mrow||['','','','','','','','','','']),d.sys?d.sys.c0:'',d.sys?d.sys.c1:'',d.sys?d.sys.hf:'',batV,d.buckles?d.buckles.map(x=>x?1:0).join('|'):'',d.mode||'',d.mutual_valid?d.mutual:'',d.hook_case||''])});
// Stability over 2 s. RISE: a shift shared by all channels is removed first (each channel against the median of the
// others). FALL and PASSIVE: each channel on its own. Spread = 10th to 90th percentile.
if(d.ch.every(c=>c.af>0))snap.push({t:now,v:d.ch.map(c=>c.avg)});while(snap.length&&now-snap[0].t>STAB)snap.shift();
deltas.forEach((x,i)=>{if(x!=null&&x>=d.cfg.contact)lastContact[i]=now});
CH.forEach(i=>{const el=$('st'+i);if(snap.length<2){el.textContent='collecting';return}
if(pass){const vals=snap.map(s=>s.v[i]),pc=100*vals.filter(v=>v>=0.5).length/vals.length;stab(el,pc>=90?'MOSTLY HIGH':pc<=10?'MOSTLY LOW':'MIXED',pc.toFixed(0)+'% high');return}
const B=CH.map(j=>d.ch[j].b>0?d.ch[j].b:snapMed(snap.map(s=>s.v[j]))||1);
const own=snap.map(s=>{const r=s.v.map((x,j)=>x/B[j]),o=r.filter((_,j)=>j!=i);return(r[i]-(fall||!o.length?1:snapMed(o)))*100});
own.sort((a,b)=>a-b);const q=f=>own[Math.min(own.length-1,Math.round(f*(own.length-1)))],pc=q(.9)-q(.1);
const mine=now-lastContact[i]<=STAB,other=CH.some(j=>j!=i&&now-lastContact[j]<=STAB);
stab(el,pc<1?'STEADY':pc<10?'SLIGHT DRIFT':(mine||!other)?'FLUCTUATING':'COMMON SHIFT','±'+(pc/2).toFixed(1)+' %')});
const el=$('indep');let vt,vc='';
if(!d.ch.every(c=>c.valid))vt='Waiting for readings…';
else if(fall){const on=CH.filter(i=>rets[i]!=null);vt=on.length?'Return path: '+on.map(i=>'CH'+i+' ≈ '+fmtR(rets[i])).join(', '):'No return path on any input';vc=on.length?'info':''}
else if(pass){const hi=CH.filter(i=>d.ch[i].v>=0.5);vt=hi.length?'HIGH: '+hi.map(i=>'CH'+i).join(', ')+(hi.length<CH.length?' · others LOW':''):'All inputs LOW';vc=hi.length?'info':''}
else if(deltas.every(x=>x!=null)){const on=[],off=[];deltas.forEach((x,i)=>(x>=d.cfg.contact?on:off).push({i,x}));
const offMax=off.length?Math.max(...off.map(o=>o.x)):null,onMin=on.length?Math.min(...on.map(o=>o.x)):null;
if(!on.length){vt=offMax>d.cfg.band?'No contact · shift up to +'+offMax.toFixed(1)+' % (limit '+d.cfg.contact+' %)':'No contact on any input · max '+Math.max(...deltas.map(Math.abs)).toFixed(1)+' %';vc=offMax>d.cfg.band?'warn':''}
else{const m=offMax==null?null:onMin-offMax;vt='Contact: '+on.map(o=>'CH'+o.i+' +'+o.x.toFixed(1)+' %').join(', ')+(offMax==null?'':' · others ≤ '+(offMax>0?'+':'')+offMax.toFixed(1)+' % · margin '+m.toFixed(1)+' %');vc=m==null||m>=d.cfg.contact/2?'info':'warn'}}
else vt='Capture a baseline with both hooks free.';
if(touch){vt='Touch read on both hooks. A lower count means a hand is nearer. Neither pin is driven.';vc=''}
else if(d.hook_case_label){vt=d.hook_case_label+(d.hook_case_anchored?' · anchored':' · detecting')+' · link '+(d.mutual_valid?d.mutual:'invalid')+' · '+d.state+'. Not proof of fastening.';vc=d.hook_case==='SENSOR_FAULT'?'warn':d.hook_case_anchored?'info':''}
el.textContent=vt;el.className='verdict '+vc;
if(rows.length>=MAXROWS&&!full){full=true;pageEvent('log full ('+MAXROWS+' rows); download and clear')}
draw();upc++;if(now-upStamp>=1000){ups=upc*1000/(now-upStamp);upc=0;upStamp=now}
$('chartHint').textContent=pass?'Last 20 s, pin level 0 or 1, min to max band and mean per update.':'Last 20 s, min to max band and mean per update.';
$('chartUnit').textContent=touch?'touch count · lower means a hand is near':pass?'pin level':'CPU cycles · '+d.mhz+' per µs';
if(now-ariaAt>=1000){ariaAt=now;$('ch').setAttribute('aria-label','Lanyard chart, latest: '+CH.map(i=>'CH'+i+' '+$('v'+i).textContent).join(', '));
if(mlast&&mlast.ok){$('mxc').setAttribute('aria-label','Acceleration chart, latest X '+mlast.ax.toFixed(2)+' g, Y '+mlast.ay.toFixed(2)+' g, Z '+mlast.az.toFixed(2)+' g');$('mch').setAttribute('aria-label','Total acceleration chart, latest '+mlast.mag.toFixed(2)+' g')}}
$('logInfo').textContent=rows.length.toLocaleString()+' rows · '+evs.length+' events · '+slow+' retried polls · session '+(sms/60000).toFixed(1)+' min';
banner();conn()}
// One failed poll is retried at once. Offline (banner, stale tiles) only after 3 failures in a row.
async function tick(){const s=performance.now();let d=null;try{const ac=new AbortController(),to=setTimeout(()=>ac.abort(),Math.max(3000,pollMs*2));
const r=await fetch('/data?ev='+evLast+'&cid='+CID,{cache:'no-store',signal:ac.signal});d=await r.json();clearTimeout(to);lat=performance.now()-s}catch(e){d=null}
if(d){if(fails>0&&online===true)slow++;fails=0;
if(online!==true){if(online===false)pageEvent('connected again after '+((Date.now()-lostAt)/1000).toFixed(1)+' s');else pageEvent('connected');online=true}
try{handle(d)}catch(e){console.error(e)}}
else{fails++;if(fails>=3&&online!==false){online=false;lostAt=Date.now()-(performance.now()-s);pageEvent('connection lost (3 polls failed)');goStale()}banner();conn()}
setTimeout(tick,d?Math.max(0,pollMs-(performance.now()-s)):(fails<3?50:500))}
// ---- network tab
let wLast=null,wSig='',apSeen=null;
const lnk=(ip,txt)=>'<a href="http://'+esc(ip)+'/">'+esc(txt||('http://'+ip+'/'))+'</a>';
function wOpen(on){$('wform').classList.toggle('open',on);if(on){$('wssid').value='';$('wpass').value='';$('wssid').focus()}}
$('wadd').onclick=()=>wOpen(!$('wform').classList.contains('open'));$('wcancel').onclick=()=>wOpen(false);
$('wsave').onclick=async()=>{const s=$('wssid').value.trim();if(!s){$('wssid').focus();return}
if(await post('/wifi','action=save&ssid='+encodeURIComponent(s)+'&pass='+encodeURIComponent($('wpass').value))){wifiSel=s;wOpen(false);wSig=''}};
$('wpass').onkeydown=e=>{if(e.key=='Enter')$('wsave').click()};
const wAct=a=>wifiSel?post('/wifi','action='+a+'&ssid='+encodeURIComponent(wifiSel)).then(ok=>{if(ok)wSig='';return ok}):Promise.resolve(false);
$('wconn').onclick=()=>wAct('connect');$('wdef').onclick=()=>wAct('default');
$('wdel').onclick=()=>{if(wifiSel&&confirm('Delete saved network "'+wifiSel+'"?'))wAct('delete').then(()=>{wifiSel='';wBtns()})};
$('apKeep').onchange=()=>post('/wifi','action=apkeep&keep='+$('apKeep').value);
function wBtns(){const n=wLast&&wLast.nets.find(x=>x.ssid===wifiSel);if(!n)wifiSel='';$('wconn').disabled=$('wdel').disabled=!n;$('wdef').disabled=!n||n.def}
function showWifi(w){wLast=w;w.nets=w.nets||[];
if(apSeen!==w.apKeep&&document.activeElement!==$('apKeep')){$('apKeep').value=w.apKeep?1:0;apSeen=w.apKeep}
$('nAp').innerHTML=w.ap?'On · '+esc(w.apSsid)+'<br>'+lnk(w.apIp):'Off';
$('nSta').innerHTML=w.sta?'On · '+esc(w.staSsid)+'<br>'+lnk(w.staIp):w.trying?'Connecting to '+esc(w.trySsid)+'…':'Not connected';
$('nHost').innerHTML=w.host?lnk(w.host+'.local'):'-';$('wcount').textContent=w.nets.length+' of 5 saved';
const sig=JSON.stringify([w.nets,w.sta?w.staSsid:'',wifiSel]);
if(sig!==wSig){wSig=sig;
$('wlist').innerHTML=w.nets.length?w.nets.map(n=>'<div class="wrow'+(n.ssid===wifiSel?' sel':'')+'" data-ssid="'+esc(n.ssid)+'"><span class="nm">'+esc(n.ssid)+'</span>'+(n.def?'<span class="chip ok">DEFAULT</span>':'')+(w.sta&&w.staSsid===n.ssid?'<span class="chip info">CONNECTED</span>':'')+'</div>').join(''):'<div class="wempty">No saved networks yet. Use Add network.</div>';
$('wlist').querySelectorAll('.wrow').forEach(r=>r.onclick=()=>{wifiSel=wifiSel===r.dataset.ssid?'':r.dataset.ssid;wSig='';showWifi(wLast)})}
wBtns()}
// ---- CSV
$('dl').onclick=()=>{const p=['# direct-sense session log\n# firmware,'+fw+'\n# pins,'+PINS.map((x,i)=>'ch'+i+'=gpio'+x).join(';')+'\n# session_start,'+new Date(t0).toISOString()+'\n# downloaded,'+new Date().toISOString()+'\n'];
Object.keys(cfgs).forEach(k=>{const g=cfgs[k];p.push('# settings_rev,'+k+',mode='+MODES[g.mode]+';timeout_us='+g.ceil+';idle_inputs=released_all_discharged;samples='+g.samples+';sample_hz='+g.hz+';frame_ms='+(g.samples*1000/g.hz).toFixed(1)+';poll_ms='+g.poll+';filter='+(g.median?'median':'mean')+';ema='+(g.ema?'on':'off')+';alpha_pct='+g.alpha+';band_pct='+g.band+';contact_pct='+g.contact+';node_pf='+g.cpf+';fall_k_pct='+g.fk+'\n')});
Object.keys(mcfgs).forEach(k=>{const g=mcfgs[k];p.push('# motion_rev,'+k+',free_fall_g='+g.ff/1000+';free_fall_ms='+g.ffms+';impact_g='+g.imp/10+';rapid_gps='+g.jerk+';rash_rms_g='+g.rash/100+';rash_ms='+g.rashms+';rate_hz='+g.imuhz+';range_g=16\n')});
evs.forEach(e=>p.push('# event,'+e.src+','+e.ms+','+e.text.replace(/[,\n]/g,';')+'\n'));
p.push('session_ms,device_ms,channel,gpio,mode,value_cycles,frame_value_cycles,value_us,valid,baseline,delta_pct,state,interval_min,interval_max,interval_mean,frames,samples,at_ceiling,p2p_last_frame,settings_rev,latency_ms,return_ohm_est,motion_state,accel_x_g,accel_y_g,accel_z_g,accel_min_g,accel_max_g,movement_rms_g,change_max_gps,fall_alert,accel_samples,cpu0_pct,cpu1_pct,heap_free,battery_v,buckles_open,alarm,link,hook_case\n');
for(let i=0;i<rows.length;i+=5000)p.push(rows.slice(i,i+5000).map(r=>r.join(',')).join('\n')+'\n');
const a=document.createElement('a');a.href=URL.createObjectURL(new Blob(p,{type:'text/csv'}));a.download='direct_session_'+new Date(t0).toISOString().replace(/[:.]/g,'-')+'.csv';a.click();setTimeout(()=>URL.revokeObjectURL(a.href),5000)};
$('clr').onclick=()=>{if(confirm('Clear the session log?')){rows=[];evs=[];full=false;t0=Date.now();pageEvent('log cleared');showEv()}};
// ---- theme: per browser, never sent to the device
const THEME_KEY='ds-theme';
const ICON_MOON='<svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M20 14.5A8 8 0 0 1 9.5 4a8 8 0 1 0 10.5 10.5z"/></svg>';
const ICON_SUN='<svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" aria-hidden="true"><circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/></svg>';
function themeNow(){return document.documentElement.getAttribute('data-theme')||'light'}
function applyTheme(t,save){document.documentElement.setAttribute('data-theme',t);
const b=$('themeBtn');b.setAttribute('aria-pressed',t==='dark');b.title=t==='dark'?'Switch to light mode':'Switch to dark mode';b.innerHTML=t==='dark'?ICON_SUN:ICON_MOON;
if(save){try{localStorage.setItem(THEME_KEY,t)}catch(e){}}
readPalette();redraw()}
let themePicked=false;
$('themeBtn').onclick=()=>{themePicked=true;applyTheme(themeNow()==='dark'?'light':'dark',true)};
try{matchMedia('(prefers-color-scheme: dark)').addEventListener('change',e=>{let saved=null;try{saved=localStorage.getItem(THEME_KEY)}catch(_){}
if(!saved&&!themePicked)applyTheme(e.matches?'dark':'light',false)})}catch(e){}
applyTheme(themeNow(),false);
fillCeil(1,2000);modeHelp();pageEvent('session started');tick();
</script></body></html>
)rawliteral";

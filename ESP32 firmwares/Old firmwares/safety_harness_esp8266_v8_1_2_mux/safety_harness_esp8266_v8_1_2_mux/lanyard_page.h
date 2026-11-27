// Small live page for the four lanyard inputs: http://192.168.4.1/mux  (data comes from /lanyard)
#pragma once
const char LANYARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Lanyard inputs</title>
<style>
body{font:15px/1.5 Arial,Helvetica,sans-serif;margin:16px;background:#141413;color:#faf9f5}
h1{font-size:18px;margin:0 0 4px}.sub{color:#b1b1a8;font-size:13px;margin-bottom:12px}
table{border-collapse:collapse;width:100%;max-width:860px}
td,th{padding:8px 10px;border-bottom:1px solid #3b3b34;text-align:right;white-space:nowrap}
td:first-child,th:first-child{text-align:left}th{color:#b1b1a8;font-size:12px;font-weight:400}
.v{font:700 22px ui-monospace,Consolas,monospace}.wrap{overflow-x:auto}
button{font:inherit;min-height:44px;padding:8px 14px;margin:14px 8px 0 0;border:1px solid #3b3b34;background:#1e1e1b;color:#faf9f5;border-radius:4px;cursor:pointer}
button.pri{background:#e2bf29;color:#141413;border-color:#e2bf29;font-weight:700}
.ok{color:#6dd58a}.bad{color:#ff8275}.amb{color:#e2bf29}.mut{color:#b1b1a8}
p{color:#b1b1a8;max-width:860px;font-size:13px}
</style></head><body>
<h1>Lanyard inputs</h1><div class="sub" id="top">connecting…</div>
<div class="wrap"><table><thead><tr><th>Input</th><th>Resistor</th><th>Value (cycles)</th><th>Fall time</th><th>Baseline</th><th>Change</th><th>Reads as</th><th>State</th></tr></thead><tbody id="rows"></tbody></table></div>
<button class="pri" id="cap">CAPTURE BASELINE (all hooks free)</button><button id="clr">CLEAR BASELINE</button> <span id="msg"></span>
<p>Value = CPU cycles (80 per µs) for the input to fall after a 20 µs charge. It follows resistor × capacitor, so each input has its own value. Baseline = that input's value with the hook free. HOOKED = the value has stayed at least <span id="dp">30</span>% below the baseline for 1 second. FAULT_OPEN = the input never fell (resistor or lanyard missing). "Reads as" is the resistance that would give this value.</p>
<p>Capture the baseline with all four hooks hanging free and still. A channel is skipped if it is open, unsteady, or far from the value expected for its resistor. Baselines are kept after power-off.</p>
<script>
const $=id=>document.getElementById(id);
function fmtR(r){return r>=1000?(r/1000).toFixed(r>=100000?0:1)+' kΩ':r+' Ω'}
function cls(s){return s=='HOOKED'?'ok':s=='UNHOOKED'?'amb':s.startsWith('FAULT')?'bad':'mut'}
async function tick(){
  try{
    const d=await (await fetch('/lanyard',{cache:'no-store'})).json();
    $('dp').textContent=d.drop_pct;
    $('top').textContent=d.firmware+' · '+(d.bench?'BENCH MODE (no alarm from hooks)':'real use')+' · scan #'+d.sample_seq+' · all four hooked: '+(d.all_hooked?'yes':'no');
    $('rows').innerHTML=d.channels.map(c=>{
      const open=c.raw>=d.timeout_cycles;
      return '<tr><td>'+(c.ch+1)+' (ch'+c.ch+')</td><td>'+fmtR(c.r_ohm)+'</td><td class="v">'+(open?'TIMEOUT':c.raw)+'</td><td>'+(open?'-':(c.raw/80).toFixed(2)+' µs')+'</td><td>'+
        (c.baseline?c.baseline+' <span class="mut">('+c.baseline_source+')</span>':'<span class="bad">none</span>')+'</td><td>'+
        (c.baseline&&!open?(c.delta_pct>0?'+':'')+c.delta_pct+'%':'-')+'</td><td>'+(open?'open':fmtR(c.reads_as_ohm))+'</td><td class="'+cls(c.state)+'"><b>'+c.state+'</b></td></tr>'}).join('');
  }catch(e){$('top').textContent='OFFLINE · retrying'}
  setTimeout(tick,250);
}
async function base(action){
  try{const r=await fetch('/lanyard-baseline?action='+action,{method:'POST'});const t=await r.text();
    if(!r.ok){$('msg').textContent=t;$('msg').className='bad';return}
    const d=JSON.parse(t);
    if(action=='clear'){$('msg').textContent='Baselines cleared.';$('msg').className='mut';return}
    const got=[0,1,2,3].filter(i=>d.captured_mask>>i&1).map(i=>i+1),miss=[0,1,2,3].filter(i=>!(d.captured_mask>>i&1)).map(i=>i+1);
    $('msg').textContent=(got.length?'Captured input '+got.join(', ')+'. ':'')+(miss.length?'Skipped input '+miss.join(', ')+' (open, unsteady or implausible).':'');
    $('msg').className=miss.length?'amb':'ok';
  }catch(e){$('msg').textContent='Request failed';$('msg').className='bad'}
}
$('cap').onclick=()=>base('capture');$('clr').onclick=()=>base('clear');
tick();
</script></body></html>
)rawliteral";

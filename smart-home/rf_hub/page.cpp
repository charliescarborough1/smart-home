#include <Arduino.h>

// The hub's web page lives in its own .cpp file because the Arduino IDE
// mistakes JavaScript inside .ino files for C++ functions.
extern const char PAGE[];
const char PAGE[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-title" content="RF Hub">
<title>RF Hub</title>
<style>
:root{--bg:#111418;--card:#1c2127;--line:#2c333b;--text:#e8ecef;--dim:#8b96a1;--acc:#3b82f6;--bad:#ef4444;--ok:#22c55e}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;font:16px -apple-system,system-ui,sans-serif;background:var(--bg);color:var(--text);padding:env(safe-area-inset-top) 12px 90px}
h1{font-size:20px;margin:14px 2px 4px}#st{color:var(--dim);font-size:13px;margin:0 2px 12px}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:12px;margin-bottom:12px}
.card h2{font-size:15px;margin:0 0 10px;color:var(--dim);text-transform:uppercase;letter-spacing:.05em}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(96px,1fr));gap:8px}
button{font:inherit;border:0;border-radius:10px;padding:14px 8px;background:#2a313a;color:var(--text);cursor:pointer}
button:active,button.busy{background:var(--acc)}
button:disabled{opacity:.45;cursor:default}
button.small{padding:7px 10px;font-size:14px}button.del{background:#3a2226;color:#fca5a5}
button.lon{background:#14532d;color:#bbf7d0}button.loff{background:#3a2226;color:#fca5a5}
button .sub{display:block;font-size:12px;opacity:.8;margin-top:3px}
input{font:inherit;width:100%;padding:10px;border-radius:10px;border:1px solid var(--line);background:#0d1014;color:var(--text);margin:4px 0 8px}
.row{display:flex;justify-content:space-between;align-items:center;gap:8px;padding:8px 0;border-top:1px solid var(--line)}
.row:first-child{border-top:0}.mono{font:13px ui-monospace,Menlo,monospace;color:var(--dim)}
.bad{color:var(--bad)}.okc{color:var(--ok)}
.meter{height:10px;border-radius:5px;background:#0d1014;border:1px solid var(--line);overflow:hidden;margin:6px 0 2px}
.meter div{height:100%;width:0;background:var(--ok);transition:width .2s}
nav{position:fixed;left:0;right:0;bottom:0;display:flex;background:#0d1014;border-top:1px solid var(--line);padding-bottom:env(safe-area-inset-bottom)}
nav button{flex:1;background:none;border-radius:0;color:var(--dim)}nav button.on{color:var(--text);background:#1c2127}
.hide{display:none}.hint{color:var(--dim);font-size:14px;margin:0 0 8px}
</style></head><body>
<h1>RF Hub</h1><div id="st">connecting…</div>

<div id="tab-remote"><div id="home"></div><div id="rf"></div></div>

<div id="tab-learn" class="hide">
  <div class="card"><h2>Receiver</h2>
    <button id="lbtn" onclick="toggleListen()" style="width:100%">…</button>
    <label style="display:block;margin-top:10px">Listen frequency (MHz)</label>
    <div style="display:flex;gap:8px"><input id="rx-freq" list="freqs" inputmode="decimal" style="flex:1">
    <button class="small" onclick="tune()">Tune</button></div>
    <datalist id="freqs"><option value="433.92"><option value="433.42"><option value="418.00"><option value="390.00">
    <option value="315.00"><option value="310.00"><option value="304.25"><option value="303.90"><option value="303.875"><option value="300.00"></datalist>
    <div class="meter"><div id="mbar"></div></div>
    <div class="mono" id="mtxt">Signal: –</div>
    <p class="hint" style="margin-top:8px">Turning listening <b>on</b> restarts the radio. If nothing shows up, tap it off and on again. The signal bar should jump when you press a remote nearby, even if no code appears.</p>
  </div>
  <div class="card"><h2>Find a remote's frequency</h2>
    <p class="hint">Hold a button on the remote near the hub, keep holding, and tap <b>Scan</b>. It takes about 3 seconds. The frequency with the strongest signal is the remote's. Tap it to listen there.</p>
    <button id="scanbtn" onclick="scan()" style="width:100%">Scan</button>
    <div id="scanres" style="margin-top:8px"></div>
  </div>
  <div class="card"><h2>Heard codes</h2>
    <p class="hint">Press a button on the original remote near the hub. Each new code appears here; pressing a code that's already listed just raises its "heard" count. Tap <b>Use</b> to fill the form below.</p>
    <div id="heard"></div>
    <button class="small" onclick="clearHeard()">Clear list</button>
  </div>
  <div class="card"><h2>Save a button</h2>
    <label>Device (e.g. Living room fan)</label><input id="f-device" list="devs">
    <datalist id="devs"></datalist>
    <label>Function (e.g. Light, Speed 2, Off)</label><input id="f-name">
    <div style="display:grid;grid-template-columns:1fr 1fr;gap:8px">
      <div><label>Code</label><input id="f-code" inputmode="numeric"></div>
      <div><label>Bits</label><input id="f-bits" inputmode="numeric" value="24"></div>
      <div><label>Protocol</label><input id="f-proto" inputmode="numeric" value="1"></div>
      <div><label>Pulse (µs)</label><input id="f-pulse" inputmode="numeric"></div>
      <div><label>Repeats</label><input id="f-repeat" inputmode="numeric" value="10"></div>
      <div><label>Frequency (MHz)</label><input id="f-freq" list="freqs" inputmode="decimal" value="433.92" oninput="freqTouched=true"></div>
    </div>
    <div style="display:flex;gap:8px"><button onclick="testForm()" style="flex:1">Test send</button>
    <button onclick="saveForm()" style="flex:1;background:var(--acc)">Save</button></div>
  </div>
</div>

<div id="tab-manage" class="hide"><div class="card"><h2>Saved buttons</h2><div id="manage"></div></div></div>

<nav><button id="n-remote" class="on" onclick="tab('remote')">Remote</button>
<button id="n-learn" onclick="tab('learn')">Learn</button>
<button id="n-manage" onclick="tab('manage')">Manage</button></nav>

<script>
const $=id=>document.getElementById(id);
const esc=s=>String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const api=async p=>{const r=await fetch(p);return r.json()};
let buttons=[],poll=null,listening=true,rxFreq=433.92,freqTouched=false;

// ---- Tuya plugs + litter box, served by tuya_server.py on the home server ----
// If the home server's IP ever changes, edit this one line and re-flash.
const TUYA='http://YOUR_SERVER_IP:8787';
const tj=async(p,o)=>{const r=await fetch(TUYA+p,Object.assign({cache:'no-store'},o||{}));return r.json()};
let plugs=null,litterS=null,homeErr=false,plugBusy={};
const LB_STATE={isidle:'Idle',isclean:'Cleaning'};
const LB_ALERT={offline:'Litter box unreachable',no_visits:'No visit in over 24 h','fault:binisfull':'Waste bin full','fault:nodump':'Dump fault','fault:overload':'Motor overload','notice:no_weight':'Scale reads no weight'};
function ago(sec){if(sec==null)return '?';if(sec<90)return Math.round(sec)+' s';if(sec<5400)return Math.round(sec/60)+' min';return (sec/3600).toFixed(1)+' h';}
async function home(){
  try{const [p,l]=await Promise.all([tj('/api/plugs'),tj('/api/litter')]);plugs=p;litterS=l;homeErr=false;}
  catch(e){homeErr=true;}
  renderHome();
}
function renderHome(){
  if(!plugs){$('home').innerHTML='<div class="card"><h2>Home</h2><p class="hint">'+(homeErr?'<span class="bad">home server not reachable</span> at '+esc(TUYA)+'. Is it on, and is tuya_server running?':'Loading…')+'</p></div>';return;}
  let h='<div class="card"><h2>Plugs'+(homeErr?' · <span class="bad">home server offline</span>':'')+'</h2><div class="grid">'+
    plugs.map(p=>'<button class="'+(p.online&&p.on?'lon':'')+(plugBusy[p.slug]?' busy':'')+'" onclick="plug(\''+p.slug+'\')"'+(p.online&&!homeErr?'':' disabled')+'>'+esc(p.name)+
      '<span class="sub">'+(plugBusy[p.slug]?'…':!p.online?'offline':p.on?'ON':'off')+'</span></button>').join('')+'</div></div>';
  const l=litterS||{};
  let rows;
  if(!l.online){rows='<div class="row"><b class="bad">Litter box unreachable</b><span class="mono">'+esc(l.error||'')+'</span></div>';}
  else{
    const al=l.active_alerts||[];
    const last=l.hours_since_last_visit;
    rows='<div class="row"><span>State</span><b>'+esc(LB_STATE[l.state]||l.state||'?')+'</b></div>'+
      '<div class="row"><span>Visits today</span><b>'+esc(l.visits_today??'?')+'</b></div>'+
      '<div class="row"><span>Last visit</span><b>'+(last==null?'?':ago(last*3600)+' ago')+'</b></div>'+
      '<div class="row"><span>Alerts</span><b class="'+(al.length?'bad':'okc')+'">'+(al.length?al.map(a=>esc(LB_ALERT[a]||a)).join(', '):'None')+'</b></div>';
  }
  rows+='<div class="row"><span class="mono">Updated</span><span class="mono'+(l.stale?' bad':'')+'">'+ago(l.age_seconds)+' ago'+(l.stale?' (monitor may be stopped)':'')+'</span></div>';
  h+='<div class="card"><h2>Litter box</h2>'+rows+'</div>';
  $('home').innerHTML=h;
}
async function plug(s){
  const p=(plugs||[]).find(x=>x.slug===s);
  if(!p||plugBusy[s])return;
  plugBusy[s]=1;renderHome();
  try{
    const r=await tj('/api/plugs/'+s+'/'+(p.on?'off':'on'),{method:'POST',headers:{'X-Hub':'1'}});
    if(r.slug){const i=plugs.findIndex(x=>x.slug===s);plugs[i]=r;}
    if(r.error)alert(p.name+': '+r.error);
  }catch(e){alert('home server not reachable');}
  finally{delete plugBusy[s];renderHome();}
}

function showListen(s){
  listening=s.listening;
  rxFreq=s.freq;
  if(document.activeElement!==$('rx-freq'))$('rx-freq').value=Number(s.freq).toFixed(3).replace(/0+$/,'').replace(/\.$/,'');
  if(!freqTouched)$('f-freq').value=$('rx-freq').value;
  $('lbtn').textContent=listening?'Listening: ON  (tap to turn off)':'Listening: OFF  (tap to turn on)';
  $('lbtn').className=listening?'lon':'loff';
  if(!listening){$('mbar').style.width='0';$('mtxt').textContent='Signal: not listening';return;}
  const r=s.rssi;
  if(r<=-200){$('mtxt').textContent='Signal: –';$('mbar').style.width='0';return;}
  const pct=Math.max(0,Math.min(100,(r+110)/80*100));   // -110 dBm = empty, -30 dBm = full
  $('mbar').style.width=pct+'%';
  $('mtxt').textContent='Signal: '+r+' dBm'+(r>-70?'  (strong: a remote is transmitting)':r>-90?'  (something nearby)':'  (background noise)');
}
async function status(){
  try{const s=await api('/api/status');
    $('st').textContent=(s.radio?'Radio OK':'RADIO NOT FOUND – check wiring')+' · '+s.ip+' · '+(s.listening?'listening on '+Number(s.freq).toFixed(2)+' MHz':'not listening');
    $('st').style.color=s.radio?'':'var(--bad)';
    showListen(s);
  }catch(e){$('st').textContent='Hub offline';}
}
async function toggleListen(){
  $('lbtn').textContent='…';
  const r=await api('/api/listen?on='+(listening?'0':'1'));
  listening=r.listening;status();refreshHeard();
}
async function tune(f){
  f=f||$('rx-freq').value;
  const r=await api('/api/listen?on=1&freq='+encodeURIComponent(f));
  if(!r.ok)return alert(r.error);
  $('rx-freq').blur();freqTouched=false;status();refreshHeard();
}
async function scan(){
  const b=$('scanbtn');b.textContent='Scanning… keep holding the button';b.disabled=true;
  try{
    const res=await api('/api/scan');
    const top=Math.max(...res.map(x=>x.rssi));
    res.sort((a,b)=>b.rssi-a.rssi);
    $('scanres').innerHTML=res.map(x=>{
      const pct=Math.max(0,Math.min(100,(x.rssi+110)/80*100));
      return '<div class="row" onclick="tune('+x.freq+')" style="cursor:pointer"><div style="flex:1"><b>'+x.freq.toFixed(3)+' MHz</b>'+(x.rssi===top&&top>-80?' ← strongest':'')+
        '<div class="meter"><div style="width:'+pct+'%"></div></div></div><div class="mono">'+x.rssi+' dBm</div></div>';
    }).join('')+(top>-80?'':'<p class="hint">No strong signal found. Hold the remote closer to the antenna, keep the button held for the whole scan, and try again.</p>');
  }finally{b.textContent='Scan';b.disabled=false;}
}
async function load(){buttons=await api('/api/buttons');render();}
function render(){
  const groups={};buttons.forEach(b=>(groups[b.device]=groups[b.device]||[]).push(b));
  const names=Object.keys(groups);
  $('rf').innerHTML=names.length?names.map(d=>
    '<div class="card"><h2>'+esc(d)+'</h2><div class="grid">'+
    groups[d].map(b=>'<button onclick="send('+b.id+',this)">'+esc(b.name)+'</button>').join('')+
    '</div></div>').join(''):'<div class="card"><p class="hint">No buttons yet. Go to <b>Learn</b> to add your first one.</p></div>';
  $('devs').innerHTML=names.map(d=>'<option value="'+esc(d)+'">').join('');
  $('manage').innerHTML=buttons.length?buttons.map(b=>
    '<div class="row"><div><b>'+esc(b.device)+'</b> – '+esc(b.name)+
    '<div class="mono">'+b.code+' · '+b.bits+' bits · p'+b.proto+' · '+b.pulse+'µs · x'+b.repeat+' · '+Number(b.freq).toFixed(2)+' MHz</div></div>'+
    '<button class="small del" onclick="del('+b.id+')">Delete</button></div>').join(''):'<p class="hint">Nothing saved yet.</p>';
}
async function send(id,el){el.classList.add('busy');try{await api('/api/send?id='+id)}finally{setTimeout(()=>el.classList.remove('busy'),150)}}
async function del(id){if(!confirm('Delete this button?'))return;await api('/api/delete?id='+id);load();}
async function refreshHeard(){
  const h=await api('/api/last');
  $('heard').innerHTML=h.length?h.map(x=>
    '<div class="row"><div><b>'+x.code+'</b><div class="mono">'+x.bits+' bits · protocol '+x.proto+' · '+x.pulse+'µs · '+Number(x.freq).toFixed(2)+' MHz · heard '+x.count+'x · '+x.secondsAgo+'s ago</div></div>'+
    '<button class="small" onclick=\'useCode('+JSON.stringify(x)+')\'>Use</button></div>').join(''):
    '<p class="hint">'+(listening?'Listening… nothing heard yet.':'Not listening. Turn listening on above.')+'</p>';
}
async function learnTick(){try{await status();await refreshHeard();}catch(e){}}
function useCode(x){$('f-code').value=x.code;$('f-bits').value=x.bits;$('f-proto').value=x.proto;$('f-pulse').value=x.pulse;$('f-freq').value=x.freq;freqTouched=true;$('f-name').focus();}
function formQS(){return ['code','bits','proto','pulse','repeat','freq'].map(k=>k+'='+encodeURIComponent($('f-'+k).value)).join('&');}
async function testForm(){const r=await api('/api/sendcode?'+formQS());if(!r.ok)alert(r.error);}
async function saveForm(){
  const r=await api('/api/save?device='+encodeURIComponent($('f-device').value)+'&name='+encodeURIComponent($('f-name').value)+'&'+formQS());
  if(!r.ok)return alert(r.error);
  $('f-name').value='';$('f-code').value='';freqTouched=false;load();
}
async function clearHeard(){await api('/api/clearlast');refreshHeard();}
function tab(t){
  ['remote','learn','manage'].forEach(x=>{$('tab-'+x).classList.toggle('hide',x!==t);$('n-'+x).classList.toggle('on',x===t);});
  clearInterval(poll);if(t==='learn'){learnTick();poll=setInterval(learnTick,1000);}
}
status();load();setInterval(status,15000);
home();setInterval(()=>{if(!document.hidden)home()},15000);
document.addEventListener('visibilitychange',()=>{if(!document.hidden)home()});
</script></body></html>)rawliteral";
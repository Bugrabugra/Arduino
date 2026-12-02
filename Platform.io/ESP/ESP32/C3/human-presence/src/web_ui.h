// Single-page web UI served from flash. Polls /api/status twice a second.
#pragma once

static const char INDEX_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Presence</title>
<style>
:root{--bg:#0f1115;--card:#181b22;--fg:#e8eaf0;--mut:#8b92a5;--on:#22c55e;--off:#3a3f4b;--mv:#f59e0b;--st:#3b82f6}
*{box-sizing:border-box}body{margin:0;font-family:system-ui,sans-serif;background:var(--bg);color:var(--fg);padding:16px}
.wrap{max-width:520px;margin:auto;display:grid;gap:12px}
.card{background:var(--card);border-radius:14px;padding:16px}
#state{font-size:28px;font-weight:700;text-align:center;padding:28px;border-radius:14px;background:var(--off);transition:background .3s}
#state.on{background:var(--on);color:#06210f}
.row{display:flex;justify-content:space-between;align-items:center;margin:8px 0}
.lbl{color:var(--mut);font-size:14px}.val{font-variant-numeric:tabular-nums}
.bar{height:8px;background:#262a33;border-radius:4px;overflow:hidden;margin-top:4px}
.bar i{display:block;height:100%;width:0;transition:width .3s}
#mvb{background:var(--mv)}#stb{background:var(--st)}
#log{font-size:13px;color:var(--mut);max-height:180px;overflow:auto;margin:0;padding-left:18px}
small{color:var(--mut)}
</style></head><body><div class="wrap">
<div id="state">…</div>
<div class="card">
 <div class="row"><span class="lbl">Moving target</span><span class="val" id="mv">-</span></div>
 <div class="bar"><i id="mvb"></i></div>
 <div class="row"><span class="lbl">Stationary target</span><span class="val" id="st">-</span></div>
 <div class="bar"><i id="stb"></i></div>
 <div class="row"><span class="lbl">Nearest target</span><span class="val" id="dd">-</span></div>
 <div class="row"><span class="lbl">OUT pin</span><span class="val" id="out">-</span></div>
 <div class="row"><span class="lbl">State since</span><span class="val" id="since">-</span></div>
</div>
<div class="card"><div class="lbl">Events</div><ol id="log" reversed></ol></div>
<div class="card"><small id="net">-</small></div>
</div>
<script>
let last=null;
const $=id=>document.getElementById(id);
const fmt=s=>s<60?s+' s':s<3600?Math.floor(s/60)+' min '+s%60+' s':Math.floor(s/3600)+' h '+Math.floor(s%3600/60)+' min';
async function tick(){
 try{
  const d=await (await fetch('/api/status')).json();
  const st=$('state');
  if(!d.connected){st.textContent='Radar not responding';st.className='';}
  else{st.textContent=d.presence?'Someone is here':'Nobody';st.className=d.presence?'on':'';}
  $('mv').textContent=d.moving?d.moving_cm+' cm · '+d.moving_energy:'—';
  $('mvb').style.width=(d.moving?d.moving_energy:0)+'%';
  $('st').textContent=d.stationary?d.stationary_cm+' cm · '+d.stationary_energy:'—';
  $('stb').style.width=(d.stationary?d.stationary_energy:0)+'%';
  $('dd').textContent=d.presence?d.nearest_cm+' cm':'—';
  $('out').textContent=d.out?'HIGH':'LOW';
  $('since').textContent=fmt(d.since_s);
  $('net').textContent=d.net+' · '+d.ip+(d.rssi!==null?' · '+d.rssi+' dBm':'')+' · up '+fmt(d.uptime_s);
  if(last!==null&&last!==d.presence){
   const li=document.createElement('li');
   li.textContent=new Date().toLocaleTimeString()+' — '+(d.presence?'presence detected':'presence cleared');
   $('log').prepend(li);
  }
  last=d.presence;
 }catch(e){$('state').textContent='Connection lost';$('state').className='';}
}
setInterval(tick,500);tick();
</script></body></html>)HTML";

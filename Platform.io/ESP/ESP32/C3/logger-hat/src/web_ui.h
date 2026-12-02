// Single-page dashboard served from flash.
#pragma once

static const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>XIAO LOG</title>
<style>
:root{--bg:#0f1216;--card:#181d24;--fg:#e8ecf1;--mut:#8a96a6;--acc:#3fb68b;--warn:#e5a13a;--err:#e5534b;--line:#2a313b}
*{box-sizing:border-box}body{margin:0;font:15px/1.4 system-ui,sans-serif;background:var(--bg);color:var(--fg)}
header{padding:14px 16px;border-bottom:1px solid var(--line);display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:8px}
h1{font-size:18px;margin:0}h2{font-size:13px;margin:0 0 8px;color:var(--mut);text-transform:uppercase;letter-spacing:.05em}
main{padding:16px;display:grid;gap:12px;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));max-width:1200px;margin:auto}
.card{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:14px}
.big{font-size:32px;font-weight:600;font-variant-numeric:tabular-nums}.unit{font-size:15px;color:var(--mut);margin-left:4px}
.row{display:flex;justify-content:space-between;gap:8px;padding:3px 0;border-bottom:1px dashed var(--line)}.row:last-child{border:0}
.row span:first-child{color:var(--mut)}.mono{font-family:ui-monospace,monospace}
canvas{width:100%;height:70px;display:block;margin-top:8px}
button,input{font:inherit;border-radius:6px;border:1px solid var(--line);background:#222a34;color:var(--fg);padding:6px 10px}
button{cursor:pointer}button:hover{border-color:var(--acc)}input{width:80px}
.ctl{display:flex;gap:6px;flex-wrap:wrap;align-items:center;margin-top:8px}
.pill{display:inline-block;padding:1px 8px;border-radius:99px;font-size:12px;background:#222a34}
.ok{color:var(--acc)}.bad{color:var(--err)}.wn{color:var(--warn)}#msg{color:var(--mut);font-size:13px}
</style></head><body>
<header><h1>XIAO LOG <span class="pill">ESP32-C3</span></h1><span id="msg">connecting…</span></header>
<main>
 <div class="card"><h2>Temperature · SHT40</h2><div><span class="big" id="t">–</span><span class="unit">°C</span></div><canvas id="ct"></canvas>
  <div class="ctl"><button onclick="act('/api/heater')">Heater pulse (1 s)</button></div></div>
 <div class="card"><h2>Humidity · SHT40</h2><div><span class="big" id="h">–</span><span class="unit">%RH</span></div><canvas id="ch"></canvas>
  <div class="row"><span>Dew point</span><span id="dp">–</span></div></div>
 <div class="card"><h2>Ambient light · BH1750</h2><div><span class="big" id="l">–</span><span class="unit">lx</span></div><canvas id="cl"></canvas></div>
 <div class="card"><h2>Battery · D1/A1</h2><div><span class="big" id="v">–</span><span class="unit">V</span></div><canvas id="cv"></canvas>
  <div class="row"><span>Estimated charge</span><span id="vp">–</span></div></div>
 <div class="card"><h2>Real-time clock · PCF8563</h2>
  <div class="big mono" id="rtc" style="font-size:22px">–</div>
  <div class="row"><span>Time valid (VL flag)</span><span id="rv">–</span></div>
  <div class="row"><span>Browser time</span><span id="bt" class="mono">–</span></div>
  <div class="row"><span>Drift vs browser</span><span id="dr">–</span></div>
  <div class="ctl"><button onclick="sync()">Sync RTC from this device</button></div></div>
 <div class="card"><h2>RTC interrupt · D0</h2>
  <div class="row"><span>INT pin</span><span id="ip">–</span></div>
  <div class="row"><span>Timer</span><span id="tm">–</span></div>
  <div class="row"><span>Interrupts received</span><span id="ic">–</span></div>
  <div class="row"><span>Control/Status 2</span><span id="c2" class="mono">–</span></div>
  <div class="ctl">Every <input id="ti" type="number" value="5" min="1" max="255"> s
   <button onclick="act('/api/timer?s='+ti.value)">Start</button><button onclick="act('/api/timer?s=0')">Stop</button></div></div>
 <div class="card"><h2>Power · D10</h2>
  <div class="row"><span>Sensor + divider supply</span><span id="pw">–</span></div>
  <div class="ctl"><button onclick="act('/api/power?on=1')">On</button><button onclick="act('/api/power?on=0')">Off</button></div>
  <h2 style="margin-top:14px">Deep sleep with RTC wake-up</h2>
  <div class="ctl">Sleep <input id="ds" type="number" value="30" min="5" max="15300"> s
   <button onclick="if(confirm('Wi-Fi will drop until the RTC wakes the board. Continue?'))act('/api/sleep?s='+ds.value)">Sleep</button></div>
  <div class="row" style="margin-top:8px"><span>Last wake-up cause</span><span id="wk">–</span></div>
  <div class="row"><span>Boot count</span><span id="bc">–</span></div></div>
 <div class="card"><h2>I2C bus · D4/D5</h2><div id="i2c"></div>
  <div class="row"><span>SHT40 serial</span><span id="sn" class="mono">–</span></div></div>
 <div class="card"><h2>System</h2>
  <div class="row"><span>Uptime</span><span id="up">–</span></div>
  <div class="row"><span>Free heap</span><span id="hp">–</span></div>
  <div class="row"><span>CPU temp (internal)</span><span id="ctmp">–</span></div>
  <div class="row"><span>Network</span><span id="nw">–</span></div>
  <div class="row"><span>IP address</span><span id="ipa" class="mono">–</span></div>
  <div class="row"><span>Signal (RSSI)</span><span id="rs">–</span></div>
  <div class="row"><span>RTC set by NTP</span><span id="nt">–</span></div>
  <div class="row"><span>Read errors</span><span id="er">–</span></div></div>
</main>
<script>
const $=id=>document.getElementById(id),KN={68:'SHT40',35:'BH1750',81:'PCF8563'};let last=null;
const f=(x,d)=>x==null||isNaN(x)?'–':x.toFixed(d);
function draw(id,data,col){const c=$(id),r=devicePixelRatio||1,w=c.clientWidth,h=c.clientHeight;c.width=w*r;c.height=h*r;
 const g=c.getContext('2d');g.scale(r,r);const v=data.filter(x=>x!=null);if(v.length<2)return;
 let mn=Math.min(...v),mx=Math.max(...v);if(mx-mn<1e-3){mx+=.5;mn-=.5}
 g.strokeStyle=col;g.lineWidth=1.5;g.beginPath();let s=0;
 data.forEach((x,i)=>{if(x==null){s=0;return}const X=i/(data.length-1)*w,Y=h-4-(x-mn)/(mx-mn)*(h-8);s?g.lineTo(X,Y):g.moveTo(X,Y);s=1});g.stroke();
 g.fillStyle='#8a96a6';g.font='10px system-ui';g.fillText(mx.toFixed(1),2,10);g.fillText(mn.toFixed(1),2,h-2)}
function dew(t,h){const a=17.62,b=243.12,y=Math.log(h/100)+a*t/(b+t);return b*y/(a-y)}
function pct(v){const p=[[4.2,100],[4.0,85],[3.9,75],[3.8,60],[3.7,45],[3.6,25],[3.5,10],[3.3,0]];
 if(v>=4.2)return 100;for(let i=1;i<p.length;i++)if(v>=p[i][0])return p[i][1]+(v-p[i][0])/(p[i-1][0]-p[i][0])*(p[i-1][1]-p[i][1]);return 0}
async function poll(){try{const s=await (await fetch('/api/status')).json();last=s;
 $('t').textContent=f(s.temp,2);$('h').textContent=f(s.hum,1);$('l').textContent=f(s.lux,1);$('v').textContent=f(s.vbat,3);
 $('dp').textContent=s.temp!=null?f(dew(s.temp,s.hum),1)+' °C':'–';
 $('vp').textContent=s.vbat==null?'–':s.vbat<2.5?'no battery?':Math.round(pct(s.vbat))+' %';
 $('rtc').textContent=s.rtc||'not found';$('rv').innerHTML=s.rtcValid?'<span class=ok>valid</span>':'<span class=bad>lost (set time)</span>';
 if(s.rtcEpoch){const b=Date.now()/1000-new Date().getTimezoneOffset()*60;$('dr').textContent=(s.rtcEpoch-b).toFixed(0)+' s'}
 $('ip').innerHTML=s.intLow?'<span class=wn>LOW (asserted)</span>':'HIGH (idle)';
 $('tm').textContent=s.timerOn?s.timerVal+(s.timerMin?' min':' s')+' left':'off';$('ic').textContent=s.intCount;
 $('c2').textContent='0x'+s.ctrl2.toString(16).padStart(2,'0')+' (TIE='+(s.ctrl2&1)+' TF='+(s.ctrl2>>2&1)+')';
 $('pw').innerHTML=s.power?'<span class=ok>ON</span>':'<span class=wn>OFF</span>';
 $('wk').textContent=s.wake;$('bc').textContent=s.boots;$('sn').textContent=s.shtSerial||'–';
 $('i2c').innerHTML=s.i2c.map(a=>'<div class=row><span class=mono>0x'+a.toString(16).padStart(2,'0')+'</span><span>'+(KN[a]||'unknown')+'</span></div>').join('')||'<div class=bad>no devices</div>';
 $('up').textContent=Math.floor(s.uptime/60)+' min '+s.uptime%60+' s';$('hp').textContent=(s.heap/1024).toFixed(1)+' kB';
 $('ctmp').textContent=f(s.cpuTemp,1)+' °C';$('nw').textContent=s.net;$('ipa').textContent=s.ip;$('rs').textContent=s.rssi==null?'–':s.rssi+' dBm';$('nt').innerHTML=s.ntp?'<span class=ok>yes</span>':'no';$('er').textContent=s.errors;
 $('msg').textContent='updated '+new Date().toLocaleTimeString();
 const hs=await (await fetch('/api/history')).json();
 draw('ct',hs.t,'#e5834b');draw('ch',hs.h,'#4b9be5');draw('cl',hs.l,'#e5c84b');draw('cv',hs.v,'#3fb68b');
}catch(e){$('msg').textContent='offline'}}
async function act(u){$('msg').textContent='…';const r=await fetch(u);$('msg').textContent=await r.text();poll()}
function sync(){const e=Math.floor(Date.now()/1000)-new Date().getTimezoneOffset()*60;act('/api/rtc?epoch='+e)}
setInterval(()=>{$('bt').textContent=new Date().toLocaleString('sv')},1000);
setInterval(poll,2000);poll();
</script></body></html>)HTML";

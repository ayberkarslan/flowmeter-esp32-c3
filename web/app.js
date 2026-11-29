'use strict';
const $=id=>document.getElementById(id);
let state=null,online=false,busy=false,socket=null,lastSeen=0,lastBoot=null,lastSequence=null,retryTimer;
let primary=1,secondary=2,volume=0;
let clockPending=false,lastClockAttempt=-60000,clockBoot=null;
const rates=[{unit:'L/sn',factor:1/60},{unit:'L/dk',factor:1},{unit:'L/sa',factor:60}];
const volumes=[{unit:'L',factor:1,digits:3},{unit:'mL',factor:1000,digits:1},{unit:'m³',factor:.001,digits:6}];
try{const saved=JSON.parse(localStorage.getItem('units'));if(saved){primary=saved.primary%3;secondary=saved.secondary%3;volume=saved.volume%3;if([primary,secondary,volume].some(n=>!Number.isInteger(n)||n<0))throw Error();}}catch{primary=1;secondary=2;volume=0;}
const history=[];
const fmt=(n,d=2)=>Number(n).toLocaleString('tr-TR',{minimumFractionDigits:d,maximumFractionDigits:d});
const bytes=n=>n>=1048576?fmt(n/1048576,2)+' MB':fmt(n/1024,1)+' KB';
const duration=ms=>{const n=Math.floor(ms/1000);return[Math.floor(n/3600),Math.floor(n/60)%60,n%60].map(v=>String(v).padStart(2,'0')).join(':');};
function error(text){$('error').textContent=text;$('error').hidden=!text;}
async function request(url,data){const c=new AbortController(),t=setTimeout(()=>c.abort(),15000);try{const r=await fetch(url,{method:data?'POST':'GET',body:data?new URLSearchParams(data):undefined,signal:c.signal,cache:'no-store'});const body=await r.json();if(!r.ok)throw Error(body.error||'İşlem tamamlanamadı.');return body;}finally{clearTimeout(t);}}
function controls(){const off=!online||busy||!state||!state.ready;$('record').disabled=off||!state.storage_ready;$('record').textContent=state?.recording?'Durdur':'Kayıt al';$('label').disabled=off||state.recording;$('save').disabled=off||state.recording;$('download').setAttribute('aria-disabled',String(off||!state.has_record));}
function values(){
 const source=window.RecordBrowser?.point()||state;if(!source)return;
 $('flow-unit').textContent=rates[primary].unit;$('rate-unit').textContent=rates[secondary].unit;$('volume-unit').textContent=volumes[volume].unit;$('chart-unit').textContent=rates[primary].unit;
 if(source.empty){for(const id of ['flow','hour','volume','hz','pulses'])$(id).textContent='—';$('range').hidden=true;return;}
 $('flow').textContent=fmt(source.flow_l_min*rates[primary].factor,primary===0?3:2);$('hour').textContent=fmt(source.flow_l_min*rates[secondary].factor,secondary===0?3:1);$('volume').textContent=fmt(source.total_l*volumes[volume].factor,volumes[volume].digits);$('hz').textContent=fmt(source.hz,1);$('pulses').textContent=fmt(source.pulses,0);
 $('range').hidden=!(source.hz>0&&(source.flow_l_min*60<400||source.flow_l_min*60>5000));
}
function draw(){if(window.RecordBrowser?.draw())return;const canvas=$('chart'),w=canvas.clientWidth,h=canvas.clientHeight;if(!w||!h)return;const ratio=devicePixelRatio||1;canvas.width=Math.round(w*ratio);canvas.height=Math.round(h*ratio);const c=canvas.getContext('2d');c.scale(ratio,ratio);const factor=rates[primary].factor;const max=Math.max(1,...history.map(p=>p.flow*factor))*1.1;const top=10,bottom=h-18,left=36;c.font='10px monospace';c.fillStyle='#fff';c.strokeStyle='#fff';c.setLineDash([1,7]);for(let i=0;i<4;i++){const y=top+i*(bottom-top)/3;c.beginPath();c.moveTo(left,y);c.lineTo(w,y);c.stroke();c.fillText((max*(1-i/3)).toFixed(max<3?1:0),0,y+3);}if(history.length){const end=history[history.length-1].time;c.strokeStyle='#fff';c.setLineDash(online?[]:[4,6]);c.lineWidth=1.5;c.beginPath();history.forEach((p,i)=>{const x=left+(1-(end-p.time)/20000)*(w-left-2),y=bottom-p.flow*factor/max*(bottom-top);if(!i||p.gap)c.moveTo(x,y);else c.lineTo(x,y);});c.stroke();}c.fillStyle='#fff';c.fillText('−20 sn',left,h-2);c.fillText('şimdi',w-32,h-2);}
function units(){values();draw();try{localStorage.setItem('units',JSON.stringify({primary,secondary,volume}));}catch{}}
$('flow-toggle').onclick=()=>{primary=(primary+1)%3;units();};$('rate-toggle').onclick=()=>{secondary=(secondary+1)%3;units();};$('volume-toggle').onclick=()=>{volume=(volume+1)%3;units();};
function render(s){if(state&&s.boot_id===lastBoot&&s.sequence<lastSequence)return;if(s.boot_id!==lastBoot){history.length=0;lastSequence=null;lastBoot=s.boot_id;}
 const gap=!online||performance.now()-lastSeen>1000;if(s.sequence!==lastSequence){history.push({time:s.uptime_ms,flow:s.flow_l_min,gap});while(history.length>1&&s.uptime_ms-history[0].time>20000)history.shift();lastSequence=s.sequence;}
 state=s;online=true;lastSeen=performance.now();$('connection').textContent=s.ready?(s.transport==='usb'?'USB bağlı':'Wi-Fi bağlı'):'Hazırlanıyor';$('dot').className='live';values();$('duration').textContent=duration(s.record_ms);$('samples').textContent=fmt(s.samples,0);$('rec-pulses').textContent=fmt(s.record_pulses,0);$('size').textContent=bytes(s.log_bytes);$('rec-text').textContent=s.recording?(s.recovered?'Kayıt devam ediyor':'Kaydediliyor'):s.has_record?'Kaydedildi':'Hazır';$('rec-dot').className=s.recording?'active':'';$('memory-bar').style.width=Math.min(100,s.total_bytes/s.log_limit*100)+'%';$('download').href='/api/record/download?id='+s.file_id;$('download').title=s.file_name||'Son kaydı indir';if(s.error)error(s.error);if(s.pc_backup_error)error(s.pc_backup_error);
 $('clock-status').textContent=s.time_synced?'Saat eşitlendi · UTC':'Takvim saati bekliyor · süre kaydediliyor';
 $('pulse-pin').textContent=s.pulse_pin??1;
 $('backup-status').hidden=!s.pc_backup_dir;$('backup-status').textContent=s.pc_backup_dir?'PC yedeği: '+s.pc_backup_dir:'';
 $('usb-mode').hidden=s.transport==='usb';controls();draw();
 if(s.transport!=='usb' && !clockPending && (clockBoot!==s.boot_id || performance.now()-lastClockAttempt>60000))syncClock();
}
async function syncClock(force=false){
 if(clockPending)return false;
 if(!force && performance.now()-lastClockAttempt<5000)return false;
 clockPending=true;lastClockAttempt=performance.now();
 try{await request('/api/time',{utc_ms:Date.now()});clockBoot=state?.boot_id;return true;}
 catch{if(force)error('Takvim saati eşitlenemedi; geçen süre cihazda kaydedilmeye devam eder.');return false;}
 finally{clockPending=false;}
}
$('sync-clock').onclick=()=>syncClock(true);
async function command(url,data={}){if(busy)return;busy=true;controls();error('');try{render(await request(url,data));}catch(e){error(e.name==='AbortError'?'Yanıt gecikti. Kayıt durumunu kontrol et; işlem cihaza ulaşmış olabilir.':e.message);}finally{busy=false;controls();}}
$('record').onclick=async()=>{if(!state.recording)await syncClock(true);return command('/api/record/'+(state.recording?'stop':'start'),{label:$('label').value,client_time:new Date().toISOString()});};
$('download').onclick=e=>{if($('download').getAttribute('aria-disabled')==='true')e.preventDefault();};
const modal=$('settings-dialog');$('settings').onclick=()=>{if(state)$('k').value=state.pulses_per_liter;modal.showModal();loadFiles();};$('close-settings').onclick=()=>modal.close();modal.addEventListener('click',e=>{if(e.target===modal){const r=modal.getBoundingClientRect();if(e.clientX<r.left||e.clientX>r.right||e.clientY<r.top||e.clientY>r.bottom)modal.close();}});
$('calibration').onsubmit=async e=>{e.preventDefault();await command('/api/settings',{pulses_per_liter:$('k').value});};
async function loadFiles(){const list=$('files');$('settings-error').hidden=true;try{const files=await request('/api/files');list.replaceChildren();if(!files.length){const p=document.createElement('p');p.textContent='Henüz kayıt yok.';list.append(p);}for(const f of files.sort((a,b)=>b.id-a.id)){const row=document.createElement('div');row.className='file';const a=document.createElement('a');a.href='/api/record/download?id='+f.id+(f.raw?'&raw=1':'');a.textContent=f.name;const small=document.createElement('small');small.textContent=bytes(f.bytes);a.append(small);const del=document.createElement('button');del.textContent='Sil';del.disabled=!!(state?.recording&&state.file_id===f.id);del.onclick=async()=>{if(confirm(f.name+' kalıcı olarak silinsin mi?')){await command('/api/record/delete?id='+f.id,{confirm:'DELETE'});loadFiles();}};row.append(a,del);list.append(row);}}catch(e){$('settings-error').textContent=e.message;$('settings-error').hidden=false;}}
$('refresh-files').onclick=loadFiles;
function connect(){clearTimeout(retryTimer);const scheme=location.protocol==='https:'?'wss:':'ws:';const local=location.hostname==='localhost'||location.hostname==='127.0.0.1';socket=new WebSocket(scheme+'//'+(local?(location.host||location.hostname):location.hostname+':81')+'/telemetry-ws');socket.onmessage=e=>{try{render(JSON.parse(e.data));}catch{}};socket.onclose=()=>{retryTimer=setTimeout(connect,500);};socket.onerror=()=>socket.close();}
let polling=false;async function fallback(){if(!polling&&performance.now()-lastSeen>250){polling=true;try{render(await request('/api/data'));}catch{}finally{polling=false;}}setTimeout(fallback,150);}
setInterval(()=>{if(performance.now()-lastSeen>1200){online=false;$('connection').textContent='Bağlantı yok';$('dot').className='';controls();if(socket?.readyState===WebSocket.OPEN)socket.close();}},250);
window.addEventListener('resize',draw);if(window.ResizeObserver)new ResizeObserver(draw).observe($('chart').parentElement);
draw();connect();fallback();

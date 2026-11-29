/* Shared record reader and graph integration. No manual file upload is required. */
(function(root){
 'use strict';
 function parseRecord(text,{live=false}={}){
  let lines=text.replace(/^\uFEFF/,'').split(/\r?\n/);
  if(live&&!text.endsWith('\n'))lines.pop();
  let columns=null,rows=[],gap=false,missing=false,maximum=0,lastTime=-1,skipped=0;
  for(const line of lines){
   const trimmed=line.trim();if(!trimmed)continue;
   if(trimmed.startsWith('#')){if(/resumed|missing|incomplete/i.test(trimmed)){gap=true;missing=true;}continue;}
   const cells=trimmed.split(',');
   if(!columns){columns=cells.map(v=>v.trim());for(const name of ['elapsed_ms','pulses','flow_l_min','volume_l'])if(!columns.includes(name))throw Error('Kayıtta gereken ölçüm sütunları yok.');continue;}
   const get=name=>cells[columns.indexOf(name)]?.trim();
   const required=['elapsed_ms','pulses','flow_l_min','volume_l'];
   if(cells.length!==columns.length||required.some(name=>get(name)===''||!Number.isFinite(Number(get(name))))){gap=true;missing=true;skipped++;continue;}
   const row={ms:Number(get('elapsed_ms')),pulses:Number(get('pulses')),flow_l_min:Number(get('flow_l_min')),total_l:Number(get('volume_l')),hz:Number(get('hz')||0),utc:get('timestamp_utc')||'',sample:get('sample')||String(rows.length+1),gap};
   if(row.ms<lastTime||row.ms<0||row.pulses<0||row.total_l<0||row.flow_l_min<0){gap=true;missing=true;skipped++;continue;}
   if(rows.length&&Number(row.sample)>Number(rows.at(-1).sample)+1){row.gap=true;missing=true;}
   rows.push(row);maximum=Math.max(maximum,row.flow_l_min);lastTime=row.ms;gap=false;
  }
  if(!rows.length)throw Error('Bu kayıtta henüz ölçüm yok.');
  const last=rows.at(-1);
  return {rows,maximum,liters:last.total_l,durationMs:last.ms,average:last.ms>0?last.total_l*60000/last.ms:0,missing,skipped};
 }
 if(typeof module!=='undefined'&&module.exports)module.exports={parseRecord};
 if(typeof document==='undefined')return;
 const el=id=>document.getElementById(id),canvas=el('chart'),select=el('record-select');
 const local=location.hostname==='localhost'||location.hostname==='127.0.0.1';
 let records=[],active=null,current=null,cursor=0,loading=false,listingPromise=null,controller=null;
 const fmt=(n,d=3)=>n.toLocaleString('tr-TR',{maximumFractionDigits:d});
 function summary(){
  if(!active)return;
  const factor=rates[primary].factor,unit=rates[primary].unit;
  el('record-summary').textContent=`Süre ${fmt(active.durationMs/1000)} sn · Hacim ${fmt(active.liters)} L · Ort. ${fmt(active.average*factor)} ${unit} · Maks. ${fmt(active.maximum*factor)} ${unit}${active.missing?' · Kesinti/eksik aralık var':''}`;
 }
 function setCursor(index){
  if(!active)return;cursor=Math.max(0,Math.min(index,active.rows.length-1));current=active.rows[cursor];
  el('record-point').textContent=`Örnek ${current.sample} · ${fmt(current.ms/1000)} sn`;
  el('record-point').title=current.utc||'Bu örnekte takvim saati eşitlenmemiş.';
  values();draw();
 }
 function live(){
  if(controller)controller.abort();active=current=null;loading=false;select.value='';
  el('reading-title').textContent='Canlı debi';el('record-summary').hidden=true;
  el('record-point').textContent='Debi';el('record-point').title='';el('graph-live').setAttribute('aria-pressed','true');
  canvas.setAttribute('aria-label','Son 20 saniyenin canlı debi grafiği');if(!state){for(const id of ['flow','hour','volume','hz','pulses'])el(id).textContent='—';}else values();draw();
 }
 async function fileText(record,signal){
  const url=local?'/api/pc/record?key='+encodeURIComponent(record.key):'/api/record/download?id='+record.id;
  const response=await fetch(url,{cache:'no-store',signal});
  if(!response.ok){let message='Kayıt okunamadı.';try{message=(await response.json()).error||message;}catch{}throw Error(message);}
  return response.text();
 }
 async function openRecord(record,refresh=false){
  if(!record)return;
  if(controller)controller.abort();controller=new AbortController();const control=controller;
  loading=true;
  if(!refresh){el('record-summary').hidden=false;el('record-summary').textContent='Kayıt açılıyor…';}
  try{
   const parsed=parseRecord(await fileText(record,control.signal),{live:record.kind==='live'});
   if(control!==controller)return;
   const tail=!active||cursor===active.rows.length-1;
   const previousTime=current?.ms;
   active={...parsed,record};el('record-summary').hidden=false;el('reading-title').textContent=record.name;
   el('graph-live').setAttribute('aria-pressed','false');canvas.setAttribute('aria-label',record.name+' debi grafiği');
   select.value=record.record_id;
   let index=parsed.rows.length-1;
   if(refresh&&!tail&&previousTime!==undefined)index=nearest(previousTime);
   summary();setCursor(index);
  }catch(e){
   if(e.name!=='AbortError'&&control===controller){el('record-summary').hidden=false;el('record-summary').textContent=e.message;}
  }finally{if(control===controller)loading=false;}
 }
 function list(){if(listingPromise)return listingPromise;listingPromise=loadList().finally(()=>{listingPromise=null;});return listingPromise;}
 async function loadList(){
  try{
   const response=await fetch(local?'/api/pc/records':'/api/files',{cache:'no-store'});
   if(!response.ok)throw Error(local?'Kayıt listesi açılamadı. USB yardımcısını güncel sürümle yeniden başlat.':'Cihaz kayıtları okunamadı.');
   let entries=await response.json();
   if(!local)entries=entries.filter(f=>!f.raw).sort((a,b)=>b.id-a.id).map(f=>({...f,record_id:String(f.id),version:String(f.bytes),kind:'device'}));
   records=entries;const wanted=active?.record.record_id||select.value;
   select.replaceChildren();const placeholder=document.createElement('option');placeholder.value='';placeholder.textContent=entries.length?'Kayıt seç':(local?'records klasöründe kayıt yok':'Henüz kayıt yok');select.append(placeholder);
   for(const record of entries){const option=document.createElement('option');option.value=record.record_id;option.textContent=record.name+(record.kind==='live'?' · canlı kayıt':'');option.title=record.file_name||record.name;select.append(option);}
   if(wanted&&entries.some(f=>f.record_id===wanted))select.value=wanted;
   if(active&&!loading){const updated=entries.find(f=>f.record_id===active.record.record_id);if(updated&&(updated.key!==active.record.key||updated.version!==active.record.version))await openRecord(updated,true);}
  }catch(e){if(!records.length){select.replaceChildren();const option=document.createElement('option');option.textContent=e.message;option.value='';select.append(option);}}
 }
 function nearest(ms){let low=0,high=active.rows.length-1;while(low<high){const mid=(low+high)>>1;if(active.rows[mid].ms<ms)low=mid+1;else high=mid;}if(low&&Math.abs(active.rows[low-1].ms-ms)<Math.abs(active.rows[low].ms-ms))low--;return low;}
 function inspect(event){if(!active)return;const rect=canvas.getBoundingClientRect();const fraction=Math.max(0,Math.min(1,(event.clientX-rect.left-40)/(rect.width-50)));setCursor(nearest(fraction*Math.max(1,active.durationMs)));}
 function drawArchive(){
  if(!active)return false;
  const w=canvas.clientWidth,h=canvas.clientHeight;if(!w||!h)return true;
  const ratio=devicePixelRatio||1;canvas.width=Math.round(w*ratio);canvas.height=Math.round(h*ratio);
  const c=canvas.getContext('2d');c.scale(ratio,ratio);const left=40,right=w-10,top=12,bottom=Math.max(top+1,h-22);
  const factor=rates[primary].factor,maximum=Math.max(.01,active.maximum*factor)*1.1;
  const x=row=>left+row.ms/Math.max(1,active.durationMs)*(right-left),y=row=>bottom-row.flow_l_min*factor/maximum*(bottom-top);
  c.font='10px monospace';c.fillStyle='#777';c.strokeStyle='#ffffff18';
  for(let i=0;i<4;i++){const yy=top+(bottom-top)*i/3;c.beginPath();c.moveTo(left,yy);c.lineTo(right,yy);c.stroke();c.fillText(fmt(maximum*(1-i/3),maximum<3?2:1),0,yy+3);}
  // Keep bucket minima/maxima so single-sample peaks remain visible in long recordings.
  const stride=Math.max(1,Math.floor(active.rows.length/Math.max(1,w)));
  c.beginPath();c.strokeStyle='#eee';c.lineWidth=1.3;let started=false;
  for(let i=0;i<active.rows.length;i+=stride){
   const end=Math.min(i+stride,active.rows.length);let min=i,max=i,gap=false;
   for(let j=i;j<end;j++){if(active.rows[j].flow_l_min<active.rows[min].flow_l_min)min=j;if(active.rows[j].flow_l_min>active.rows[max].flow_l_min)max=j;gap=gap||active.rows[j].gap;}
   const chosen=[...new Set([i,min,max,end-1])].sort((a,b)=>a-b);
   for(const j of chosen){const row=active.rows[j];if(!started||gap||row.gap){c.moveTo(x(row),y(row));started=true;gap=false;}else c.lineTo(x(row),y(row));}
  }
  c.stroke();if(current){c.strokeStyle='#8ea7b8';c.beginPath();c.moveTo(x(current),top);c.lineTo(x(current),bottom);c.stroke();c.fillStyle='#fff';c.beginPath();c.arc(x(current),y(current),3,0,Math.PI*2);c.fill();}
  c.fillStyle='#777';c.fillText('0 sn',left,h-3);const label=fmt(active.durationMs/1000)+' sn';c.fillText(label,Math.max(left,right-label.length*6),h-3);summary();return true;
 }
 root.RecordBrowser={point:()=>current,draw:drawArchive,refresh:list};
 select.onchange=()=>{const record=records.find(f=>f.record_id===select.value);return record?openRecord(record):live();};
 el('graph-live').onclick=live;el('records-refresh').onclick=list;
 canvas.tabIndex=0;canvas.addEventListener('pointermove',inspect);canvas.addEventListener('pointerdown',inspect);
 canvas.addEventListener('keydown',e=>{if(!active)return;if(e.key==='ArrowLeft'){e.preventDefault();setCursor(cursor-1);}if(e.key==='ArrowRight'){e.preventDefault();setCursor(cursor+1);}if(e.key==='Home'){e.preventDefault();setCursor(0);}if(e.key==='End'){e.preventDefault();setCursor(active.rows.length-1);}});
 list();setInterval(()=>{if(!document.hidden&&!loading)list();},2000);
})(typeof window==='undefined'?globalThis:window);

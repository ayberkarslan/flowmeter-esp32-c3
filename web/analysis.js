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
 let records=[],active=null,current=null,cursor=0,loading=false,listingPromise=null,controller=null,mode='live',viewTicket=0;
 const emptyPoint={empty:true};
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
 function activate(view){
  mode=view;
  const isLive=view==='live';
  for(const name of ['live','records']){const tab=el('tab-'+name),selected=name===view;tab.setAttribute('aria-selected',String(selected));tab.tabIndex=selected?0:-1;}
  el('view-panel').setAttribute('aria-labelledby','tab-'+view);
  el('record-toolbar').hidden=isLive;
 }
 function live(){
  ++viewTicket;
  if(controller&&loading){controller.abort();controller=null;loading=false;}
  activate('live');el('reading-title').textContent='Canlı debi';el('record-summary').hidden=true;
  el('record-point').textContent='Debi';el('record-point').title='';
  canvas.setAttribute('aria-label','Son 20 saniyenin canlı debi grafiği');if(!state){for(const id of ['flow','hour','volume','hz','pulses'])el(id).textContent='—';}else values();draw();
 }
 async function recordsView(){
  const ticket=++viewTicket;activate('records');
  if(active){el('record-summary').hidden=false;el('reading-title').textContent=active.record.name;select.value=active.record.record_id;canvas.setAttribute('aria-label',active.record.name+' debi grafiği');setCursor(cursor);return;}
  el('reading-title').textContent='Kayıtlar';el('record-summary').hidden=false;el('record-summary').textContent='Kayıtlar getiriliyor…';values();draw();
  await list();if(ticket!==viewTicket||mode!=='records')return;
  const record=records.find(f=>f.record_id===select.value)||records[0];
  if(record)return openRecord(record);
  el('record-summary').textContent='Henüz kayıt yok.';el('record-point').textContent='Debi';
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
   active={...parsed,record};
   select.value=record.record_id;
   let index=parsed.rows.length-1;
   if(refresh&&!tail&&previousTime!==undefined)index=nearest(previousTime);
   cursor=index;if(mode==='records'){el('record-summary').hidden=false;el('reading-title').textContent=record.name;canvas.setAttribute('aria-label',record.name+' debi grafiği');summary();setCursor(index);}
  }catch(e){
   if(e.name!=='AbortError'&&control===controller&&mode==='records'){select.value=active?.record.record_id||'';el('record-summary').hidden=false;el('record-summary').textContent=e.message;error(e.message);}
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
 function inspect(event){if(mode!=='records'||!active)return;const rect=canvas.getBoundingClientRect();const fraction=Math.max(0,Math.min(1,(event.clientX-rect.left-40)/(rect.width-50)));setCursor(nearest(fraction*Math.max(1,active.durationMs)));}
 function drawArchive(){
  if(mode!=='records')return false;
  const w=canvas.clientWidth,h=canvas.clientHeight;if(!w||!h)return true;
  const ratio=devicePixelRatio||1;canvas.width=Math.round(w*ratio);canvas.height=Math.round(h*ratio);
  const c=canvas.getContext('2d');c.scale(ratio,ratio);if(!active)return true;const left=40,right=w-10,top=12,bottom=Math.max(top+1,h-22);
  const factor=rates[primary].factor,maximum=Math.max(.01,active.maximum*factor)*1.1;
  const x=row=>left+row.ms/Math.max(1,active.durationMs)*(right-left),y=row=>bottom-row.flow_l_min*factor/maximum*(bottom-top);
  c.font='10px monospace';c.fillStyle='#fff';c.strokeStyle='#fff';c.setLineDash([1,7]);
  for(let i=0;i<4;i++){const yy=top+(bottom-top)*i/3;c.beginPath();c.moveTo(left,yy);c.lineTo(right,yy);c.stroke();c.fillText(fmt(maximum*(1-i/3),maximum<3?2:1),0,yy+3);}
  // Keep bucket minima/maxima so single-sample peaks remain visible in long recordings.
  const stride=Math.max(1,Math.floor(active.rows.length/Math.max(1,w)));
  c.setLineDash([]);c.beginPath();c.strokeStyle='#fff';c.lineWidth=1.3;let started=false;
  for(let i=0;i<active.rows.length;i+=stride){
   const end=Math.min(i+stride,active.rows.length);let min=i,max=i,gap=false;
   for(let j=i;j<end;j++){if(active.rows[j].flow_l_min<active.rows[min].flow_l_min)min=j;if(active.rows[j].flow_l_min>active.rows[max].flow_l_min)max=j;gap=gap||active.rows[j].gap;}
   const chosen=[...new Set([i,min,max,end-1])].sort((a,b)=>a-b);
   for(const j of chosen){const row=active.rows[j];if(!started||gap||row.gap){c.moveTo(x(row),y(row));started=true;gap=false;}else c.lineTo(x(row),y(row));}
  }
  c.stroke();if(current){c.strokeStyle='#fff';c.setLineDash([3,5]);c.beginPath();c.moveTo(x(current),top);c.lineTo(x(current),bottom);c.stroke();c.setLineDash([]);c.fillStyle='#fff';c.beginPath();c.arc(x(current),y(current),3,0,Math.PI*2);c.fill();}
  c.fillStyle='#fff';c.fillText('0 sn',left,h-3);const label=fmt(active.durationMs/1000)+' sn';c.fillText(label,Math.max(left,right-label.length*6),h-3);summary();return true;
 }
 root.RecordBrowser={point:()=>mode==='records'?(current||emptyPoint):null,draw:drawArchive,refresh:list};
 select.onchange=()=>{++viewTicket;const record=records.find(f=>f.record_id===select.value);if(record){activate('records');return openRecord(record);}};
 el('tab-live').onclick=live;el('tab-records').onclick=recordsView;el('records-refresh').onclick=list;
 for(const name of ['live','records'])el('tab-'+name).addEventListener('keydown',e=>{
  if(!['ArrowLeft','ArrowRight','Home','End'].includes(e.key))return;
  e.preventDefault();const next=e.key==='Home'?'live':e.key==='End'?'records':name==='live'?'records':'live';
  el('tab-'+next).focus();return next==='live'?live():recordsView();
 });
 canvas.tabIndex=0;canvas.addEventListener('pointermove',inspect);canvas.addEventListener('pointerdown',inspect);
 canvas.addEventListener('keydown',e=>{if(mode!=='records'||!active)return;if(e.key==='ArrowLeft'){e.preventDefault();setCursor(cursor-1);}if(e.key==='ArrowRight'){e.preventDefault();setCursor(cursor+1);}if(e.key==='Home'){e.preventDefault();setCursor(0);}if(e.key==='End'){e.preventDefault();setCursor(active.rows.length-1);}});
 list();setInterval(()=>{if(!document.hidden&&!loading)list();},2000);
})(typeof window==='undefined'?globalThis:window);

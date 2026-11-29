(()=>{
 const el=id=>document.getElementById(id),modal=el('analysis-dialog');
 el('analyze').onclick=()=>modal.showModal();el('analysis-close').onclick=()=>modal.close();
 el('analysis-file').onchange=async()=>{
  try{
   const file=el('analysis-file').files[0];if(!file)return;
   const lines=(await file.text()).split(/\r?\n/).filter(l=>l.trim()&&!l.startsWith('#'));
   const columns=lines.shift().split(',');const index=k=>columns.indexOf(k);
   for(const key of ['elapsed_ms','pulses','flow_l_min','volume_l'])if(index(key)<0)throw Error('Bu dosya bir Flowmeter kaydı değil.');
   const rows=lines.map(line=>{const cells=line.split(',');return {ms:Number(cells[index('elapsed_ms')]),flow:Number(cells[index('flow_l_min')]),volume:Number(cells[index('volume_l')])};}).filter(r=>Number.isFinite(r.ms)&&Number.isFinite(r.flow)&&Number.isFinite(r.volume));
   if(!rows.length)throw Error('Dosyada ölçüm yok.');
   const last=rows.at(-1);let maximum=0;for(const row of rows)maximum=Math.max(maximum,row.flow);
   const fmt=n=>n.toLocaleString('tr-TR',{maximumFractionDigits:3});
   el('analysis-summary').textContent=`${rows.length} örnek · Süre ${fmt(last.ms/1000)} sn · Hacim ${fmt(last.volume)} L · Ortalama ${fmt(last.ms>0?last.volume*60000/last.ms:0)} L/dk · En yüksek ${fmt(maximum)} L/dk`;
   const canvas=el('analysis-chart'),w=canvas.clientWidth,h=220,ratio=devicePixelRatio||1;canvas.width=w*ratio;canvas.height=h*ratio;const c=canvas.getContext('2d');c.scale(ratio,ratio);c.strokeStyle='#ddd';c.lineWidth=1.3;c.beginPath();const step=Math.max(1,Math.floor(rows.length/2000));
   for(let i=0;i<rows.length;i+=step){const row=rows[i],x=10+row.ms/Math.max(1,last.ms)*(w-20),y=200-row.flow/Math.max(1,maximum)*180;if(!i)c.moveTo(x,y);else c.lineTo(x,y);}c.stroke();
   c.fillStyle='#aaa';c.font='11px monospace';c.fillText('L/dk',10,12);c.fillText('süre →',w-60,216);
  }catch(e){el('analysis-summary').textContent=e.message;}
 };
})();

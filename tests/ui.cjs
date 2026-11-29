// Execute the real frontend logic with a small DOM/WebSocket harness; no browser required.
const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm');
const html=fs.readFileSync('web/index.html','utf8'),code=fs.readFileSync('web/app.js','utf8');
for(const removed of ['Akışı izle.','TEST KAYDI','storage-setup','TAMAMEN YEREL'])assert(!html.includes(removed));
class Element {
 constructor(){this.textContent='';this.value='';this.style={};this.attrs={};this.children=[];this.clientWidth=800;this.clientHeight=250;this.parentElement={};}
 setAttribute(k,v){this.attrs[k]=v;} getAttribute(k){return this.attrs[k];}
 addEventListener(name,fn){(this.listeners??={})[name]=fn;} getBoundingClientRect(){return{left:0,width:this.clientWidth};} append(...e){this.children.push(...e);} replaceChildren(){this.children=[];}
 focus(){this.focused=true;} showModal(){this.open=true;} close(){this.open=false;}
 getContext(){return new Proxy({},{get:()=>()=>{}});}
}
const elements={};for(const match of html.matchAll(/id="([^"]+)"/g))elements[match[1]]=new Element();
const data={boot_id:'a',uptime_ms:1000,ready:true,storage_ready:true,pulses_per_liter:361,pulses:722,hz:361,flow_l_min:60,total_l:2,sequence:1,recording:false,has_record:false,record_ms:0,record_pulses:0,samples:0,log_bytes:0,total_bytes:0,log_limit:1800000,file_id:0,file_name:'',recovered:false,error:''};
let now=1000,lastSocket;const intervals=[],files=[],requests=[];
class Socket{static OPEN=1;constructor(url){this.url=url;this.readyState=1;lastSocket=this;}close(){this.readyState=3;if(this.onclose)this.onclose();}}
const context=vm.createContext({console,document:{getElementById:id=>{assert(elements[id],`missing ${id}`);return elements[id];},createElement:()=>new Element()},window:{addEventListener(){}},location:{protocol:'http:',hostname:'192.168.4.1'},performance:{now:()=>now},localStorage:{getItem:()=>null,setItem(){}},devicePixelRatio:1,WebSocket:Socket,AbortController,URLSearchParams,ResizeObserver:class{observe(){}},setInterval:f=>intervals.push(f),setTimeout:()=>1,clearTimeout(){},confirm:()=>true,fetch:async(url,options)=>{requests.push({url,body:options.body});
 if(url==='/api/files')return{ok:true,json:async()=>files};
 if(url.startsWith('/api/record/download'))return{ok:true,text:async()=>'sample,elapsed_ms,pulses,hz,flow_l_min,volume_l\n1,100,0,0,0,0\n2,2046,10,49.5231,8.230985,.027701\n3,6897,70,0,0,.193906\n'};
 const body=new URLSearchParams(options.body);
 if(url.endsWith('/start')){data.recording=true;data.has_record=true;data.file_id++;data.file_name=body.get('label')+'-'+data.file_id+'.txt';files.push({id:data.file_id,name:data.file_name,bytes:200});}
 if(url.endsWith('/stop'))data.recording=false;
 if(url.endsWith('/settings'))data.pulses_per_liter=Number(body.get('pulses_per_liter'));
 return{ok:true,json:async()=>({...data})};
}});
function feed(){lastSocket.onmessage({data:JSON.stringify(data)});}
(async()=>{
 vm.runInContext(code,context);vm.runInContext(fs.readFileSync('web/analysis.js','utf8'),context);feed();assert.equal(elements.record.disabled,false);assert.equal(elements.flow.textContent,'60,00');
 await elements['tab-records'].onclick();assert.equal(elements['tab-records'].getAttribute('aria-selected'),'true');assert.equal(elements.flow.textContent,'—');assert.equal(elements['record-toolbar'].hidden,false);
 elements['tab-live'].onclick();assert.equal(elements.flow.textContent,'60,00');assert.equal(elements['record-toolbar'].hidden,true);
 elements['flow-toggle'].onclick();assert.equal(elements['flow-unit'].textContent,'L/sa');assert.equal(elements.flow.textContent,'3.600,00');
 elements['volume-toggle'].onclick();assert.equal(elements['volume-unit'].textContent,'mL');assert.equal(elements.volume.textContent,'2.000,0');
 elements.label.value='su';await elements.record.onclick();assert(data.recording);assert.equal(elements.record.textContent,'Durdur');assert.equal(elements.download.getAttribute('aria-disabled'),'false');
 await elements.record.onclick();assert(!data.recording);await elements.record.onclick();assert.equal(files.length,2);assert.notEqual(files[0].name,files[1].name);
 for(let i=0;i<20;i++){now+=50;data.uptime_ms+=50;data.sequence++;feed();}assert.equal(vm.runInContext('history.length',context),21);
 now+=1400;intervals.forEach(f=>f());assert(elements.record.disabled);assert.equal(elements.connection.textContent,'Bağlantı yok');feed();assert(!elements.record.disabled);
 assert(requests.some(r=>r.url==='/api/time'));
 data.transport='usb';data.time_synced=true;data.pulse_pin=1;feed();assert.equal(elements.connection.textContent,'USB bağlı');assert.equal(elements['pulse-pin'].textContent,1);
 elements.settings.onclick();assert(elements['settings-dialog'].open);elements['close-settings'].onclick();assert(!elements['settings-dialog'].open);
 await context.window.RecordBrowser.refresh();await elements['tab-records'].onclick();assert.equal(elements['record-select'].value,'2');
 elements['record-select'].value='1';await elements['record-select'].onchange();
 assert.equal(context.window.RecordBrowser.point().pulses,70);assert.equal(elements.pulses.textContent,'70');
 assert(elements['record-summary'].textContent.includes('Ort.'));assert(elements['reading-title'].textContent.includes('su'));
 data.sequence++;feed();assert.equal(elements.pulses.textContent,'70');
 elements.chart.listeners.pointermove({clientX:40+2046/6897*750});assert.equal(elements.pulses.textContent,'10');
 elements['tab-live'].onclick();assert.equal(context.window.RecordBrowser.point(),null);assert.equal(elements.pulses.textContent,'722');
 assert.equal(elements['tab-live'].getAttribute('aria-selected'),'true');assert.equal(elements['view-panel'].getAttribute('aria-labelledby'),'tab-live');
 await elements['tab-live'].listeners.keydown({key:'ArrowRight',preventDefault(){}});
 assert.equal(elements['tab-records'].getAttribute('aria-selected'),'true');assert.equal(elements['record-select'].value,'1');assert.equal(elements.pulses.textContent,'10');
 assert.equal(elements['view-panel'].getAttribute('aria-labelledby'),'tab-records');assert.equal(elements['tab-records'].tabIndex,0);assert.equal(elements['tab-live'].tabIndex,-1);
 elements['tab-records'].listeners.keydown({key:'Home',preventDefault(){}});assert.equal(elements.pulses.textContent,'722');
 assert(!html.includes('type="file"'));
 console.log('frontend checks passed: units, start/stop, unique names, 20 Hz, stale data, settings, remembered tabs and keyboard navigation');
})().catch(e=>{console.error(e);process.exitCode=1;});

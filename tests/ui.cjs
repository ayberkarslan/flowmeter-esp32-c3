// Browser checks use mocked API responses, not a physical ESP.
const {chromium} = require(process.env.PLAYWRIGHT_MODULE || 'playwright');
const assert = require('node:assert/strict');
const path = require('node:path');
require('node:fs').mkdirSync(path.join(__dirname,'../artifacts'),{recursive:true});
(async () => {
 const browser = await chromium.launch({executablePath:process.env.CHROME_BIN || '/usr/bin/google-chrome-stable',headless:true,args:['--no-sandbox']});
 try {
 const page = await browser.newPage({viewport:{width:1280,height:900}});
 const errors=[]; page.on('pageerror', e=>errors.push(e.message));
 let offline=false;
 const s={uptime_ms:1000,pulses_per_liter:361,pulses:361,hz:361,flow_l_min:60,total_l:1,recording:false,record_ms:0,record_pulses:0,samples:0,log_bytes:0,log_limit:1800000,storage_ready:false,has_record:false,error:''};
 await page.route('**/*',async route=>{
   const requested = new URL(route.request().url());
   if (!requested.pathname.startsWith('/api/')) {
     const fs = require('node:fs');
     const name = requested.pathname === '/' ? '/index.html' : requested.pathname;
     const types = {'.html':'text/html','.js':'application/javascript','.css':'text/css','.ttf':'font/ttf'};
     return route.fulfill({body:fs.readFileSync(path.join(__dirname,'../web',name)),contentType:types[path.extname(name)] || 'application/octet-stream'});
   }
   if(offline) return route.abort();
   const url=new URL(route.request().url());
   if(url.pathname.endsWith('/init')) s.storage_ready=true;
   if(url.pathname.endsWith('/start')) {s.recording=true;s.has_record=true;s.log_bytes=320;}
   if(url.pathname.endsWith('/stop')) {s.recording=false;s.samples=2;s.record_ms=1200;}
   if(url.pathname.endsWith('/delete')) {s.has_record=false;s.log_bytes=0;}
   if(url.pathname.endsWith('/settings')) s.pulses_per_liter=Number(new URLSearchParams(route.request().postData()).get('pulses_per_liter'));
   if(url.pathname.endsWith('/download')) return route.fulfill({status:200,headers:{'Content-Disposition':'attachment; filename=flowmeter.txt'},contentType:'text/plain',body:'sample,elapsed_ms,pulses,hz,flow_l_min,volume_l\n1,1000,361,361,60,1\n'});
   s.uptime_ms+=1000;
   return route.fulfill({json:{...s}});
 });
 await page.goto('http://127.0.0.1:8765');
 await page.waitForFunction(()=>document.getElementById('connection').textContent.includes('BAĞLI'));
 assert.equal(await page.locator('#storage-setup').isVisible(),true);
 page.on('dialog',d=>d.accept());
 await page.locator('#init').click();
 await page.locator('#record').click();
 await page.waitForFunction(()=>document.getElementById('record').textContent==='KAYDI DURDUR');
 await page.reload();
 await page.waitForFunction(()=>document.getElementById('record').textContent==='KAYDI DURDUR');
 assert.equal(await page.locator('#delete').isDisabled(),true);
 await page.locator('#record').click();
 await page.waitForFunction(()=>document.getElementById('download').getAttribute('aria-disabled')==='false');
 const downloadEvent=page.waitForEvent('download'); await page.locator('#download').click();
 assert.equal((await downloadEvent).suggestedFilename(),'flowmeter.txt');
 await page.screenshot({path:'artifacts/dashboard.png',fullPage:true});
 await page.setViewportSize({width:390,height:844});
 await page.screenshot({path:'artifacts/mobile.png',fullPage:true});
 assert.equal(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),true);
 await page.locator('#delete').click();
 await page.waitForFunction(()=>!document.getElementById('record').disabled);
 offline=true;
 await page.waitForFunction(()=>document.getElementById('connection').textContent.includes('KOPTU'));
 assert.equal(await page.locator('#record').isDisabled(),true);
 offline=false;
 await page.waitForFunction(()=>document.getElementById('connection').textContent.includes('BAĞLI'));
 assert.deepEqual(errors,[]);
 console.log('ui checks passed: init, start, reload, stop, download, delete, mobile, reconnect');
 } finally {await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});

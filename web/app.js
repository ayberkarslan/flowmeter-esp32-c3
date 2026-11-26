'use strict';
const $ = id => document.getElementById(id);
let state = null, online = false, busy = false, lastUptime = null;
const history = [];
const fmt = (v, digits = 2) => Number(v).toLocaleString('tr-TR', { minimumFractionDigits: digits, maximumFractionDigits: digits });
const duration = ms => { const s = Math.floor(ms / 1000); return [Math.floor(s / 3600), Math.floor(s / 60) % 60, s % 60].map(n => String(n).padStart(2, '0')).join(':'); };
function error(message) { $('error').textContent = message; $('error').hidden = !message; }
async function request(path, data) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), 8000);
  try {
    const res = await fetch(path, { method: data ? 'POST' : 'GET', body: data ? new URLSearchParams(data) : undefined, cache: 'no-store', signal: controller.signal });
    const body = await res.json();
    if (!res.ok) throw new Error(body.error || 'İşlem tamamlanamadı.');
    return body;
  } finally { clearTimeout(timer); }
}
function controls() {
  const off = !online || busy || !state;
  $('record').disabled = off || !state.storage_ready || (state.has_record && !state.recording);
  $('download').setAttribute('aria-disabled', String(off || state.recording || !state.has_record));
  $('delete').disabled = off || state.recording || !state.has_record;
  $('save').disabled = off || state.recording;
  $('label').disabled = off || state.recording || state.has_record;
  $('init').disabled = off;
}
function draw() {
  const canvas = $('chart'), ratio = devicePixelRatio || 1;
  const w = canvas.clientWidth, h = canvas.clientHeight;
  canvas.width = Math.round(w * ratio); canvas.height = Math.round(h * ratio);
  const c = canvas.getContext('2d'); c.scale(ratio, ratio);
  const max = Math.max(10, ...history.map(p => p.value));
  c.font = '10px monospace'; c.strokeStyle = '#ffffff18'; c.fillStyle = '#777';
  for (let i = 0; i <= 4; i++) { const y = 12 + i * (h - 32) / 4; c.beginPath(); c.moveTo(34, y); c.lineTo(w, y); c.stroke(); c.fillText((max * (1 - i / 4)).toFixed(0), 0, y + 3); }
  c.strokeStyle = online ? '#eee' : '#555'; c.lineWidth = 1.5; c.beginPath();
  history.forEach((p, i) => { const x = 34 + i / 59 * (w - 36), y = 12 + (1 - p.value / max) * (h - 32); if (!i || p.gap) c.moveTo(x,y); else c.lineTo(x,y); }); c.stroke();
  if (!history.length) { c.fillStyle = '#777'; c.fillText('ÖLÇÜM BEKLENİYOR', 48, h / 2); }
}
function render(s) {
  if (lastUptime !== null && s.uptime_ms < lastUptime) history.length = 0;
  if (lastUptime === null || s.uptime_ms - lastUptime >= 900 || s.uptime_ms < lastUptime) {
    history.push({value: s.flow_l_min, gap: !online || (lastUptime !== null && s.uptime_ms - lastUptime > 3000)});
    if (history.length > 60) history.shift(); lastUptime = s.uptime_ms;
  }
  state = s; online = true;
  $('connection').textContent = 'ESP32 KABLOSUZ BAĞLI'; $('dot').className = 'live';
  $('signal').textContent = s.hz > 0 ? 'PULSE ALINIYOR' : 'PULSE YOK / AKIŞ VE BAĞLANTIYI KONTROL ET';
  $('flow').textContent = fmt(s.flow_l_min); $('hour').textContent = fmt(s.flow_l_min * 60, 1);
  $('volume').textContent = fmt(s.total_l, 3); $('hz').textContent = fmt(s.hz, 1); $('pulses').textContent = fmt(s.pulses, 0);
  $('duration').textContent = duration(s.record_ms); $('samples').textContent = fmt(s.samples, 0);
  $('rec-pulses').textContent = fmt(s.record_pulses, 0); $('size').textContent = fmt(s.log_bytes / 1024, 1) + ' KB';
  $('record').textContent = s.recording ? 'KAYDI DURDUR' : 'KAYIT BAŞLAT';
  $('rec-state').textContent = s.recording ? 'KAYIT DEVAM EDİYOR' : s.has_record ? 'KAYIT HAFIZADA / İNDİRİLEBİLİR' : 'YENİ TESTE HAZIR';
  $('rec-dot').className = s.recording ? 'active' : '';
  $('storage-setup').hidden = s.storage_ready;
  $('memory-bar').style.width = Math.min(100, 100 * s.log_bytes / s.log_limit) + '%';
  if (document.activeElement !== $('k')) $('k').value = s.pulses_per_liter;
  $('range').textContent = s.hz && (s.flow_l_min * 60 < 400 || s.flow_l_min * 60 > 5000) ? 'Katalog ölçüm aralığı dışında (400–5000 L/sa). Debi doğruluğu garanti edilmez.' : 'Ölçüm aralığı: 400–5000 L/sa. Sıfır pulse, sensör bağlantısını doğrulamaz.';
  if (s.error) error(s.error);
  controls(); draw();
}
async function command(path, data = {}) {
  if (busy) return; busy = true; controls(); error('');
  try { render(await request(path, data)); } catch(e) { error(e.name === 'AbortError' ? 'İstek zaman aşımına uğradı. Durumu kontrol et; komut cihaza ulaşmış olabilir.' : e.message); }
  finally { busy = false; controls(); }
}
$('record').onclick = () => command('/api/record/' + (state.recording ? 'stop' : 'start'), {label: $('label').value, client_time: new Date().toISOString()});
$('delete').onclick = () => { if (confirm('Hafızadaki kayıt silinecek. Önce indirdiğinden emin misin?')) command('/api/record/delete', {confirm:'DELETE'}); };
$('init').onclick = () => { if (confirm('Kayıt alanı biçimlendirilecek. Varsa eski kayıt silinir. Devam?')) command('/api/storage/init', {confirm:'FORMAT'}); };
$('calibration').onsubmit = e => { e.preventDefault(); command('/api/settings', {pulses_per_liter:$('k').value}); };
$('download').onclick = e => { if ($('download').getAttribute('aria-disabled') === 'true') e.preventDefault(); };
window.addEventListener('resize', draw);
async function poll() {
  try { if (!busy) render(await request('/api/data')); }
  catch { online = false; $('connection').textContent = 'BAĞLANTI KOPTU / YENİDEN DENENİYOR'; $('dot').className = ''; $('signal').textContent = 'SON DEĞERLER GÜNCEL DEĞİL'; controls(); draw(); }
  finally { setTimeout(poll, 1000); }
}
draw(); poll();

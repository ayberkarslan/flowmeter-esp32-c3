#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include "config.h"
#include "measurement.h"
#include "web_page.h"

WebServer server(80);
DNSServer dns;
Preferences prefs;
File logFile;
bool fsReady = false, recording = false;
double k = Config::PULSES_PER_LITER;
String fault;
uint32_t bootId = 0;
bool apStarted = false;
int64_t healthAt = 0;
portMUX_TYPE pulseMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t pulseCounter = 0, lastEdge = 0;
uint32_t previousCounter = 0, recordCounter = 0, samples = 0;
uint64_t totalPulses = 0, recordPulses = 0, recordElapsed = 0;
int64_t sampleAt = 0, recordAt = 0, recordSampleAt = 0;
Measurement live = {};

void IRAM_ATTR onPulse() {
  uint32_t now = micros();
  portENTER_CRITICAL_ISR(&pulseMux);
  if (uint32_t(now - lastEdge) >= Config::MIN_PULSE_US) {
    ++pulseCounter;
    lastEdge = now;
  }
  portEXIT_CRITICAL_ISR(&pulseMux);
}
uint32_t counter() {
  portENTER_CRITICAL(&pulseMux);
  uint32_t value = pulseCounter;
  portEXIT_CRITICAL(&pulseMux);
  return value;
}
String number(uint64_t n) { char b[24]; snprintf(b, sizeof(b), "%llu", (unsigned long long)n); return b; }
void replyError(int code, const String &message) {
  server.send(code, "application/json", "{\"error\":\"" + message + "\"}");
}
void recover() {
  if (!fsReady || !LittleFS.exists(Config::LOG_PATH)) return;
  File f = LittleFS.open(Config::LOG_PATH, "r");
  if (!f) return;
  size_t size = f.size();
  if (size > 512) f.seek(size - 512);
  while (f.available()) {
    String line = f.readStringUntil('\n');
    unsigned long n; unsigned long long ms, pulses;
    if (sscanf(line.c_str(), "%lu,%llu,%llu,", &n, &ms, &pulses) == 3) {
      samples = n; recordElapsed = ms; recordPulses = pulses;
    }
  }
  f.close();
}
void status() {
  size_t bytes = 0;
  if (recording) bytes = logFile.size();
  else if (fsReady) { File f = LittleFS.open(Config::LOG_PATH, "r"); if (f) { bytes = f.size(); f.close(); } }
  String s; s.reserve(900);
  s = "{\"model\":\"DGTT-015S\",\"boot_id\":\"" + String((uint32_t)ESP.getEfuseMac(), HEX) + "-" + String(bootId) + "\"";
  s += ",\"uptime_ms\":" + number(esp_timer_get_time()/1000);
  s += ",\"pulse_pin\":4,\"pulses_per_liter\":" + String(k, 4);
  s += ",\"pulses\":" + number(totalPulses) + ",\"hz\":" + String(live.hz, 3);
  s += ",\"flow_l_min\":" + String(live.litersPerMinute, 4) + ",\"total_l\":" + String(live.liters, 5);
  s += ",\"recording\":" + String(recording ? "true" : "false");
  s += ",\"record_ms\":" + number(recording ? (esp_timer_get_time()-recordAt)/1000 : recordElapsed);
  s += ",\"record_pulses\":" + number(recordPulses) + ",\"samples\":" + String(samples);
  s += ",\"log_bytes\":" + String(bytes) + ",\"log_limit\":" + String(Config::MAX_LOG_BYTES);
  s += ",\"storage_ready\":" + String(fsReady ? "true" : "false");
  s += ",\"has_record\":" + String(fsReady && LittleFS.exists(Config::LOG_PATH) ? "true" : "false");
  s += ",\"clients\":" + String(WiFi.softAPgetStationNum()) + ",\"error\":\"" + fault + "\"}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", s);
}
void finish(const String &reason) {
  if (logFile) { logFile.flush(); logFile.close(); }
  recording = false;
  fault = reason;
}
void writeSample(int64_t now) {
  uint32_t count = counter();
  recordPulses += uint32_t(count - recordCounter);
  Measurement m = measure(uint32_t(count-recordCounter), recordPulses, now-recordSampleAt, k);
  recordCounter = count; recordSampleAt = now;
  recordElapsed = (now-recordAt)/1000;
  char line[180];
  int len = snprintf(line, sizeof(line), "%lu,%llu,%llu,%.3f,%.5f,%.6f\n", (unsigned long)(samples+1),
    (unsigned long long)recordElapsed, (unsigned long long)recordPulses, m.hz, m.litersPerMinute, m.liters);
  if (logFile.size() + len > Config::MAX_LOG_BYTES) { finish("Storage limit reached; recording stopped."); return; }
  if (logFile.write((const uint8_t*)line, len) != size_t(len)) { finish("Write failed; recording stopped."); return; }
  ++samples;
  logFile.flush();
}
void setupRoutes() {
  server.on("/", HTTP_GET, [] {
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, "text/html; charset=utf-8", (const char*)WEB_PAGE, sizeof(WEB_PAGE));
  });
  server.on("/api/data", HTTP_GET, status);
  server.on("/api/server-info", HTTP_GET, [] { server.send(200,"application/json", "{\"ip\":\"192.168.4.1\",\"port\":80,\"url\":\"http://192.168.4.1\"}"); });
  server.on("/api/storage/init", HTTP_POST, [] {
    if (fsReady) { status(); return; }
    if (server.arg("confirm") != "FORMAT") { replyError(400,"Initialization confirmation required."); return; }
    fsReady = LittleFS.format() && LittleFS.begin(false);
    if (!fsReady) { replyError(500,"Storage initialization failed."); return; }
    fault = ""; status();
  });
  server.on("/api/record/start", HTTP_POST, [] {
    if (recording) { status(); return; }
    if (!fsReady) { replyError(503,"Initialize storage first."); return; }
    if (LittleFS.exists(Config::LOG_PATH)) { replyError(409,"Download and delete the previous recording first."); return; }
    String label = server.arg("label");
    String stamp = server.arg("client_time");
    if (label.length()>64 || stamp.length()>32 || label.indexOf('\n')>=0 || label.indexOf('\r')>=0 || stamp.indexOf('\n')>=0 || stamp.indexOf('\r')>=0) { replyError(400,"Invalid recording label or time."); return; }
    logFile = LittleFS.open(Config::TEMP_PATH,"w");
    if (!logFile) { replyError(500,"Cannot create recording."); return; }
    String header = "# flowmeter / DGTT-015S\n# label=" + label + "\n# client_time=" + stamp + "\n# time_source=browser (unverified); elapsed time is monotonic\n# pulses_per_liter=" + String(k,6) + "\n# gpio=4; edge=falling; filter_us=100\nsample,elapsed_ms,pulses,hz,flow_l_min,volume_l\n";
    bool ok = logFile.print(header) == header.length();
    logFile.close();
    if (!ok || !LittleFS.rename(Config::TEMP_PATH,Config::LOG_PATH)) { replyError(500,"Cannot initialize recording."); return; }
    logFile = LittleFS.open(Config::LOG_PATH,"a");
    if (!logFile) { replyError(500,"Cannot open recording."); return; }
    samples=0; recordPulses=0; recordElapsed=0; recordCounter=counter();
    recordAt=recordSampleAt=esp_timer_get_time(); recording=true; fault=""; status();
  });
  server.on("/api/record/stop", HTTP_POST, [] {
    if (recording) { writeSample(esp_timer_get_time()); if(recording) finish(""); }
    status();
  });
  server.on("/api/record/delete", HTTP_POST, [] {
    if (recording) { replyError(409,"Stop recording first."); return; }
    if (!fsReady) { replyError(503,"Storage unavailable."); return; }
    if (server.arg("confirm")!="DELETE") { replyError(400,"Deletion confirmation required."); return; }
    if (LittleFS.exists(Config::LOG_PATH) && !LittleFS.remove(Config::LOG_PATH)) { replyError(500,"Cannot delete recording."); return; }
    samples=0; recordElapsed=recordPulses=0; fault=""; status();
  });
  server.on("/api/record/download", HTTP_GET, [] {
    if (recording) { replyError(409,"Stop recording before downloading."); return; }
    if (!fsReady) { replyError(503,"Storage unavailable."); return; }
    File f=LittleFS.open(Config::LOG_PATH,"r");
    if (!f) { replyError(404,"No recording."); return; }
    server.sendHeader("Content-Disposition","attachment; filename=flowmeter.txt");
    server.sendHeader("Cache-Control","no-store");
    server.streamFile(f,"text/plain; charset=utf-8"); f.close();
  });
  server.on("/api/settings", HTTP_POST, [] {
    if (recording) { replyError(409,"Stop recording before changing calibration."); return; }
    String value=server.arg("pulses_per_liter"); char *end;
    double next=strtod(value.c_str(),&end);
    if(value.isEmpty() || *end || !isfinite(next) || next<1 || next>100000) { replyError(400,"Calibration must be between 1 and 100000 pulse/L."); return; }
    if (prefs.putDouble("k",next)!=sizeof(double)) { replyError(500,"Cannot save calibration."); return; }
    k=next; live=measure(0,totalPulses,0,k); status();
  });
  server.onNotFound([] {
    if (server.uri().startsWith("/api/")) { replyError(404,"Unknown endpoint or method."); return; }
    server.sendHeader("Location","http://192.168.4.1/"); server.send(302,"text/plain","");
  });
}
void setup() {
  Serial.begin(115200);
  bootId = esp_random();
  Serial.printf("[boot] reset_reason=%d\n", int(esp_reset_reason()));
  pinMode(Config::PULSE_PIN,INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(Config::PULSE_PIN),onPulse,FALLING);
  Serial.println("[boot] opening preferences");
  prefs.begin("flowmeter",false);
  k=prefs.getDouble("k",Config::PULSES_PER_LITER);
  if(!isfinite(k)||k<1||k>100000) k=Config::PULSES_PER_LITER;
  Serial.println("[boot] mounting storage");
  fsReady=LittleFS.begin(false); // Never automatically format an existing recording.
  recover();
  Serial.printf("[boot] storage=%s; starting access point\n", fsReady ? "ready" : "uninitialized");
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.setSleep(false);
  WiFi.softAPConfig(IPAddress(192,168,4,1),IPAddress(192,168,4,1),IPAddress(255,255,255,0));
  apStarted = WiFi.softAP(Config::AP_SSID,Config::AP_PASSWORD,Config::AP_CHANNEL,0,4);
  bool powerSet = WiFi.setTxPower(static_cast<wifi_power_t>(Config::AP_TX_POWER));
  esp_err_t protocolSet = esp_wifi_set_protocol(WIFI_IF_AP, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
  Serial.printf("[wifi] tx_power_set=%d tx_power_qdbm=%d protocol_result=%d channel=%u hidden=0\n",
    powerSet, int(WiFi.getTxPower()), int(protocolSet), Config::AP_CHANNEL);
  Serial.printf("[wifi] started=%d ssid=%s ip=%s\n", apStarted, Config::AP_SSID, WiFi.softAPIP().toString().c_str());
  dns.start(53,"*",WiFi.softAPIP());
  setupRoutes(); server.begin(); sampleAt=esp_timer_get_time();
  Serial.println("FLOWMETER-C3: http://192.168.4.1");
}
void loop() {
  int64_t now=esp_timer_get_time();
  if (now-healthAt >= 3000000) {
    healthAt=now;
    Serial.printf("[health] uptime=%llu ap=%d mode=%d ip=%s clients=%u heap=%u storage=%d\n",
      (unsigned long long)(now/1000000), apStarted, int(WiFi.getMode()),
      WiFi.softAPIP().toString().c_str(), WiFi.softAPgetStationNum(), ESP.getFreeHeap(), fsReady);
    wifi_config_t actual = {};
    esp_err_t result = esp_wifi_get_config(WIFI_IF_AP, &actual);
    Serial.printf("[radio] config_result=%d ssid=%.*s channel=%u hidden=%u power_qdbm=%d mac=%s\n",
      int(result), actual.ap.ssid_len, (const char*)actual.ap.ssid, actual.ap.channel, actual.ap.ssid_hidden,
      int(WiFi.getTxPower()), WiFi.softAPmacAddress().c_str());
  }
  if(now-sampleAt>=Config::SAMPLE_MS*1000LL) {
    uint32_t count=counter(), delta=count-previousCounter;
    previousCounter=count; totalPulses+=delta;
    live=measure(delta,totalPulses,now-sampleAt,k); sampleAt=now;
  }
  if(recording && now-recordSampleAt>=Config::SAMPLE_MS*1000LL) writeSample(now);
  dns.processNextRequest(); server.handleClient(); delay(1);
}

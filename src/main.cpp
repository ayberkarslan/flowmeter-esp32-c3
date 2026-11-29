#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <esp_http_server.h>
#include <fcntl.h>
#include <unistd.h>
#include <atomic>
#include "config.h"
#include "measurement.h"
#include "logger.h"
#include "json.h"
#include "web_page.h"
#include "device_clock.h"
#include "serial_link.h"
#include "log_export.h"

WebServer server(80);
DNSServer dns;
httpd_handle_t pushServer=nullptr;
std::atomic<bool> pushPending(false);
uint32_t bootId=0;
bool apStarted=false;
String number(uint64_t n) {char b[24];snprintf(b,sizeof(b),"%llu",(unsigned long long)n);return b;}
String dataJson() {
  auto s=Logger::snapshot();String out;out.reserve(1100);
  out="{\"type\":\"telemetry\",\"device_id\":"+quoted(String((uint32_t)(ESP.getEfuseMac()>>16),HEX))+",\"boot_id\":"+quoted(String(bootId))+",\"uptime_ms\":"+number(esp_timer_get_time()/1000);
  out+=",\"ready\":"+String(s.ready?"true":"false")+",\"storage_ready\":"+String(s.storageReady?"true":"false");
  out+=",\"pulses_per_liter\":"+String(s.k,6)+",\"pulses\":"+number(s.pulses)+",\"hz\":"+String(s.hz,3);
  out+=",\"flow_l_min\":"+String(s.flow,5)+",\"total_l\":"+String(s.liters,6)+",\"sequence\":"+String(s.liveSequence);
  out+=",\"recording\":"+String(s.recording?"true":"false")+",\"has_record\":"+String(s.hasRecord?"true":"false");
  out+=",\"record_ms\":"+number(s.recordUs/1000)+",\"record_pulses\":"+number(s.recordPulses)+",\"samples\":"+String(s.samples);
  out+=",\"log_bytes\":"+String(s.bytes)+",\"total_bytes\":"+String(s.totalBytes)+",\"log_limit\":"+String(Config::MAX_LOG_BYTES);
  out+=",\"file_id\":"+String(s.id)+",\"file_name\":"+quoted(String(s.name)+(s.id?".txt":""));
  out+=",\"recovered\":"+String(s.recovered?"true":"false")+",\"commit_us\":"+String(s.commitUs);
  out+=",\"epoch_ms\":"+number(DeviceClock::now())+",\"time_synced\":"+String(DeviceClock::now()?"true":"false");
  out+=",\"pulse_pin\":"+String(Config::PULSE_PIN)+",\"frame_sequence\":"+String(s.frameSequence)+",\"usb_dropped\":"+String(s.usbDropped);
  out+=",\"error\":"+quoted(s.error)+"}";return out;
}
void status() {server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",dataJson());}
void error(int code,const String &message){server.send(code,"application/json","{\"error\":"+quoted(message)+"}");}
void action(Logger::Operation op,double k=0,uint32_t id=0) {
  auto r=Logger::command(op,server.arg("label"),server.arg("client_time"),k,id);
  if(r.code!=200){error(r.code,r.error);return;}status();
}
bool requestedId(uint32_t &id) {
  if(!server.hasArg("id")){id=Logger::snapshot().id;return true;}
  String arg=server.arg("id");if(arg.isEmpty()||arg.length()>8)return false;
  for(char c:arg)if(c<'0'||c>'9')return false;
  id=strtoul(arg.c_str(),nullptr,10);return true;
}
String encoded(const String &name) {String out;for(unsigned char c:name){if(isalnum(c)||c=='-'||c=='_'||c=='.')out+=char(c);else{char b[4];snprintf(b,sizeof(b),"%%%02X",c);out+=b;}}return out;}
void download() {
  uint32_t id;if(!requestedId(id)){error(400,"Geçersiz dosya.");return;}
  auto state=Logger::snapshot();
  if(id && server.arg("raw")=="1") {
    File f=LittleFS.open(Logger::filePath(id),"r");if(!f){error(404,"Dosya bulunamadı.");return;}
    server.sendHeader("Content-Disposition","attachment; filename=recovery-"+String(id)+".bin");server.streamFile(f,"application/octet-stream");f.close();return;
  }
  if(!id) {
    File f=LittleFS.open(Config::LOG_PATH,"r");if(!f){error(404,"Kayıt bulunamadı.");return;}
    server.sendHeader("Content-Disposition","attachment; filename=flowmeter.txt");server.streamFile(f,"text/plain; charset=utf-8");f.close();return;
  }
  LogExport exporter;if(!exporter.open(id)){error(404,exporter.error);return;}
  server.sendHeader("Content-Disposition","attachment; filename=record-"+String(id)+".txt; filename*=UTF-8''"+encoded(exporter.name));
  server.sendHeader("Cache-Control","no-store");server.setContentLength(CONTENT_LENGTH_UNKNOWN);server.send(200,"text/plain; charset=utf-8","");
  String chunk;while(exporter.next(chunk)){server.sendContent(chunk);if(!server.client().connected())break;delay(1);}server.sendContent("");

}
void routes() {
  server.on("/",HTTP_GET,[]{server.sendHeader("Content-Encoding","gzip");server.sendHeader("Cache-Control","no-store");server.send_P(200,"text/html; charset=utf-8",(const char*)WEB_PAGE,sizeof(WEB_PAGE));});
  server.on("/api/data",HTTP_GET,status);
  server.on("/api/time",HTTP_POST,[]{String value=server.arg("utc_ms");bool valid=value.length()>=12&&value.length()<=13;uint64_t epoch=0;for(char c:value){if(c<'0'||c>'9')valid=false;else epoch=epoch*10+c-'0';}if(!valid||!DeviceClock::sync(epoch)){error(400,"Geçersiz UTC zamanı.");return;}status();});
  server.on("/api/server-info",HTTP_GET,[]{server.send(200,"application/json","{\"ip\":\"192.168.4.1\",\"port\":80,\"url\":\"http://192.168.4.1\",\"websocket_port\":81}");});
  server.on("/api/record/start",HTTP_POST,[]{action(Logger::Start);});
  server.on("/api/record/stop",HTTP_POST,[]{action(Logger::Stop);});
  server.on("/api/record/download",HTTP_GET,download);
  server.on("/api/files",HTTP_GET,[]{server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",Logger::jsonFiles());});
  server.on("/api/record/delete",HTTP_POST,[]{uint32_t id;if(server.arg("confirm")!="DELETE"||!requestedId(id)){error(400,"Silme onayı gerekli.");return;}action(Logger::Delete,0,id);});
  server.on("/api/settings",HTTP_POST,[]{String arg=server.arg("pulses_per_liter");char *end;double k=strtod(arg.c_str(),&end);if(arg.isEmpty()||*end){error(400,"Geçersiz kalibrasyon.");return;}action(Logger::Calibration,k);});
  server.onNotFound([]{if(server.uri().startsWith("/api/")){error(404,"İşlem bulunamadı.");return;}server.sendHeader("Location","http://192.168.4.1/");server.send(302,"text/plain","");});
}
esp_err_t socketHandler(httpd_req_t *req) {
  if(req->method==HTTP_GET)return ESP_OK;
  httpd_ws_frame_t frame={};esp_err_t rc=httpd_ws_recv_frame(req,&frame,0);if(rc!=ESP_OK)return rc;
  if(frame.len>128)return ESP_FAIL;
  uint8_t payload[129]={};frame.payload=payload;return httpd_ws_recv_frame(req,&frame,128);
}
void push(void *) {
  String body=dataJson();size_t count=6;int clients[6];
  if(httpd_get_client_list(pushServer,&count,clients)==ESP_OK)for(size_t i=0;i<count;i++) {
    if(httpd_ws_get_fd_info(pushServer,clients[i])!=HTTPD_WS_CLIENT_WEBSOCKET)continue;
    httpd_ws_frame_t frame={};frame.type=HTTPD_WS_TYPE_TEXT;frame.payload=(uint8_t*)body.c_str();frame.len=body.length();
    if(httpd_ws_send_frame_async(pushServer,clients[i],&frame)!=ESP_OK)httpd_sess_trigger_close(pushServer,clients[i]);
  }
  pushPending=false;
}
void broadcast(void *) {
  for(;;){if(pushServer&&!pushPending.exchange(true)){if(httpd_queue_work(pushServer,push,nullptr)!=ESP_OK)pushPending=false;}vTaskDelay(pdMS_TO_TICKS(Config::LIVE_MS));}
}
void setup() {
  Serial.setTxBufferSize(4096);Serial.begin(115200);bootId=esp_random();Serial.printf("[boot] reset=%d\n",int(esp_reset_reason()));
  Logger::begin();
  WiFi.persistent(false);WiFi.mode(WIFI_AP);WiFi.setSleep(false);
  WiFi.softAPConfig(IPAddress(192,168,4,1),IPAddress(192,168,4,1),IPAddress(255,255,255,0));
  apStarted=WiFi.softAP(Config::AP_SSID,Config::AP_PASSWORD,Config::AP_CHANNEL,0,4);
  WiFi.setTxPower(static_cast<wifi_power_t>(Config::AP_TX_POWER));
  esp_wifi_set_protocol(WIFI_IF_AP,WIFI_PROTOCOL_11B|WIFI_PROTOCOL_11G|WIFI_PROTOCOL_11N);
  dns.start(53,"*",WiFi.softAPIP());routes();server.begin();
  httpd_config_t cfg=HTTPD_DEFAULT_CONFIG();cfg.server_port=81;cfg.max_open_sockets=6;cfg.max_uri_handlers=2;cfg.lru_purge_enable=true;cfg.send_wait_timeout=1;cfg.recv_wait_timeout=1;
  if(httpd_start(&pushServer,&cfg)==ESP_OK){httpd_uri_t uri={};uri.uri="/telemetry-ws";uri.method=HTTP_GET;uri.handler=socketHandler;uri.is_websocket=true;httpd_register_uri_handler(pushServer,&uri);xTaskCreate(broadcast,"live-push",4096,nullptr,1,nullptr);}
  Serial.printf("[wifi] ap=%d channel=%u power=%d ip=%s live_ms=%lu log_ms=%lu\n",apStarted,Config::AP_CHANNEL,int(WiFi.getTxPower()),WiFi.softAPIP().toString().c_str(),(unsigned long)Config::LIVE_MS,(unsigned long)Config::RECORD_MS);
  SerialLink::begin();
}
void loop() {
  dns.processNextRequest();server.handleClient();delay(1);
}

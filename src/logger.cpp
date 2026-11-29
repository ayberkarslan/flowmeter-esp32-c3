#include "logger.h"
#include "config.h"
#include "measurement.h"
#include "json.h"
#include "device_clock.h"
#include "clock_model.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <driver/gpio.h>
#include <esp_partition.h>
#include <esp_timer.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>
#include <math.h>

namespace Logger {
static State state={}, shared={};
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
static Preferences prefs;
static int fd=-1;
static Journal::Frame last={};
static uint32_t nextId=1, clockGeneration=0;
static bool ioFailed=false;
static uint32_t previous=0;
static volatile uint32_t edges=0, lastEdge=0;
static portMUX_TYPE edgeMux=portMUX_INITIALIZER_UNLOCKED;
static void IRAM_ATTR onPulse(void *) {
  uint32_t now=uint32_t(esp_timer_get_time());
  portENTER_CRITICAL_ISR(&edgeMux);
  if(uint32_t(now-lastEdge)>=Config::MIN_PULSE_US){++edges;lastEdge=now;}
  portEXIT_CRITICAL_ISR(&edgeMux);
}
static uint64_t pulseTotal=0, basePulses=0, baseUs=0;
static int64_t recordAt=0, sampleAt=0,captureStartedAt=0;
static uint64_t sessionCounter=0;
struct Request { uint32_t token; Operation op; char name[64], time[32]; double k; uint32_t id; };
static QueueHandle_t commands, results, events;
static SemaphoreHandle_t gate;
static void publish() { portENTER_CRITICAL(&mux); shared=state; portEXIT_CRITICAL(&mux); }
State snapshot() { portENTER_CRITICAL(&mux); State s=shared; portEXIT_CRITICAL(&mux); return s; }
static String fullPath(uint32_t id) { return "/littlefs"+filePath(id); }
String filePath(uint32_t id) { if(!id) return Config::LOG_PATH; char p[40];snprintf(p,sizeof(p),"/logs/%08lu.bin",(unsigned long)id);return p; }
static void failure(const char *message) { strlcpy(state.error,message,sizeof(state.error)); }
static bool syncWrite(int file,const void *data,size_t size) { return write(file,data,size)==ssize_t(size) && fsync(file)==0; }
static bool blankPartition() {
  const esp_partition_t *p=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_ANY,"spiffs");
  if(!p) return false;
  uint8_t bytes[256];
  for(size_t offset=0;offset<p->size;offset+=sizeof(bytes)) {
    if(esp_partition_read(p,offset,bytes,sizeof(bytes))!=ESP_OK) return false;
    for(auto b:bytes) if(b!=0xff) return false;
    if(!(offset%16384)) vTaskDelay(1);
  }
  return true;
}
bool readHeader(uint32_t id,Journal::Header &h,uint32_t &bytes) {
  bytes=0;
  int file=open(fullPath(id).c_str(),O_RDONLY); if(file<0) return false;
  struct stat st={};fstat(file,&st);bytes=st.st_size;
  bool ok=read(file,&h,sizeof(h))==sizeof(h) && Journal::valid(h);close(file);return ok;
}
String jsonFiles() {
  String out="["; bool comma=false;
  DIR *dir=opendir("/littlefs/logs");
  if(dir) { while(auto *e=readdir(dir)) {
    unsigned long id=0; if(sscanf(e->d_name,"%8lu.bin",&id)!=1 || !id) continue;
    Journal::Header h;uint32_t bytes;
    bool ok=readHeader(id,h,bytes);
    if(comma)out+=',';comma=true;
    out+="{\"id\":"+String(id)+",\"name\":"+quoted(ok?String(h.name)+".txt":"kurtarma-"+String(id)+".bin")+",\"bytes\":"+String(bytes)+",\"raw\":"+(ok?"false":"true")+"}";
  } closedir(dir); }
  struct stat st={};if(stat("/littlefs/flowmeter.txt",&st)==0) {if(comma)out+=',';out+="{\"id\":0,\"name\":\"flowmeter.txt\",\"bytes\":"+String(st.st_size)+"}";}
  return out+"]";
}
static bool append(Journal::Kind kind,int64_t now) {
  if(fd<0 || ioFailed) return false;
  if(state.totalBytes+sizeof(Journal::Frame)>Config::MAX_LOG_BYTES-(kind==Journal::Sample?sizeof(Journal::Frame):0)) {
    failure("Hafıza doldu. Kayıtlarınızı indirin; eski dosyaları Ayarlar'dan silebilirsiniz.");return false;
  }
  Journal::Frame f={};f.sequence=last.sequence+1;f.kind=kind;
  f.elapsedUs=baseUs+uint64_t(now-recordAt);
  f.pulses=basePulses+(pulseTotal-sessionCounter);
  f.delta=uint32_t(f.pulses-last.pulses);f.spanUs=uint32_t(f.elapsedUs-last.elapsedUs);
  f.samples=last.samples+((kind==Journal::Sample || (kind==Journal::Stop && f.spanUs>0))?1:0);Journal::seal(f);
  int64_t started=esp_timer_get_time();
  if(!syncWrite(fd,&f,sizeof(f))) { ioFailed=true;failure("Kayıt yazılamadı. Önceki veriler korunuyor.");return false; }
  state.commitUs=esp_timer_get_time()-started;last=f;state.bytes+=sizeof(f);state.totalBytes+=sizeof(f);
  state.samples=f.samples;state.recordPulses=f.pulses;state.recordUs=f.elapsedUs;state.frameSequence=f.sequence;state.recordEpochMs=DeviceClock::generation()==clockGeneration?DeviceClock::at(now):0;sampleAt=now;
  if(kind==Journal::Sample || (kind==Journal::Stop && f.spanUs>0)) {
    Event event={};event.id=state.id;event.frame=f;event.epochMs=state.recordEpochMs;event.k=state.k;strlcpy(event.name,state.name,sizeof(event.name));
    if(xQueueSend(events,&event,0)!=pdTRUE)++state.usbDropped;
  }
  return true;
}
static void capture() {
  portENTER_CRITICAL(&edgeMux);uint32_t value=edges;portEXIT_CRITICAL(&edgeMux);
  pulseTotal+=uint32_t(value-previous);previous=value;
}
static bool commit(Journal::Kind kind,int64_t now) {
  capture();
  return append(kind,max(now,esp_timer_get_time()));
}
static void closeRecord() {
  if(fd>=0){struct stat st={};if(fstat(fd,&st)==0 && uint32_t(st.st_size)>state.bytes){state.totalBytes+=uint32_t(st.st_size)-state.bytes;state.bytes=st.st_size;}close(fd);}
  fd=-1;state.recording=false;
}
static bool clockAnchor() {
  if(fd<0 || ioFailed)return false;
  Journal::Frame f=last;f.sequence++;f.kind=Journal::Clock;
  int64_t mono=recordAt+int64_t(f.elapsedUs-baseUs);
  uint64_t utc=DeviceClock::at(mono);Journal::setClockEpoch(f,utc);Journal::seal(f);
  if(state.totalBytes+sizeof(f)+sizeof(f)>Config::MAX_LOG_BYTES){failure("Hafıza doldu; saat bilgisi yazılamadı.");return false;}
  if(!syncWrite(fd,&f,sizeof(f))){ioFailed=true;failure("Saat bilgisi kaydedilemedi. Önceki kayıt korundu.");return false;}
  last=f;state.bytes+=sizeof(f);state.totalBytes+=sizeof(f);state.frameSequence=f.sequence;state.recordEpochMs=utc;clockGeneration=DeviceClock::generation();return true;
}
static bool create(const Request &request) {
  if(ioFailed){failure("Yazma hatası sonrası yeni kayıt engellendi. Dosyaları yedekleyip cihazı yeniden başlatın.");return false;}
  if(state.totalBytes+sizeof(Journal::Header)+4*sizeof(Journal::Frame)>Config::MAX_LOG_BYTES || LittleFS.totalBytes()-LittleFS.usedBytes()<8192){failure("Yeni kayıt için hafıza yetersiz. Önce dosyaları indirin.");return false;}
  Journal::Header h={};h.magic=Journal::MAGIC;h.version=2;h.intervalMs=Config::RECORD_MS;h.pulsesPerLiter=state.k;
  String label=request.name;label.trim();if(label.endsWith(".txt"))label.remove(label.length()-4);
  for(size_t i=0;i<label.length();++i) if(uint8_t(label[i])<32 || String("/\\:*?\"<>|").indexOf(label[i])>=0)label.setCharAt(i,'_');
  if(!label.length())label="kayit";
  do { h.id=nextId++; } while(LittleFS.exists(filePath(h.id)));
  if(prefs.putUInt("next_id",nextId)!=sizeof(uint32_t)) {failure("Dosya numarası kaydedilemedi.");return false;}
  snprintf(h.name,sizeof(h.name),"%s-%06lu",label.c_str(),(unsigned long)h.id);strlcpy(h.clientTime,request.time,sizeof(h.clientTime));Journal::seal(h);
  fd=open(fullPath(h.id).c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
  if(fd<0 || !syncWrite(fd,&h,sizeof(h))) {closeRecord();failure("Yeni dosya oluşturulamadı. Önceki kayıtlar korunuyor.");return false;}
  state.id=h.id;strlcpy(state.name,h.name,sizeof(state.name));state.bytes=sizeof(h);state.totalBytes+=sizeof(h);
  state.hasRecord=true;state.recovered=false;last={};basePulses=baseUs=0;capture();sessionCounter=pulseTotal;
  recordAt=sampleAt=esp_timer_get_time();state.error[0]=0;
  if(!commit(Journal::Start,recordAt) || !clockAnchor()) {closeRecord();return false;}
  state.recording=true;return true;
}
static void recover() {
  DIR *dir=opendir("/littlefs/logs");uint32_t latest=0;
  if(dir) {while(auto *e=readdir(dir)) {unsigned long id=0;if(sscanf(e->d_name,"%8lu.bin",&id)!=1||!id)continue;struct stat st={};if(stat(fullPath(id).c_str(),&st)==0) state.totalBytes+=st.st_size;latest=max(latest,uint32_t(id));}closedir(dir);}
  struct stat legacy={};if(stat("/littlefs/flowmeter.txt",&legacy)==0)state.totalBytes+=legacy.st_size;
  nextId=max(prefs.getUInt("next_id",1),latest+1);
  if(!latest) {state.hasRecord=legacy.st_size>0;return;}
  Journal::Header h;uint32_t bytes;
  if(!readHeader(latest,h,bytes)) {failure("Son kayıt başlığı okunamadı; dosya korundu.");return;}
  state.hasRecord=true;state.id=latest;state.bytes=bytes;strlcpy(state.name,h.name,sizeof(state.name));
  int file=open(fullPath(latest).c_str(),O_RDONLY);lseek(file,sizeof(h),SEEK_SET);
  Journal::Frame buffer[32];ssize_t n;bool any=false;
  while((n=read(file,buffer,sizeof(buffer)))>0) {
    for(size_t i=0;i<size_t(n)/sizeof(Journal::Frame);++i) {
      if((!any && Journal::valid(buffer[i]) && buffer[i].kind==Journal::Start) || (any && Journal::follows(buffer[i],last))) {last=buffer[i];any=true;}
    }
    vTaskDelay(1);
  }close(file);
  if(!any) {failure("Kayıt tamamlanamamış; dosya korundu.");return;}
  state.samples=last.samples;state.recordPulses=last.pulses;state.recordUs=last.elapsedUs;state.frameSequence=last.sequence;
  if(last.kind==Journal::Stop)return;
  // Preserve even torn bytes. Pad to the next frame boundary instead of truncating any data.
  fd=open(fullPath(latest).c_str(),O_WRONLY|O_APPEND);if(fd<0){failure("Kayıt yeniden açılamadı.");return;}
  size_t remainder=(bytes-sizeof(h))%sizeof(Journal::Frame);
  if(remainder) {uint8_t padding[sizeof(Journal::Frame)]={};size_t count=sizeof(Journal::Frame)-remainder;if(!syncWrite(fd,padding,count)){closeRecord();failure("Kayıt kurtarma yazımı başarısız.");return;}state.bytes+=count;state.totalBytes+=count;}
  state.k=h.pulsesPerLiter;baseUs=last.elapsedUs;basePulses=last.pulses;capture();sessionCounter=0;recordAt=captureStartedAt;sampleAt=esp_timer_get_time();
  if(commit(Journal::Resume,esp_timer_get_time()) && clockAnchor()) {state.recording=true;state.recovered=true;} else closeRecord();
}
static Result handle(const Request &r) {
  Result result={};result.token=r.token;result.code=200;
  if(!state.storageReady) {result.code=503;strlcpy(result.error,state.error,sizeof(result.error));return result;}
  if(r.op==Start) {if(!state.recording && !create(r))result.code=500;}
  else if(r.op==Stop) {
    if(state.recording) {if(!commit(Journal::Stop,esp_timer_get_time()))result.code=500;closeRecord();}
  } else if(r.op==Calibration) {
    if(state.recording){result.code=409;strlcpy(result.error,"Önce kaydı durdurun.",sizeof(result.error));return result;}
    if(!isfinite(r.k)||r.k<1||r.k>100000){result.code=400;strlcpy(result.error,"Geçersiz kalibrasyon.",sizeof(result.error));return result;}
    if(prefs.putDouble("k",r.k)!=sizeof(double)){result.code=500;failure("Kalibrasyon kaydedilemedi.");}else state.k=r.k;
  } else if(r.op==Delete) {
    if(state.recording && r.id==state.id){result.code=409;strlcpy(result.error,"Devam eden kayıt silinemez.",sizeof(result.error));return result;}
    struct stat st={};String path=fullPath(r.id);
    if(stat(path.c_str(),&st)!=0 || unlink(path.c_str())!=0) {result.code=404;strlcpy(result.error,"Dosya bulunamadı veya silinemedi.",sizeof(result.error));return result;}
    state.totalBytes-=min(state.totalBytes,uint32_t(st.st_size));
    if(r.id==state.id){state.hasRecord=false;state.id=state.samples=state.bytes=0;state.recordUs=state.recordPulses=0;state.name[0]=0;}
  }
  if(result.code!=200)strlcpy(result.error,state.error,sizeof(result.error));publish();return result;
}
static void worker(void *) {
  pinMode(Config::PULSE_PIN,INPUT_PULLUP);
  pinMode(Config::BOOT_PIN,INPUT_PULLUP);
  if(Config::STATUS_LED_PIN>=0 && Config::STATUS_LED_PIN!=Config::PULSE_PIN){pinMode(Config::STATUS_LED_PIN,OUTPUT);digitalWrite(Config::STATUS_LED_PIN,HIGH);}
  if(gpio_install_isr_service(ESP_INTR_FLAG_IRAM)!=ESP_OK ||
     gpio_set_intr_type(gpio_num_t(Config::PULSE_PIN),GPIO_INTR_NEGEDGE)!=ESP_OK ||
     gpio_isr_handler_add(gpio_num_t(Config::PULSE_PIN),onPulse,nullptr)!=ESP_OK) {
    failure("Pulse sayacı başlatılamadı.");state.ready=true;publish();vTaskDelete(nullptr);return;
  }
  captureStartedAt=esp_timer_get_time();
  prefs.begin("flowmeter",false);state.k=prefs.getDouble("k",Config::PULSES_PER_LITER);if(!isfinite(state.k)||state.k<1||state.k>100000)state.k=Config::PULSES_PER_LITER;
  state.storageReady=LittleFS.begin(false);
  if(!state.storageReady && blankPartition()) state.storageReady=LittleFS.format() && LittleFS.begin(false);
  if(state.storageReady){LittleFS.mkdir(Config::LOG_DIR);recover();}else failure("Hafıza okunamıyor. Eski verileri korumak için silinmedi.");
  state.ready=true;publish();
  int64_t liveAt=esp_timer_get_time();uint64_t prevLive=pulseTotal;
  uint64_t counts[4]={},spans[4]={};size_t window=0;TimeModel::Button button;
  for(;;) {
    capture();
    int64_t now=esp_timer_get_time();
    Request r;if(xQueueReceive(commands,&r,0)==pdTRUE){Result result=handle(r);xQueueOverwrite(results,&result);}
    if(button.update(digitalRead(Config::BOOT_PIN)==LOW,millis())) {
      Request toggle={};toggle.op=state.recording?Stop:Start;strlcpy(toggle.name,"boot",sizeof(toggle.name));
      String stamp=DeviceClock::iso(DeviceClock::now());strlcpy(toggle.time,stamp.c_str(),sizeof(toggle.time));handle(toggle);
    }
    now=esp_timer_get_time();
    if(state.recording && DeviceClock::generation()!=clockGeneration) {
      if(!commit(Journal::Sample,now) || !clockAnchor()){if(!ioFailed)commit(Journal::Stop,esp_timer_get_time());closeRecord();publish();}
    }
    now=esp_timer_get_time();
    if(state.recording && now-sampleAt>=Config::RECORD_MS*1000LL) {
      if(!commit(Journal::Sample,now)){if(!ioFailed)commit(Journal::Stop,esp_timer_get_time());closeRecord();publish();}
    }
    if(Config::STATUS_LED_PIN>=0 && Config::STATUS_LED_PIN!=Config::PULSE_PIN) {
      bool lit=state.recording && ((millis()/250)%2==0);
      if(state.error[0])lit=(millis()/100)%2==0;
      digitalWrite(Config::STATUS_LED_PIN,lit?LOW:HIGH);
    }
    if(now-liveAt>=Config::LIVE_MS*1000LL) {
      counts[window]=pulseTotal-prevLive;spans[window]=now-liveAt;window=(window+1)%4;
      uint64_t n=0,us=0;for(int i=0;i<4;i++){n+=counts[i];us+=spans[i];}
      auto m=measure(n,pulseTotal,us,state.k);state.hz=m.hz;state.flow=m.litersPerMinute;state.liters=m.liters;state.pulses=pulseTotal;++state.liveSequence;
      liveAt=now;prevLive=pulseTotal;publish();
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
void begin() { commands=xQueueCreate(2,sizeof(Request));results=xQueueCreate(1,sizeof(Result));events=xQueueCreate(64,sizeof(Event));gate=xSemaphoreCreateMutex();state.k=Config::PULSES_PER_LITER;publish();xTaskCreate(worker,"pulse-log",8192,nullptr,6,nullptr); }
bool popEvent(Event &event){return events && xQueueReceive(events,&event,0)==pdTRUE;}
Result command(Operation op,const String &name,const String &time,double k,uint32_t id) {
  Result fail={};fail.code=503;strlcpy(fail.error,"Cihaz hazırlanıyor; tekrar deneyin.",sizeof(fail.error));
  auto current=snapshot();if(!current.ready || !current.storageReady){if(current.error[0])strlcpy(fail.error,current.error,sizeof(fail.error));return fail;}
  if(xSemaphoreTake(gate,0)!=pdTRUE)return fail;
  static uint32_t token=0;Request r={};r.token=++token;r.op=op;r.k=k;r.id=id;
  if(name.length()>=sizeof(r.name)||time.length()>=sizeof(r.time)){xSemaphoreGive(gate);fail.code=400;strlcpy(fail.error,"Dosya adı çok uzun.",sizeof(fail.error));return fail;}
  strlcpy(r.name,name.c_str(),sizeof(r.name));strlcpy(r.time,time.c_str(),sizeof(r.time));
  if(xQueueSend(commands,&r,0)!=pdTRUE){xSemaphoreGive(gate);return fail;}
  Result reply;int64_t end=esp_timer_get_time()+30000000;
  while(esp_timer_get_time()<end) {if(xQueueReceive(results,&reply,pdMS_TO_TICKS(100))==pdTRUE && reply.token==r.token){xSemaphoreGive(gate);return reply;}}
  xSemaphoreGive(gate);strlcpy(fail.error,"İşlem sürüyor; cihaz durumunu kontrol edin.",sizeof(fail.error));return fail;
}
}

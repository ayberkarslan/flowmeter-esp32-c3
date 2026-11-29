#include "serial_link.h"
#include "logger.h"
#include "device_clock.h"
#include "measurement.h"
#include "log_export.h"
#include "json.h"
#include <esp_timer.h>
#include <LittleFS.h>

namespace SerialLink {
static String field(const String &body,const String &key) {
  int pos=0;
  while(pos<int(body.length())){
    int end=body.indexOf('&',pos);if(end<0)end=body.length();int equal=body.indexOf('=',pos);
    if(equal>=pos && equal<end && body.substring(pos,equal)==key){
      String value=body.substring(equal+1,end),out;
      for(size_t i=0;i<value.length();++i){if(value[i]=='+')out+=' ';else if(value[i]=='%'&&i+2<value.length()){
        char code[3]={value[i+1],value[i+2],0};char *tail;long c=strtol(code,&tail,16);
        if(*tail||c==0)return "";out+=char(c);i+=2;
      }else out+=value[i];}return out;
    }pos=end+1;
  }return "";
}
static bool unsignedNumber(const String &text,uint64_t &value){if(text.isEmpty()||text.length()>16)return false;value=0;for(char c:text){if(c<'0'||c>'9')return false;value=value*10+c-'0';}return true;}
static String reply(uint32_t id,int code,const String &data,const String &error="") {
  return "{\"type\":\"reply\",\"id\":"+String(id)+",\"code\":"+String(code)+",\"data\":"+(data.length()?data:"null")+",\"error\":"+quoted(error)+"}\n";
}
static String sample(const Logger::Event &event) {
  auto f=event.frame;auto m=measure(f.delta,f.pulses,f.spanUs,event.k);
  char b[384];snprintf(b,sizeof(b),"{\"type\":\"sample\",\"file_id\":%lu,\"sample\":%lu,\"frame\":%lu,\"epoch_ms\":%llu,\"elapsed_ms\":%llu,\"pulses\":%llu,\"hz\":%.4f,\"flow_l_min\":%.6f,\"volume_l\":%.6f,\"k\":%.6f,\"final\":%s,\"file_name\":",
    (unsigned long)event.id,(unsigned long)f.samples,(unsigned long)f.sequence,(unsigned long long)event.epochMs,(unsigned long long)(f.elapsedUs/1000),
    (unsigned long long)f.pulses,m.hz,m.litersPerMinute,m.liters,event.k,f.kind==Journal::Stop?"true":"false");
  return String(b)+quoted(String(event.name)+".txt")+"}\n";
}
static void worker(void *) {
  String input,wire;size_t sent=0;bool overflow=false;uint32_t exportId=0;
  LogExport exporter;File raw;uint32_t rawLimit=0,rawOffset=0;
  int64_t liveAt=0,healthAt=0;
  for(;;){
    if(!Serial){input="";wire="";sent=0;exporter.close();if(raw)raw.close();exportId=0;vTaskDelay(pdMS_TO_TICKS(20));continue;}
    // A single task owns all serial output, so JSON lines cannot interleave.
    if(wire.length()) {
      int capacity=Serial.availableForWrite();if(capacity>0){size_t count=min(size_t(capacity),wire.length()-sent);sent+=Serial.write((const uint8_t*)wire.c_str()+sent,count);}
      if(sent==wire.length()){wire="";sent=0;}
    }
    if(wire.isEmpty()){
      while(Serial.available() && wire.isEmpty()){
        char c=Serial.read();if(c=='\r')continue;
        if(c!='\n'){if(input.length()<1024&&!overflow)input+=c;else overflow=true;continue;}
        if(overflow){wire=reply(0,400,"","USB komutu çok uzun.");input="";overflow=false;break;}
        int space=input.indexOf(' '),second=input.indexOf(' ',space+1);uint64_t requestId=0;
        if(!input.startsWith("@")||space<2||!unsignedNumber(input.substring(1,space),requestId)||requestId>UINT32_MAX){input="";continue;}
        String op=input.substring(space+1,second<0?input.length():second),body=second<0?"":input.substring(second+1);input="";
        if(op=="hello" || op=="status"){if(op=="hello"){exporter.close();if(raw)raw.close();exportId=0;}wire=reply(requestId,200,dataJson());continue;}
        if(op=="clock") {uint64_t utc=0;bool ok=unsignedNumber(field(body,"utc_ms"),utc)&&DeviceClock::sync(utc);wire=reply(requestId,ok?200:400,ok?dataJson():"",ok?"":"Geçersiz UTC zamanı.");continue;}
        if(op=="files"){wire=reply(requestId,200,Logger::jsonFiles());continue;}
        if(op=="download"){
          if(exportId){wire=reply(requestId,409,"","Başka indirme sürüyor.");continue;}
          uint64_t id=0;if(!unsignedNumber(field(body,"id"),id)||id>99999999){wire=reply(requestId,400,"","Geçersiz dosya.");continue;}
          bool wantRaw=field(body,"raw")=="1";
          if(wantRaw){raw=LittleFS.open(Logger::filePath(id),"r");if(!raw){wire=reply(requestId,404,"","Dosya bulunamadı.");continue;}rawLimit=raw.size();auto s=Logger::snapshot();if(s.recording&&s.id==id)rawLimit=min(rawLimit,s.bytes);rawOffset=0;}
          else if(!exporter.open(id)){wire=reply(requestId,404,"",exporter.error);continue;}
          exportId=requestId;
          wire="{\"type\":\"download_begin\",\"id\":"+String(exportId)+",\"name\":"+quoted(wantRaw?"recovery-"+String(uint32_t(id))+".bin":exporter.name)+",\"encoding\":"+quoted(wantRaw?"hex":"text")+"}\n";continue;
        }
        Logger::Operation operation;double calibration=0;uint64_t id=0;
        if(op=="start")operation=Logger::Start;
        else if(op=="stop")operation=Logger::Stop;
        else if(op=="calibration"){operation=Logger::Calibration;String n=field(body,"pulses_per_liter");char *end;calibration=strtod(n.c_str(),&end);if(n.isEmpty()||*end){wire=reply(requestId,400,"","Geçersiz kalibrasyon.");continue;}}
        else if(op=="delete"){operation=Logger::Delete;if(field(body,"confirm")!="DELETE"||!unsignedNumber(field(body,"id"),id)||id>99999999){wire=reply(requestId,400,"","Silme onayı gerekli.");continue;}if(exportId){wire=reply(requestId,409,"","İndirme bitene kadar dosya silinemez.");continue;}}
        else {wire=reply(requestId,404,"","Bilinmeyen USB komutu.");continue;}
        auto result=Logger::command(operation,field(body,"label"),field(body,"client_time"),calibration,id);
        wire=reply(requestId,result.code,result.code==200?dataJson():"",result.error);
      }
      int64_t now=esp_timer_get_time();
      if(wire.isEmpty()){
        Logger::Event event;
        if(Logger::popEvent(event))wire=sample(event);
        else if(now-liveAt>=50000){liveAt=now;wire=dataJson()+"\n";}
        else if(exportId){
          String chunk;bool more=false;
          if(raw){uint8_t data[256];size_t count=min(uint32_t(sizeof(data)),rawLimit-rawOffset);int n=raw.read(data,count);if(n>0){const char *hex="0123456789abcdef";chunk.reserve(n*2);for(int i=0;i<n;i++){chunk+=hex[data[i]>>4];chunk+=hex[data[i]&15];}rawOffset+=n;more=true;}else raw.close();}
          else more=exporter.next(chunk);
          if(more)wire="{\"type\":\"download_chunk\",\"id\":"+String(exportId)+",\"chunk\":"+quoted(chunk)+"}\n";
          else {wire="{\"type\":\"download_end\",\"id\":"+String(exportId)+",\"error\":"+quoted(exporter.error)+"}\n";exportId=0;}
        }
        else if(now-healthAt>=3000000){healthAt=now;auto s=Logger::snapshot();wire="[health] storage="+String(s.storageReady)+" recording="+String(s.recording)+" samples="+String(s.samples)+" error="+String(s.error)+"\n";}
      }
    }
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}
void begin(){xTaskCreate(worker,"usb-link",8192,nullptr,1,nullptr);}
}

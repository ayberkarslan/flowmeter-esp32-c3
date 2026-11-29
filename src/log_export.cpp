#include "log_export.h"
#include "logger.h"
#include "measurement.h"
#include "device_clock.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

void LogExport::close(){if(fd>=0)::close(fd);fd=-1;}
bool LogExport::open(uint32_t id) {
  close();offset=0;any=false;legacy=!id;timeline={};last={};error="";
  if(id && !Logger::readHeader(id,header,limit)){error="Kayıt başlığı okunamadı; ham kurtarma dosyasını indirin.";return false;}
  fd=::open(("/littlefs"+Logger::filePath(id)).c_str(),O_RDONLY);
  if(fd<0){error="Kayıt bulunamadı.";return false;}
  struct stat st={};if(fstat(fd,&st)!=0){error="Dosya boyutu okunamadı.";close();return false;}
  limit=st.st_size;auto s=Logger::snapshot();if(s.recording && s.id==id)limit=min(limit,s.bytes);
  name=id?String(header.name)+".txt":"flowmeter.txt";return true;
}
bool LogExport::next(String &chunk) {
  chunk="";if(fd<0)return false;
  if(legacy){char buffer[768];size_t size=min(uint32_t(sizeof(buffer)),limit-offset);int n=::read(fd,buffer,size);if(n<=0){close();return false;}chunk.concat(buffer,n);offset+=n;return true;}
  if(!offset){
    chunk="# flowmeter / DGTT-015S\n# name="+String(header.name)+"\n# client_time="+String(header.clientTime)+"\n# pulses_per_liter="+String(header.pulsesPerLiter,6)+"\n# utc_source=client_clock_unverified; empty timestamp means unsynchronized\n# elapsed_ms excludes power-off gaps; resume markers identify interruptions\nsample,timestamp_utc,elapsed_ms,pulses,hz,flow_l_min,volume_l\n";
    offset=sizeof(header);lseek(fd,offset,SEEK_SET);return true;
  }
  while(offset+sizeof(Journal::Frame)<=limit && chunk.length()<768){
    Journal::Frame f;
    if(::read(fd,&f,sizeof(f))!=sizeof(f)){error="Dosya okuması yarıda kesildi.";close();return false;}
    offset+=sizeof(f);
    if(!Journal::valid(f)||(!any && f.kind!=Journal::Start)||(any&&!Journal::follows(f,last))){timeline.epoch=0;chunk+="# incomplete frame skipped; UTC invalid until next clock anchor\n";continue;}
    any=true;last=f;timeline.apply(f);
    if(f.kind==Journal::Resume)chunk+="# resumed after interruption; wall clock must be synchronized again\n";
    if(f.kind==Journal::Clock)chunk+=Journal::clockEpoch(f)?"# clock synchronized\n":"# clock unsynchronized\n";
    if(f.kind==Journal::Sample || (f.kind==Journal::Stop && f.spanUs>0)){
      auto m=measure(f.delta,f.pulses,f.spanUs,header.pulsesPerLiter);char line[224];String utc=DeviceClock::iso(timeline.at(f));
      snprintf(line,sizeof(line),"%lu,%s,%llu,%llu,%.4f,%.6f,%.6f\n",(unsigned long)f.samples,utc.c_str(),
        (unsigned long long)(f.elapsedUs/1000),(unsigned long long)f.pulses,m.hz,m.litersPerMinute,m.liters);chunk+=line;
    }
  }
  if(chunk.length())return true;close();return false;
}

#include "device_clock.h"
#include "clock_model.h"
#include <esp_timer.h>
#include <time.h>
namespace DeviceClock {
static TimeModel::Anchor anchor;
static uint32_t revision=0;
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
bool sync(uint64_t epochMs) {
  int64_t mono=esp_timer_get_time();
  portENTER_CRITICAL(&mux);bool ok=anchor.set(epochMs,mono);if(ok)++revision;portEXIT_CRITICAL(&mux);return ok;
}
uint64_t at(int64_t mono){portENTER_CRITICAL(&mux);uint64_t value=anchor.at(mono);portEXIT_CRITICAL(&mux);return value;}
uint64_t now(){return at(esp_timer_get_time());}
uint32_t generation(){portENTER_CRITICAL(&mux);uint32_t value=revision;portEXIT_CRITICAL(&mux);return value;}
String iso(uint64_t epochMs){if(!epochMs)return "";time_t seconds=epochMs/1000;struct tm utc={};gmtime_r(&seconds,&utc);char text[32];snprintf(text,sizeof(text),"%04d-%02d-%02dT%02d:%02d:%02d.%03uZ",utc.tm_year+1900,utc.tm_mon+1,utc.tm_mday,utc.tm_hour,utc.tm_min,utc.tm_sec,unsigned(epochMs%1000));return text;}
}

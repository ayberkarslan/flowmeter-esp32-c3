#pragma once
#include <stdint.h>

namespace TimeModel {
constexpr uint64_t MIN_EPOCH_MS = 1577836800000ULL; // 2020-01-01 UTC
constexpr uint64_t MAX_EPOCH_MS = 4102444800000ULL; // 2100-01-01 UTC
struct Anchor {
  uint64_t epochMs=0;
  int64_t monoUs=0;
  bool set(uint64_t epoch,int64_t mono) {
    if(epoch<MIN_EPOCH_MS || epoch>=MAX_EPOCH_MS)return false;
    epochMs=epoch;monoUs=mono;return true;
  }
  uint64_t at(int64_t mono) const {
    if(!epochMs || mono<0)return 0;
    if(mono<monoUs){uint64_t delta=uint64_t(monoUs-mono)/1000;return epochMs>delta?epochMs-delta:0;}
    return epochMs+uint64_t(mono-monoUs)/1000;
  }
};
struct Button {
  bool candidate=false,stable=false,armed=false;
  uint32_t changedAt=0;
  bool update(bool pressed,uint32_t now) {
    if(pressed!=candidate){candidate=pressed;changedAt=now;}
    if(uint32_t(now-changedAt)<35)return false;
    if(!candidate)armed=true;
    if(candidate==stable)return false;
    stable=candidate;
    if(stable && armed){armed=false;return true;}
    return false;
  }
};
}

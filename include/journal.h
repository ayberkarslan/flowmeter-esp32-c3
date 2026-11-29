#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace Journal {
constexpr uint32_t MAGIC = 0x324D4C46; // FLM2, little endian.
enum Kind : uint32_t { Start = 1, Sample = 2, Stop = 3, Resume = 4, Clock = 5 };
struct Header {
  uint32_t magic, version, id, intervalMs;
  double pulsesPerLiter;
  char name[80], clientTime[32];
  uint8_t reserved[20];
  uint32_t crc;
};
struct Frame {
  uint32_t sequence, kind;
  uint64_t elapsedUs, pulses;
  uint32_t delta, spanUs, samples, crc;
};
static_assert(sizeof(Header) == 160, "journal header layout");
static_assert(sizeof(Frame) == 40, "journal frame layout");
inline uint32_t crc32(const void *buffer, size_t size) {
  const auto *bytes = static_cast<const uint8_t *>(buffer);
  uint32_t crc = 0xffffffff;
  for (size_t i=0; i<size; ++i) {
    crc ^= bytes[i];
    for (int b=0; b<8; ++b) crc = (crc>>1) ^ (0xedb88320u & (0u-(crc&1u)));
  }
  return ~crc;
}
template<typename T> inline void seal(T &value) { value.crc = crc32(&value, offsetof(T, crc)); }
inline bool valid(const Header &h) {
  return h.magic == MAGIC && h.version == 2 && h.intervalMs > 0 &&
    h.pulsesPerLiter >= 1 && h.pulsesPerLiter <= 100000 &&
    memchr(h.name, 0, sizeof(h.name)) && memchr(h.clientTime, 0, sizeof(h.clientTime)) &&
    h.crc == crc32(&h, offsetof(Header, crc));
}
inline bool valid(const Frame &f) {
  return f.kind >= Start && f.kind <= Clock && f.crc == crc32(&f, offsetof(Frame, crc));
}
// Clock frames retain the normal cumulative counters; their delta/span encode a UTC anchor.
// epoch=0 explicitly invalidates the previous boot's wall clock after a power interruption.
inline uint64_t clockEpoch(const Frame &f) {return uint64_t(f.spanUs)<<32 | f.delta;}
inline void setClockEpoch(Frame &f,uint64_t epoch) {f.delta=uint32_t(epoch);f.spanUs=uint32_t(epoch>>32);}
struct Timeline {
  uint64_t epoch=0, elapsed=0;
  void apply(const Frame &f) {
    if(f.kind==Start || f.kind==Resume){epoch=0;elapsed=f.elapsedUs;}
    if(f.kind==Clock){epoch=clockEpoch(f);elapsed=f.elapsedUs;}
  }
  uint64_t at(const Frame &f) const {return epoch && f.elapsedUs>=elapsed ? epoch+(f.elapsedUs-elapsed)/1000 : 0;}
};
inline bool follows(const Frame &next, const Frame &last) {
  return valid(next) && next.sequence > last.sequence && next.elapsedUs >= last.elapsedUs &&
    next.pulses >= last.pulses && next.samples >= last.samples;
}
}

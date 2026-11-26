#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace Journal {
constexpr uint32_t MAGIC = 0x324D4C46; // FLM2, little endian.
enum Kind : uint32_t { Start = 1, Sample = 2, Stop = 3, Resume = 4 };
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
  return f.kind >= Start && f.kind <= Resume && f.crc == crc32(&f, offsetof(Frame, crc));
}
inline bool follows(const Frame &next, const Frame &last) {
  return valid(next) && next.sequence == last.sequence+1 && next.elapsedUs >= last.elapsedUs &&
    next.pulses >= last.pulses && next.samples >= last.samples;
}
}

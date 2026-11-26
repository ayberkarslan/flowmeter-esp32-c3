#pragma once
#include <stdint.h>

struct Measurement {
  double hz;
  double litersPerMinute;
  double liters;
};

inline Measurement measure(uint64_t delta, uint64_t total, uint64_t elapsedUs, double k) {
  const double hz = elapsedUs ? double(delta) * 1000000.0 / elapsedUs : 0.0;
  return {hz, hz * 60.0 / k, double(total) / k};
}

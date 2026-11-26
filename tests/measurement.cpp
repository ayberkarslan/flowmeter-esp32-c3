#include <assert.h>
#include <cmath>
#include "measurement.h"
int main() {
  auto m = measure(361, 722, 1000000, 361);
  assert(std::abs(m.litersPerMinute - 60) < 1e-9);
  assert(std::abs(m.liters - 2) < 1e-9);
  m = measure(361, 361, 2000000, 361);
  assert(std::abs(m.litersPerMinute - 30) < 1e-9); // Delayed polling must not inflate flow.
  m = measure(0, 361, 1000000, 361);
  assert(m.litersPerMinute == 0 && m.liters == 1); // Flow stops; volume stays.
  const uint32_t before = UINT32_MAX - 2, after = 3;
  m = measure(uint32_t(after - before), 6, 1000000, 361);
  assert(m.hz == 6); // Counter wrap must preserve pulses.
}

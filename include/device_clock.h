#pragma once
#include <Arduino.h>
namespace DeviceClock {
bool sync(uint64_t epochMs);
uint64_t now();
uint64_t at(int64_t monoUs);
uint32_t generation();
String iso(uint64_t epochMs);
}

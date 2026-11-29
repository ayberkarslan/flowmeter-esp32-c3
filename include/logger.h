#pragma once
#include <Arduino.h>
#include "journal.h"

namespace Logger {
struct State {
  bool ready, storageReady, recording, hasRecord, recovered;
  uint32_t id, samples, bytes, totalBytes, liveSequence, commitUs, frameSequence, usbDropped;
  uint64_t pulses, recordPulses, recordUs, recordEpochMs;
  double hz, flow, liters, k;
  char name[80], error[144];
};
enum Operation { Start, Stop, Delete, Calibration };
struct Result { uint32_t token; int code; char error[144]; };
struct Event { uint32_t id; Journal::Frame frame; uint64_t epochMs; double k; char name[80]; };
void begin();
bool popEvent(Event &event);
State snapshot();
Result command(Operation operation, const String &name="", const String &time="", double k=0, uint32_t id=0);
String filePath(uint32_t id);
// id=0 preserves the original firmware's /flowmeter.txt.
bool readHeader(uint32_t id, Journal::Header &header, uint32_t &bytes);
String jsonFiles();
}

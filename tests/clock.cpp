#include "clock_model.h"
#include "journal.h"
#include <assert.h>
int main(){
  TimeModel::Anchor a;assert(a.at(1000)==0);
  assert(!a.set(100,0));assert(a.set(1795900000000ULL,5000000));
  assert(a.at(5250000)==1795900000250ULL);assert(a.at(4000000)==1795899999000ULL);
  assert(!a.set(TimeModel::MAX_EPOCH_MS,0));assert(a.at(5250000)==1795900000250ULL);
  TimeModel::Button b;
  assert(!b.update(false,0));assert(!b.update(false,50));
  assert(!b.update(true,100));assert(!b.update(false,110));assert(!b.update(true,120));
  assert(!b.update(true,140));assert(b.update(true,156));assert(!b.update(true,1000));
  assert(!b.update(false,1100));assert(!b.update(false,1140));assert(!b.update(true,1200));assert(b.update(true,1240));
  TimeModel::Button held;assert(!held.update(true,0));assert(!held.update(true,50));assert(!held.update(true,1000));
  assert(!held.update(false,1050));assert(!held.update(false,1100));assert(!held.update(true,1200));assert(held.update(true,1250));
  TimeModel::Button wrap;wrap.update(false,0xffffff00u);wrap.update(false,0xffffff40u);wrap.update(true,0xfffffff0u);assert(wrap.update(true,0x30u));
  Journal::Timeline timeline;Journal::Frame f={};f.kind=Journal::Clock;f.elapsedUs=100000;Journal::setClockEpoch(f,1795900000000ULL);Journal::seal(f);assert(Journal::valid(f));assert(Journal::clockEpoch(f)==1795900000000ULL);
  timeline.apply(f);f.kind=Journal::Sample;f.elapsedUs=350000;assert(timeline.at(f)==1795900000250ULL);
  f.kind=Journal::Resume;timeline.apply(f);f.kind=Journal::Sample;f.elapsedUs=450000;assert(timeline.at(f)==0);
  f.kind=Journal::Clock;Journal::setClockEpoch(f,0);timeline.apply(f);assert(timeline.at(f)==0);
}

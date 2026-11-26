#include "journal.h"
#include <assert.h>
#include <vector>
int main() {
  Journal::Header h={};h.magic=Journal::MAGIC;h.version=2;h.intervalMs=100;h.pulsesPerLiter=361;Journal::seal(h);assert(Journal::valid(h));
  h.name[0]='x';assert(!Journal::valid(h));Journal::seal(h);
  Journal::Frame start={};start.sequence=1;start.kind=Journal::Start;Journal::seal(start);
  Journal::Frame sample=start;sample.sequence=2;sample.kind=Journal::Sample;sample.elapsedUs=100000;sample.spanUs=100000;sample.delta=sample.pulses=36;sample.samples=1;Journal::seal(sample);
  assert(Journal::follows(sample,start));auto damaged=sample;damaged.pulses++;assert(!Journal::valid(damaged));
  auto resume=sample;resume.sequence=3;resume.kind=Journal::Resume;resume.delta=resume.spanUs=0;Journal::seal(resume);assert(Journal::follows(resume,sample));
  auto stopped=resume;stopped.sequence=4;stopped.kind=Journal::Stop;stopped.elapsedUs+=50000;Journal::seal(stopped);assert(Journal::follows(stopped,resume));
  // Every possible torn tail retains the preceding complete committed sample.
  for(size_t cut=0;cut<sizeof(sample);++cut) {
    std::vector<unsigned char> bytes(sizeof(start)+sizeof(sample)+cut);memcpy(bytes.data(),&start,sizeof(start));memcpy(bytes.data()+sizeof(start),&sample,sizeof(sample));memcpy(bytes.data()+sizeof(start)+sizeof(sample),&stopped,cut);
    Journal::Frame last={};bool any=false;
    for(size_t p=0;p+sizeof(sample)<=bytes.size();p+=sizeof(sample)){Journal::Frame f;memcpy(&f,bytes.data()+p,sizeof(f));if((!any&&Journal::valid(f))||(any&&Journal::follows(f,last))){last=f;any=true;}}
    assert(last.sequence==2&&last.pulses==36);
  }
  auto reversed=sample;reversed.sequence=3;reversed.pulses=0;Journal::seal(reversed);assert(!Journal::follows(reversed,sample));
}

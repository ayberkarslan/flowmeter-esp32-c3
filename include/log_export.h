#pragma once
#include <Arduino.h>
#include "journal.h"
class LogExport {
  int fd=-1;
  uint32_t limit=0,offset=0;
  bool legacy=false,any=false;
  Journal::Header header={};
  Journal::Frame last={};
  Journal::Timeline timeline;
public:
  String name,error;
  ~LogExport(){close();}
  bool open(uint32_t id);
  bool next(String &chunk);
  void close();
};

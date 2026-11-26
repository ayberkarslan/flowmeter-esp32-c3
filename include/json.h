#pragma once
#include <Arduino.h>
inline String quoted(const String &s) {
  String out="\"";
  for(size_t i=0;i<s.length();++i) { unsigned char c=s[i]; if(c=='"'||c=='\\') {out+='\\';out+=char(c);} else if(c<32) {char b[7];snprintf(b,sizeof(b),"\\u%04x",c);out+=b;} else out+=char(c); }
  return out+'"';
}

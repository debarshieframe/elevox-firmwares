#pragma once
// Static JSON builder. /data is polled many times a second; Arduino String reallocs on every
// append and stalls the sensing loop. One 12 KB buffer, no heap.
#include <stdio.h>
#include <stdint.h>
#include <string.h>

const size_t JSON_CAP = 12288;
char jsonBuf[JSON_CAP];
size_t jsonAt = 0;

inline void jClear() { jsonAt = 0; jsonBuf[0] = 0; }
inline void jAdd(const char* s) { while (s && *s && jsonAt + 1 < JSON_CAP) jsonBuf[jsonAt++] = *s++; }
inline void jAddc(char c) { if (jsonAt + 1 < JSON_CAP) jsonBuf[jsonAt++] = c; }
inline void jAddu(uint32_t v) {
  char t[11]; char* p = t + 10; *p = 0;
  do { *--p = (char)('0' + (v % 10)); v /= 10; } while (v);
  jAdd(p);
}
inline void jAddi(int v) { if (v < 0) { jAddc('-'); jAddu((uint32_t)(-v)); } else jAddu((uint32_t)v); }
inline void jAddf(float v, int dec) {
  if (jsonAt + 1 >= JSON_CAP) return;
  int n = snprintf(jsonBuf + jsonAt, JSON_CAP - jsonAt, "%.*f", dec, (double)v);
  if (n < 0) return;
  size_t room = JSON_CAP - jsonAt - 1;
  jsonAt += (size_t)n < room ? (size_t)n : room;
}
inline void jAddb(bool v) { jAdd(v ? "true" : "false"); }
inline void jEsc(const char* s) {
  for (; s && *s; s++) {
    uint8_t ch = (uint8_t)*s;
    if (ch == '"' || ch == '\\') { jAddc('\\'); jAddc((char)ch); }
    else if (ch < 0x20) { char u[8]; snprintf(u, sizeof(u), "\\u%04x", ch); jAdd(u); }
    else jAddc((char)ch);
  }
}
inline void jQuoted(const char* s) { jAddc('"'); jEsc(s ? s : ""); jAddc('"'); }
inline void jDone() { jsonBuf[jsonAt] = 0; }

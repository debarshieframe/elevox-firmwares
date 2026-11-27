#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

// EEPROM-shaped view of one 2048-byte NVS blob, so the v8.0.1 settings headers
// (fixed offsets, get/put/commit) run unchanged. Wi-Fi profiles are NOT stored here.
class NvsBlob {
public:
  static const int SIZE = 2048;
  void begin() {
    memset(buf, 0xFF, sizeof(buf));
    dirty = false;
    Preferences prefs;
    if (!prefs.begin("cfg", true)) return;
    size_t n = prefs.getBytes("blob", buf, sizeof(buf));
    prefs.end();
    if (n != sizeof(buf)) memset(buf, 0xFF, sizeof(buf));
  }
  template<typename T>
  void get(int addr, T& out) const {
    if (addr < 0 || addr + (int)sizeof(T) > SIZE) { memset(&out, 0, sizeof(T)); return; }
    memcpy(&out, buf + addr, sizeof(T));
  }
  template<typename T>
  const T& put(int addr, const T& value) {
    if (addr >= 0 && addr + (int)sizeof(T) <= SIZE) {
      memcpy(buf + addr, &value, sizeof(T));
      dirty = true;
    }
    return value;
  }
  uint8_t read(int addr) const {
    if (addr < 0 || addr >= SIZE) return 0xFF;
    return buf[addr];
  }
  void write(int addr, uint8_t value) {
    if (addr < 0 || addr >= SIZE) return;
    buf[addr] = value;
    dirty = true;
  }
  bool commit() {
    if (!dirty) return true;
    Preferences prefs;
    if (!prefs.begin("cfg", false)) return false;
    size_t n = prefs.putBytes("blob", buf, sizeof(buf));
    prefs.end();
    if (n != sizeof(buf)) return false;
    dirty = false;
    return true;
  }
private:
  uint8_t buf[SIZE];
  bool dirty = false;
};

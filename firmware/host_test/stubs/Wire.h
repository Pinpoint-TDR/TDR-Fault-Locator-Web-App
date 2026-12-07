#pragma once
#include <Arduino.h>
// Writes to the Si5351 (0x60) land in regs[]. present[] says which I2C addresses answer: only the Si5351 unless a host
// test plugs in more (the OLED at 0x3C / 0x3D), or unplugs the Si5351.
struct TwoWire {
  uint8_t regs[256] = {0}; uint8_t buf[64]; int n = 0; int rdReg = 0; uint8_t addr = 0;
  bool present[128] = {};
  TwoWire() { present[0x60] = true; }
  void begin(int, int, uint32_t) {}
  void setClock(uint32_t) {}
  void beginTransmission(uint8_t a) { addr = a; n = 0; }
  size_t write(uint8_t v) { if (n < 64) buf[n++] = v; return 1; }
  size_t write(const uint8_t* p, size_t len) { for (size_t i = 0; i < len; i++) write(p[i]); return len; }
  uint8_t endTransmission(bool = true) {
    if (!present[addr & 0x7F]) return 2;                                   // NACK on address
    if (addr == 0x60) { if (n >= 2) for (int i = 1; i < n; i++) regs[(buf[0] + i - 1) & 0xFF] = buf[i]; else if (n == 1) rdReg = buf[0]; }
    return 0;
  }
  uint8_t requestFrom(uint8_t a, uint8_t) { return present[a & 0x7F] ? 1 : 0; }
  int read() { return regs[rdReg]; }   // status register (0) reads 0: SYS_INIT clear, both PLLs locked
};
static TwoWire Wire;

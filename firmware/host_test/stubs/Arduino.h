#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
// macOS and some other C libraries define these as macros (LINE_MAX is 2048 there). The firmware must not use them as names.
#define LINE_MAX 2048
#ifndef ESP_ARDUINO_VERSION_MAJOR
#define ESP_ARDUINO_VERSION_MAJOR 3
#endif
#define IRAM_ATTR
#define INPUT 0
#define INPUT_PULLDOWN 1
#define OUTPUT 2
#define HIGH 1
#define LOW 0
#define FALLING 2
#define ADC_11db 3
#define digitalPinToInterrupt(p) (p)
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
inline void attachInterrupt(int, void (*)(), int) {}
inline void analogReadResolution(int) {}
inline void analogSetPinAttenuation(int, int) {}
inline int analogRead(int) { return 0; }
inline unsigned long g_millis = 0;                       // tests set this to move time
inline unsigned long millis() { return g_millis; }
inline unsigned long micros() { return 0; }
inline void delay(unsigned long) {}
inline void yield() {}
struct hw_timer_s; typedef hw_timer_s hw_timer_t;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
inline hw_timer_t* timerBegin(uint32_t) { return nullptr; }
inline void timerAttachInterrupt(hw_timer_t*, void (*)()) {}
inline void timerAlarm(hw_timer_t*, uint64_t, bool, uint64_t) {}
inline void timerRestart(hw_timer_t*) {}
#else
inline hw_timer_t* timerBegin(uint8_t, uint16_t, bool) { return nullptr; }
inline void timerAttachInterrupt(hw_timer_t*, void (*)(), bool) {}
inline void timerAlarmWrite(hw_timer_t*, uint64_t, bool) {}
inline void timerAlarmEnable(hw_timer_t*) {}
inline void timerWrite(hw_timer_t*, uint64_t) {}
#endif
#include <string>
// Serial for host tests: tests put bytes in `in`; everything the firmware prints goes to `log`
// (and to stderr when `echo` is true); packet bytes go to stdout, or into `bin` when `capture` is true.
struct HardwareSerial {
  std::string in, log, bin; size_t pos = 0; bool echo = false, capture = false;
  void begin(unsigned long) {}
  int available() { return (int)(in.size() - pos); }
  int read() { return pos < in.size() ? (unsigned char)in[pos++] : -1; }
  void flush() {}
  void feed(const char* s) { in += s; }
  void reset() { in.clear(); log.clear(); bin.clear(); pos = 0; }
  size_t write(const uint8_t* b, size_t n) { if (capture) { bin.append((const char*)b, n); return n; } return fwrite(b, 1, n, stdout); }
  void println(const char* s) { log += s; log += "\n"; if (echo) fprintf(stderr, "%s\n", s); }
  __attribute__((format(printf, 2, 3))) void printf(const char* f, ...) { char t[160]; va_list ap; va_start(ap, f); vsnprintf(t, sizeof t, f, ap); va_end(ap); log += t; if (echo) fputs(t, stderr); }
};
inline HardwareSerial Serial;

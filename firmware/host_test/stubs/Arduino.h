#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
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
// Host tests move time on themselves: g_ms is the clock, delay() advances it.
inline unsigned long g_ms = 0;
inline unsigned long millis() { return g_ms; }
inline unsigned long micros() { return g_ms * 1000UL; }
inline void delay(unsigned long ms) { g_ms += ms; }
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
// Binary writes (sweep packets) go to stdout. Text lines go to stderr and are also kept in txt[] for host tests to check.
// Host tests put bytes "from the app" into rx[] with hostFeed().
struct HardwareSerial {
  char rx[4096]; size_t rxHead = 0, rxTail = 0;
  char txt[32768]; size_t txtLen = 0; bool quiet = false;
  void begin(unsigned long) {}
  int available() { return (int)(rxTail - rxHead); }
  int read() { return rxHead < rxTail ? (unsigned char)rx[rxHead++] : -1; }
  void flush() {}
  size_t write(const uint8_t* b, size_t n) { return fwrite(b, 1, n, stdout); }
  void keep(const char* s) { size_t k = strlen(s); if (txtLen + k < sizeof(txt)) { memcpy(txt + txtLen, s, k); txtLen += k; txt[txtLen] = 0; } }
  void println(const char* s) { keep(s); keep("\n"); if (!quiet) fprintf(stderr, "%s\n", s); }
  __attribute__((format(printf, 2, 3))) void printf(const char* f, ...) {
    char b[256]; va_list ap; va_start(ap, f); vsnprintf(b, sizeof(b), f, ap); va_end(ap);
    keep(b); if (!quiet) fputs(b, stderr);
  }
};
static HardwareSerial Serial;
static inline void hostFeed(const char* s) { while (*s && Serial.rxTail < sizeof(Serial.rx)) Serial.rx[Serial.rxTail++] = *s++; }

#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <string>
#include "Adafruit_GFX.h"
#define SSD1306_SWITCHCAPVCC 0x02
#define SSD1306_WHITE 1
// host_test stub: same names and argument lists as Adafruit_SSD1306 v2.5.x, so the firmware compiles.
// It draws nothing but counts calls and remembers the text of the last frame, so tests can check them.
inline int         g_oled_display_calls = 0;     // how many times a frame was pushed to the screen
inline int         g_oled_begin_calls   = 0;
inline void (*g_oled_on_display)() = nullptr;    // tests set this to look at the sampler at the moment of a draw
inline std::string g_oled_frame;                 // text drawn since the last clearDisplay(), joined with '|'
class Adafruit_SSD1306 {
 public:
  Adafruit_SSD1306(uint8_t, uint8_t, TwoWire*, int8_t = -1, uint32_t = 400000UL, uint32_t = 100000UL) {}
  bool begin(uint8_t = SSD1306_SWITCHCAPVCC, uint8_t = 0, bool = true, bool = true) { g_oled_begin_calls++; return true; }
  void clearDisplay() { g_oled_frame.clear(); }
  void display() { g_oled_display_calls++; if (g_oled_on_display) g_oled_on_display(); }
  void setTextSize(uint8_t) {}
  void setTextColor(uint16_t) {}
  void setCursor(int16_t, int16_t) {}
  size_t print(const char* s) { g_oled_frame += s; g_oled_frame += "|"; return strlen(s); }
};

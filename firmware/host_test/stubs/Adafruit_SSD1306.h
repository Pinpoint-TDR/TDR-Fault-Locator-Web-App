#pragma once
#include <Arduino.h>
#include <Wire.h>
#define SSD1306_SWITCHCAPVCC 0x02
#define SSD1306_WHITE 1
// Host-test stand-in for the Adafruit SSD1306 library, with the same calls the firmware makes. It records the text of the
// three rows (cursor y 0 / 22 / 52) at each display(), and counts any display() made while the board is sweeping.
struct Adafruit_SSD1306 {
  char rows[3][64]; char shown[3][64]; int row = -1, displays = 0, drawnWhileSweeping = 0, beginCalls = 0;
  uint8_t addr = 0; bool periphBegin = true;
  bool (*isSweeping)() = nullptr;                       // set by the host test
  Adafruit_SSD1306(uint8_t, uint8_t, TwoWire*, int8_t, uint32_t, uint32_t) { memset(rows, 0, sizeof rows); memset(shown, 0, sizeof shown); }
  bool begin(uint8_t, uint8_t a, bool, bool pb) { beginCalls++; addr = a; periphBegin = pb; return true; }   // true even with no screen, like the real one
  void clearDisplay() { memset(rows, 0, sizeof rows); }
  void setTextColor(uint16_t) {}
  void setTextWrap(bool) {}
  void setTextSize(uint8_t) {}
  void setCursor(int16_t, int16_t y) { row = y < 16 ? 0 : y < 40 ? 1 : 2; }
  size_t print(const char* s) { if (row >= 0) strncat(rows[row], s, sizeof(rows[0]) - 1 - strlen(rows[row])); return strlen(s); }
  void display() { displays++; memcpy(shown, rows, sizeof shown); if (isSweeping && isSweeping()) drawnWhileSweeping++; }
};

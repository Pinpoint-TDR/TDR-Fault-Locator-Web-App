#ifndef RESULT_SCREEN_H
#define RESULT_SCREEN_H

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "result_parser.h"

// ---------------------------------------------------------------------------
// 1.3 in. 128x64 OLED (Adafruit 938, SSD1306, I2C 0x3C) on the same I2C bus as the Si5351
// (GPIO21 SDA / GPIO22 SCL, Si5351 = 0x60). Rev A schematic, screen header J8.
//
// RULE (Rev A schematic note): only draw between captures, never while sampling, or
// WARN: SAMPLER_OVERRUN comes back. One full redraw sends 1 KB over I2C, about 25 ms at 400 kHz.
// This class never draws by itself: setMessage()/setResult() only store text, and the main loop
// calls service() / drawNow() at moments when the sampler is not running.
//
// If the module is not plugged in (the POC board has none), begin() returns false and every
// other call does nothing, so the firmware works exactly as before.
// ---------------------------------------------------------------------------

#define SCREEN_I2C_ADDR    0x3C
#define SCREEN_WIDTH       128
#define SCREEN_HEIGHT      64
#define SCREEN_MIN_REDRAW_MS 200      // do not redraw more often than this

class ResultScreen {
public:
    ResultScreen() : oled(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1, 400000UL, 400000UL) {}

    // Call after Wire has been started (Si5351ClockGen::begin does that).
    bool begin() {
        present = false;
        Wire.beginTransmission(SCREEN_I2C_ADDR);
        if (Wire.endTransmission() != 0) return false;                 // nothing answers at 0x3C
        // reset = false (no reset pin), periphBegin = false (do not call Wire.begin() again)
        if (!oled.begin(SSD1306_SWITCHCAPVCC, SCREEN_I2C_ADDR, false, false)) return false;
        present = true;
        oled.clearDisplay();
        oled.display();
        return true;
    }

    bool isPresent() const { return present; }

    // Status text (READY, MEASURING, errors). Replaces a result on screen.
    void setMessage(const char* big, const char* small) {
        strncpy(msgBig, big, sizeof(msgBig) - 1);     msgBig[sizeof(msgBig) - 1] = '\0';
        strncpy(msgSmall, small, sizeof(msgSmall) - 1); msgSmall[sizeof(msgSmall) - 1] = '\0';
        showingResult = false;
        dirty = true;
    }

    // A result from the app. Ignored if it is the same as the one already on screen.
    void setResult(const ParsedResult& r) {
        if (showingResult && r.kind == res.kind && r.hasDistance == res.hasDistance &&
            fabsf(r.meters - res.meters) < 0.005f) return;
        res = r;
        showingResult = true;
        dirty = true;
    }

    // Redraw only if something changed, the sampler is idle, and the last draw was long enough ago.
    void service(bool samplerBusy) {
        if (!present || !dirty || samplerBusy) return;
        if (millis() - lastDrawMs < SCREEN_MIN_REDRAW_MS) return;
        draw();
    }

    // Redraw at once. Only call when the sampler is not armed or capturing.
    void drawNow() {
        if (!present || !dirty) return;
        draw();
    }

private:
    Adafruit_SSD1306 oled;
    bool     present       = false;
    bool     dirty         = false;
    bool     showingResult = false;
    uint32_t lastDrawMs    = 0;
    char     msgBig[12]    = "";
    char     msgSmall[24]  = "";
    ParsedResult res       = { RES_UNKNOWN, false, 0.0f };

    void draw() {
        oled.clearDisplay();
        oled.setTextColor(SSD1306_WHITE);
        oled.setTextSize(1);
        oled.setCursor(0, 0);
        oled.print("TDR FAULT LOCATOR");

        if (showingResult) {
            char mLine[16], ftLine[16];
            resultDistanceText(res, mLine, sizeof(mLine), ftLine, sizeof(ftLine));
            oled.setTextSize(2);
            oled.setCursor(0, 12);
            oled.print(resultTypeText(res.kind));
            if (res.hasDistance) {
                oled.setTextSize(3);
                oled.setCursor(0, 32);
                oled.print(mLine);
                oled.setTextSize(1);
                oled.setCursor(0, 56);
                oled.print(ftLine);
            }
        } else {
            oled.setTextSize(2);
            oled.setCursor(0, 20);
            oled.print(msgBig);
            oled.setTextSize(1);
            oled.setCursor(0, 44);
            oled.print(msgSmall);
        }
        oled.display();
        dirty      = false;
        lastDrawMs = millis();
    }
};

#endif

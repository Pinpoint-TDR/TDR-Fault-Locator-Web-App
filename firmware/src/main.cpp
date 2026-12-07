#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "si5351_driver.h"
#include "adc_sampler.h"
#include "serial_protocol.h"

#define FW_BUILD       12   // matches the web app build; printed as "INFO: FW=12" at boot and on 'V'

#define PIN_SDA        21
#define PIN_SCL        22
#define PIN_PULSE_EN   -1   // not wired in the POC (pulse driver always on); set a GPIO here if you add an enable. GPIO17 is PSRAM on WROVER boards.
#define PIN_SWEEP_SYNC 27
#define PIN_ADC_INPUT  34   // WAVE output of the sampler (POC schematic), ADC1_CH6, input-only

// Final board: I2C OLED on the enclosure lid (Adafruit 938, SSD1306 128x64) on the 4-pin header, sharing the bus with the
// Si5351 (0x60). Its address is set by a jumper on its back (0x3C or 0x3D), so both are tried. Everything works the
// same with the screen unplugged.
#define OLED_W           128
#define OLED_H           64
#define HOST_TIMEOUT_MS  2000   // nothing from the app for this long (once it has sent an 'H'): stop sweeping, show "No laptop"
#define RESULT_WAIT_MS   300    // after 'I', wait this long for the app's 'R' so the screen changes once, not twice
#define MAX_MISSED_OK    2      // the app keeps a sweep that missed at most this many slots (SerialDevice.MAX_MISSED, js/device.js)

// Commands from the app (single bytes; 'R' is followed by text up to a newline):
//   S  start sweeping          I  stop sweeping           H  heartbeat, every 500 ms
//   V  print "INFO: FW=12"     R:<label>|<big>|<note>\n   result for the screen, sent after each capture
// Labels and notes fit 21 characters, the big middle line 10.

enum SystemState { STATE_POST, STATE_IDLE, STATE_SWEEPING, STATE_ERROR };

SystemState  currentState = STATE_POST;
Si5351ClockGen clockGen;
ETSSampler   sampler;
uint32_t     sweepCounter = 0;
uint32_t     lastArmMs    = 0;
uint32_t     lastWarnMs   = 0;
static uint16_t sendBuffer[SAMPLES_PER_SWEEP];   // F6: copy of the finished sweep, sent while the next one is captured

// ---- screen
Adafruit_SSD1306 oled(OLED_W, OLED_H, &Wire, -1, 400000UL, 400000UL);   // leave the bus at 400 kHz after each update, like the Si5351 driver set it
static bool     oledOk      = false;
static char     screenText[64] = "Ready||Hold button to measure";   // "small label|BIG|small note"
static bool     resultIn    = false;    // the app sent this capture's result
static bool     screenDirty = false;    // redraw at the next chance, which is never during a sweep
static uint32_t drawAtMs    = 0;
// ---- errors shown on the screen
static bool     errClock    = false;    // Si5351 not answering or PLL not locked at boot; stays up until reboot
static bool     errLaptop   = false;    // heartbeat timed out; clears as soon as the app talks again
static bool     warnDrop    = false;    // last capture: more than half the sweeps were thrown out for missed slots
static uint32_t totalSweeps = 0, droppedSweeps = 0;   // this capture, reset on 'S'
// ---- link to the app
static bool     hostSeen    = false;    // an 'H' has arrived since boot. Older app builds never send one, so no timeout for them.
static uint32_t lastHostMs  = 0;
static char     rxLine[64];
static uint8_t  rxLen       = 0;
static bool     rxResult    = false;    // in the middle of an 'R' line
static uint32_t rxStartMs   = 0;

static inline void pulseEnable(bool on) {
    if (PIN_PULSE_EN >= 0) digitalWrite(PIN_PULSE_EN, on ? HIGH : LOW);
}

static void enterSweeping() {
    sampler.arm();
    lastArmMs  = millis();
    lastWarnMs = lastArmMs;
    currentState = STATE_SWEEPING;
}

static void enterIdle() {
    sampler.disarm();
    currentState = STATE_IDLE;
}

// ---------------------------------------------------------------- screen
// A full update is about 25 ms of I2C, so it is NEVER done while sweeping: that brings the SAMPLER_OVERRUN errors back.
// The only draws are at boot, on 'S' just before arm(), and from loop() when the board is not sweeping.

static void setupScreen() {
    static const uint8_t addrs[] = { 0x3C, 0x3D };
    for (uint8_t a : addrs) {
        Wire.beginTransmission(a);
        if (Wire.endTransmission() != 0) continue;   // nothing answers here. (oled.begin() says true even with no screen.)
        oledOk = oled.begin(SSD1306_SWITCHCAPVCC, a, true, false);   // false: don't call Wire.begin() again, the Si5351 set it up
        if (oledOk) { Serial.printf("INFO: OLED at 0x%02X\n", a); return; }
    }
    Serial.println("INFO: NO_OLED");
}

// Three lines: small label (21 characters), big middle (10), small note (21).
static void draw3(const char* a, const char* b, const char* c) {
    if (!oledOk) return;
    oled.clearDisplay();
    oled.setTextColor(SSD1306_WHITE);
    oled.setTextWrap(false);
    oled.setTextSize(1); oled.setCursor(0, 0);  oled.print(a);
    oled.setTextSize(2); oled.setCursor(0, 22); oled.print(b);
    oled.setTextSize(1); oled.setCursor(0, 52); oled.print(c);
    oled.display();
}

// "label|BIG|note" -> draw3. When most sweeps were dropped, the note line says so instead.
static void drawResult(const char* r) {
    char buf[sizeof(screenText)];
    strncpy(buf, r, sizeof(buf) - 1); buf[sizeof(buf) - 1] = 0;
    const char* p[3] = { buf, "", "" };
    char* s = strchr(buf, '|');
    if (s) { *s = 0; p[1] = s + 1; s = strchr(s + 1, '|'); if (s) { *s = 0; p[2] = s + 1; } }
    if (warnDrop) p[2] = "Dropping sweeps!";
    draw3(p[0], p[1], p[2]);
}

// What the screen should show now. Errors first: the board catches these itself, so they show even when the app is gone.
static void drawScreen() {
    if (errClock)                { draw3("ERROR", "No clock", "Check clock board"); return; }
    if (errLaptop)               { draw3("ERROR", "No laptop", "Check USB / app");  return; }
    if (warnDrop && !resultIn)   { draw3("WARNING", "Dropping", "sweeps, see app"); return; }
    drawResult(screenText);
}

static void redrawSoon(uint32_t delayMs) { screenDirty = true; drawAtMs = millis() + delayMs; }

// ---------------------------------------------------------------- commands from the app
static void onCommand(char c) {
    switch (c) {
    case 'S':
        if (currentState != STATE_IDLE) break;           // the app repeats 'S' every second until sweeps arrive
        totalSweeps = droppedSweeps = 0;
        warnDrop = false;
        resultIn = false;
        strcpy(screenText, "Stopped||Result on laptop");  // shown after 'I' if the app sends no result
        screenDirty = false;
        draw3("Measuring...", "", "Keep holding button"); // BEFORE arm(): never draw during a sweep
        enterSweeping();
        break;
    case 'I':
        if (currentState != STATE_SWEEPING) break;
        enterIdle();
        warnDrop = totalSweeps > 0 && droppedSweeps * 2 > totalSweeps;
        redrawSoon(RESULT_WAIT_MS);                       // the app's 'R' normally follows within a few ms
        break;
    case 'H':
        hostSeen = true;
        break;
    case 'V':
        Serial.printf("INFO: FW=%d\n", FW_BUILD);
        break;
    case 'R':
        rxResult = true; rxLen = 0; rxStartMs = millis();
        break;
    default:                                              // newlines and anything else
        break;
    }
}

static void onResultLine(const char* s) {
    if (*s == ':') s++;
    strncpy(screenText, s, sizeof(screenText) - 1); screenText[sizeof(screenText) - 1] = 0;
    resultIn = true;
    redrawSoon(0);                                        // drawn as soon as the board is not sweeping
}

// Reads everything waiting, without blocking. An 'R' line is collected byte by byte, so its text (the 'S' in "Short")
// is never taken as a command, even if it arrives in pieces.
static void readHost() {
    while (Serial.available() > 0) {
        const int b = Serial.read(); if (b < 0) break;
        const char c = (char)b;
        lastHostMs = millis();
        if (errLaptop) { errLaptop = false; redrawSoon(0); }   // the app is back
        if (rxResult) {
            if (c == '\n' || c == '\r') { rxLine[rxLen] = 0; rxResult = false; onResultLine(rxLine); }
            else if (rxLen < sizeof(rxLine) - 1 && c >= 0x20 && c <= 0x7E) rxLine[rxLen++] = c;
            continue;
        }
        onCommand(c);
    }
    if (rxResult && millis() - rxStartMs > 200) rxResult = false;   // half a line that never finished: drop it
}

// Laptop gone (USB data unplugged, app or tab closed, browser frozen): stop sweeping and say so on the screen.
static void checkHost() {
    if (!hostSeen || errLaptop || millis() - lastHostMs <= HOST_TIMEOUT_MS) return;
    if (currentState == STATE_SWEEPING) {               // the capture never finished, so there is no result to come
        enterIdle();
        strcpy(screenText, "Stopped||Capture again");
        resultIn = false; warnDrop = false;
    }
    errLaptop = true;
    Serial.println("WARN: NO_HEARTBEAT");
    redrawSoon(0);
}

void setup() {
    Serial.begin(SERIAL_BAUD);
    if (PIN_PULSE_EN >= 0) pinMode(PIN_PULSE_EN, OUTPUT);
    pulseEnable(false);
    Serial.printf("INFO: FW=%d\n", FW_BUILD);

    const bool clockOk = clockGen.begin(PIN_SDA, PIN_SCL);   // also starts Wire on 21/22 at 400 kHz
    setupScreen();                                           // after the Si5351, on the same bus
    if (!clockOk) {
        currentState = STATE_ERROR;
        errClock = true;
        drawScreen();                                        // "No clock" stays up until reboot
        Serial.println("ERR: SI5351_I2C_FAILED");
        return;
    }

    sampler.init(PIN_SWEEP_SYNC, PIN_ADC_INPUT);

    // F5: time 100 analogRead() calls. One read must be well under the 100 us sample slot.
    {
        uint32_t t0 = micros();
        for (int k = 0; k < 100; k++) (void)analogRead(PIN_ADC_INPUT);
        Serial.printf("INFO: ADC_US=%.1f\n", (micros() - t0) / 100.0f);
    }
    pulseEnable(true);
    currentState = STATE_IDLE;
    drawScreen();                                            // "Ready"
    Serial.println("POST_PASSED: SYSTEM_READY");
}

void loop() {
    readHost();
    checkHost();

    switch (currentState) {
        case STATE_IDLE:
            break;

        case STATE_SWEEPING:
            if (sampler.captureSweep()) {
                sweepCounter++;
                // F6: copy the sweep and re-arm at once, so the next beat (100 ms later) is not missed while
                // this packet is being sent. Without the copy the send had to finish first (about 5 sweeps/s).
                memcpy(sendBuffer, ETSSampler::sampleBuffer, sizeof(sendBuffer));
                const uint32_t missed    = ETSSampler::missedSlots;    // read before arm() resets them
                const int      firstMiss = (int)ETSSampler::firstMissIdx;
                totalSweeps++;
                if (missed > MAX_MISSED_OK) droppedSweeps++;           // the app drops these (screen: "Dropping sweeps")
                if (missed > 0) {      // must print BEFORE the packet; the app pairs it with that sweep
                    Serial.printf("WARN: SAMPLER_OVERRUN idx=%d missed=%u\n", firstMiss, (unsigned)missed);
                }
                SerialProtocol::sendPacket(sendBuffer, SAMPLES_PER_SWEEP, sweepCounter);
                Serial.flush();        // DEMO-2 FIX: wait until the packet is fully out ...
                sampler.arm();         // ... THEN arm, so no sweep is ever sampled during a serial send
                lastArmMs = millis();  // (back to ~5 sweeps/s, like the 0-overrun run at 9:52)
            } else if (millis() - lastArmMs > 1000 && millis() - lastWarnMs > 1000) {
                Serial.println("WARN: NO_SWEEP_SYNC");   // GPIO27 beat signal missing
                lastWarnMs = millis();
            }
            break;

        case STATE_ERROR:
            pulseEnable(false);
            Serial.println("ERR: SI5351_I2C_FAILED");
            delay(2000);   // repeat so a host that connects late still sees it
            break;

        default:
            break;
    }

    // The screen is only ever drawn here when the board is not sweeping.
    if (screenDirty && currentState != STATE_SWEEPING && (int32_t)(millis() - drawAtMs) >= 0) {
        screenDirty = false;
        drawScreen();
    }
}

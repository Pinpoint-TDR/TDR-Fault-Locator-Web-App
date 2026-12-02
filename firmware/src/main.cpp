#include <Arduino.h>
#include "si5351_driver.h"
#include "adc_sampler.h"
#include "serial_protocol.h"
#include "result_screen.h"      // SCREEN: OLED on the Rev A board (header J8); does nothing if no screen is plugged in
#include "command_reader.h"     // SCREEN: reads S / I / "RES,..." from the app

#define PIN_SDA        21
#define PIN_SCL        22
#define PIN_PULSE_EN   -1   // not wired in the POC (pulse driver always on); set a GPIO here if you add an enable. GPIO17 is PSRAM on WROVER boards.
#define PIN_SWEEP_SYNC 27
#define PIN_ADC_INPUT  34   // WAVE output of the sampler (POC schematic), ADC1_CH6, input-only

enum SystemState { STATE_POST, STATE_IDLE, STATE_SWEEPING, STATE_ERROR };

SystemState  currentState = STATE_POST;
Si5351ClockGen clockGen;
ETSSampler   sampler;
uint32_t     sweepCounter = 0;
uint32_t     lastArmMs    = 0;
uint32_t     lastWarnMs   = 0;
static uint16_t sendBuffer[SAMPLES_PER_SWEEP];   // F6: copy of the finished sweep, sent while the next one is captured

ResultScreen screen;                              // SCREEN
CommandReader cmdReader;                          // SCREEN: a result line from the app ("RES,OPEN,9.30\n") is collected here

static inline void pulseEnable(bool on) {
    if (PIN_PULSE_EN >= 0) digitalWrite(PIN_PULSE_EN, on ? HIGH : LOW);
}

static void enterSweeping() {
    screen.setMessage("MEASURING", "");           // SCREEN: sampler is not armed yet, so drawing now is safe
    screen.drawNow();
    sampler.arm();
    lastArmMs  = millis();
    lastWarnMs = lastArmMs;
    currentState = STATE_SWEEPING;
}

static void enterIdle() {
    sampler.disarm();
    currentState = STATE_IDLE;
}

void setup() {
    Serial.begin(SERIAL_BAUD);
    if (PIN_PULSE_EN >= 0) pinMode(PIN_PULSE_EN, OUTPUT);
    pulseEnable(false);

    const bool clockOk = clockGen.begin(PIN_SDA, PIN_SCL);   // also starts the I2C bus the screen shares

    // SCREEN: Wire is running now whether or not the clock chip answered, so the screen can show a clock error too.
    if (screen.begin()) Serial.println("INFO: SCREEN=OK");
    else                Serial.println("INFO: SCREEN=ABSENT");

    if (!clockOk) {
        currentState = STATE_ERROR;
        screen.setMessage("CLOCK ERR", "Si5351 not found");
        screen.drawNow();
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
    screen.setMessage("READY", "Waiting for app");
    screen.drawNow();
    Serial.println("POST_PASSED: SYSTEM_READY");
}

// SCREEN: one complete line from the app. Only "RES,..." lines are used; anything else is ignored.
static void handleLine(const char* line) {
    ParsedResult r;
    if (parseResultLine(line, r)) screen.setResult(r);   // stored only: it is drawn between captures (see loop)
}

void loop() {
    // Read everything that has arrived. 'S' starts a measurement and 'I' stops it (as before);
    // a line that starts with 'R' is a result for the screen (see command_reader.h).
    while (Serial.available() > 0) {
        switch (cmdReader.feed((char)Serial.read(), millis())) {
            case CMD_START: if (currentState == STATE_IDLE)     enterSweeping(); break;
            case CMD_STOP:  if (currentState == STATE_SWEEPING) enterIdle();     break;
            case CMD_LINE:  handleLine(cmdReader.line());                        break;
            default: break;
        }
    }

    switch (currentState) {
        case STATE_IDLE:
            screen.service(ETSSampler::capturing);               // SCREEN: sampler is stopped, so a redraw is safe
            break;

        case STATE_SWEEPING:
            if (sampler.captureSweep()) {
                sweepCounter++;
                // F6: copy the sweep and re-arm at once, so the next beat (100 ms later) is not missed while
                // this packet is being sent. Without the copy the send had to finish first (about 5 sweeps/s).
                memcpy(sendBuffer, ETSSampler::sampleBuffer, sizeof(sendBuffer));
                const uint32_t missed    = ETSSampler::missedSlots;    // read before arm() resets them
                const int      firstMiss = (int)ETSSampler::firstMissIdx;
                if (missed > 0) {      // must print BEFORE the packet; the app pairs it with that sweep
                    Serial.printf("WARN: SAMPLER_OVERRUN idx=%d missed=%u\n", firstMiss, (unsigned)missed);
                }
                SerialProtocol::sendPacket(sendBuffer, SAMPLES_PER_SWEEP, sweepCounter);
                Serial.flush();        // DEMO-2 FIX: wait until the packet is fully out ...
                screen.service(false); // SCREEN: not armed and not capturing, so this is the one safe moment while sweeping (about 25 ms, well inside the 100 ms before the next sync)
                sampler.arm();         // ... THEN arm, so no sweep is ever sampled during a serial send
                lastArmMs = millis();  // (back to ~5 sweeps/s, like the 0-overrun run at 9:52)
            } else if (!ETSSampler::capturing && millis() - lastArmMs > 1000 && millis() - lastWarnMs > 1000) {   // SCREEN: not while a sweep is being sampled
                Serial.println("WARN: NO_SWEEP_SYNC");   // GPIO27 beat signal missing
                sampler.disarm();                        // SCREEN: stop the sync interrupt while drawing, then listen again
                screen.setMessage("NO SYNC", "no sweep signal");
                screen.drawNow();
                sampler.arm();
                lastWarnMs = millis();
            }
            break;

        case STATE_ERROR:
            pulseEnable(false);
            Serial.println("ERR: SI5351_I2C_FAILED");
            screen.service(false);   // SCREEN: sampler never started in this state
            delay(2000);   // repeat so a host that connects late still sees it
            break;

        default:
            break;
    }
}

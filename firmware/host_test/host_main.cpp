// Runs the real main.cpp (setup() and loop()) on a computer, with a fake Serial, fake sampler flags and a fake screen,
// and checks the behaviour the Rev A board depends on:
//   * the screen is never drawn while the sampler is armed or capturing (that is what brings SAMPLER_OVERRUN back)
//   * "RES,SHORT,..." never starts a measurement
//   * a finished sweep is sent as a good packet, the overrun warning comes before it, and the sampler is re-armed
//   * NO_SWEEP_SYNC, clock failure and "no screen" paths
#include <Arduino.h>
#include <Wire.h>
#include "main.cpp"
static int bad = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)
static bool has(const char* s) { return g_oled_frame.find(s) != std::string::npos; }
static bool logHas(const char* s) { return Serial.log.find(s) != std::string::npos; }

static int busyDraws = 0;                       // draws that happened while the sampler was armed or capturing
static void onDraw() { if (ETSSampler::armed || ETSSampler::capturing) busyDraws++; }

static void tick(const char* in = "", unsigned long ms = 10) { Serial.feed(in); g_millis += ms; loop(); }
// What the sampler does when a full sweep has been captured (the interrupt is not run on the host).
static void sweepFinished(uint32_t missed = 0, int16_t firstMiss = -1) {
    for (int i = 0; i < SAMPLES_PER_SWEEP; i++) ETSSampler::sampleBuffer[i] = (uint16_t)((i * 3) & 0x0FFF);
    ETSSampler::armed = false; ETSSampler::capturing = false; ETSSampler::sweepReady = true;
    ETSSampler::missedSlots = missed; ETSSampler::firstMissIdx = firstMiss;
}
static void freshBoot() {
    Serial.reset(); Serial.capture = true; currentState = STATE_POST; sweepCounter = 0;
    ETSSampler::armed = ETSSampler::capturing = ETSSampler::sweepReady = false;
    g_millis += 5000; setup();
}

int main() {
    g_oled_on_display = onDraw;
    g_millis = 1000;

    // ---------------- normal boot, screen present ----------------
    freshBoot();
    CHECK(currentState == STATE_IDLE);
    CHECK(logHas("INFO: SCREEN=OK") && logHas("POST_PASSED: SYSTEM_READY") && !logHas("ERR:"));
    CHECK(has("READY") && has("Waiting for app"));
    CHECK(logHas("INFO: SCREEN=OK") < logHas("POST_PASSED: SYSTEM_READY") + 1);

    // a result line in IDLE must not start a measurement (the S in SHORT, the I in RESISTIVE)
    tick("RES,SHORT,2.97\n"); tick("RES,RESISTIVE,1.7\n"); tick("RES,INTERMITTENT\n");
    CHECK(currentState == STATE_IDLE && !ETSSampler::armed);

    // ...and it is drawn in IDLE (the sampler is stopped)
    g_millis += 500; tick("RES,OPEN,9.30\n");
    CHECK(has("OPEN|") && has("9.30 m") && has("30.5 ft"));

    // a line that arrives in two pieces works
    tick("RES,SHO"); tick("RT,4.50\n", 20); g_millis += 500; tick();
    CHECK(has("SHORT|") && has("4.50 m") && currentState == STATE_IDLE);

    // bad lines are ignored and the old result stays
    tick("RES,OPEN,abc\n"); tick("RES,OPEN\n"); tick("hello\n"); g_millis += 500; tick();
    CHECK(has("SHORT|") && has("4.50 m"));

    // ---------------- start measuring ----------------
    int calls = g_oled_display_calls; busyDraws = 0;
    tick("S");
    CHECK(currentState == STATE_SWEEPING && ETSSampler::armed);
    CHECK(has("MEASURING") && g_oled_display_calls == calls + 1);

    // results arriving while the sampler is armed or capturing are stored, not drawn
    calls = g_oled_display_calls;
    tick("RES,SHORT,2.97\n"); g_millis += 500; tick(); tick();
    CHECK(g_oled_display_calls == calls && currentState == STATE_SWEEPING && ETSSampler::armed);
    ETSSampler::armed = false; ETSSampler::capturing = true;               // the sync edge arrived: sampling
    g_millis += 500; tick(); tick("RES,SHORT,2.98\n"); tick();
    CHECK(g_oled_display_calls == calls);

    // ---------------- a sweep finishes ----------------
    sweepFinished();
    Serial.log.clear(); Serial.bin.clear(); g_millis += 300; tick();
    CHECK(sweepCounter == 1);
    CHECK(Serial.bin.size() == 2010 && (uint8_t)Serial.bin[0] == 0x55 && (uint8_t)Serial.bin[1] == 0xAA);
    uint16_t crcSent = (uint16_t)((uint8_t)Serial.bin[2008] | ((uint8_t)Serial.bin[2009] << 8));
    CHECK(crcSent == SerialProtocol::crc16((const uint8_t*)Serial.bin.data() + 8, 2000));
    CHECK(!logHas("WARN"));
    CHECK(ETSSampler::armed);                                              // re-armed after the send
    CHECK(g_oled_display_calls == calls + 1 && has("SHORT|") && has("2.98 m") && has("9.8 ft"));   // the newest result, drawn once

    // the same result again: no redraw after the next sweep
    calls = g_oled_display_calls;
    tick("RES,SHORT,2.98\n"); sweepFinished(); g_millis += 300; tick();
    CHECK(sweepCounter == 2 && g_oled_display_calls == calls);

    // overrun warning: printed before the packet is sent, with the position and count the app parses
    sweepFinished(2, 412); Serial.log.clear(); Serial.bin.clear(); g_millis += 300; tick();
    CHECK(logHas("WARN: SAMPLER_OVERRUN idx=412 missed=2\n") && sweepCounter == 3 && Serial.bin.size() == 2010);
    CHECK(ETSSampler::missedSlots == 0 && ETSSampler::armed);              // arm() cleared the count for the next sweep

    // stop: back to IDLE, sampler off, last result stays on the screen
    tick("I");
    CHECK(currentState == STATE_IDLE && !ETSSampler::armed);
    tick("RES,NONE\n"); g_millis += 500; tick();
    CHECK(has("NO FAULT"));

    // ---------------- no sweep sync ----------------
    tick("S"); CHECK(currentState == STATE_SWEEPING && ETSSampler::armed);
    Serial.log.clear(); g_millis += 1500; tick();                          // armed for more than a second, no sync edge
    CHECK(logHas("WARN: NO_SWEEP_SYNC\n") && has("NO SYNC") && ETSSampler::armed);
    Serial.log.clear(); g_millis += 500; tick();
    CHECK(!logHas("NO_SWEEP_SYNC"));                                       // not repeated every pass
    g_millis += 1500; tick();
    CHECK(logHas("NO_SWEEP_SYNC"));                                        // but again after another second
    tick("I");

    // the screen was never drawn while the sampler was armed or capturing, in any of the above
    CHECK(busyDraws == 0);

    // ---------------- clock chip missing: error state, screen says so ----------------
    Wire.nackAddr = SI5351_I2C_ADDR;
    freshBoot();
    CHECK(currentState == STATE_ERROR && logHas("ERR: SI5351_I2C_FAILED") && !logHas("POST_PASSED"));
    CHECK(has("CLOCK ERR") && has("Si5351 not found"));
    Serial.log.clear(); tick("S");                                         // a start command does nothing in the error state
    CHECK(currentState == STATE_ERROR && !ETSSampler::armed && logHas("ERR: SI5351_I2C_FAILED"));
    Wire.nackAddr = -1;

    // ---------------- no screen (POC board): everything else works the same ----------------
    Wire.nackAddr = SCREEN_I2C_ADDR; g_oled_display_calls = 0;
    freshBoot();
    CHECK(currentState == STATE_IDLE && logHas("INFO: SCREEN=ABSENT") && logHas("POST_PASSED: SYSTEM_READY"));
    tick("S"); CHECK(currentState == STATE_SWEEPING && ETSSampler::armed);
    tick("RES,OPEN,9.3\n");
    sweepFinished(); Serial.bin.clear(); g_millis += 300; tick();
    CHECK(sweepCounter == 1 && Serial.bin.size() == 2010 && ETSSampler::armed);
    g_millis += 1500; Serial.log.clear(); tick(); tick();
    CHECK(logHas("NO_SWEEP_SYNC"));
    CHECK(g_oled_display_calls == 0);
    Wire.nackAddr = -1;

    if (bad) return 1;
    puts("main loop OK");
    return 0;
}

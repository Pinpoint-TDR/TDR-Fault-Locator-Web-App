// Checks the board's screen and the commands from the app (main.cpp, build 12), running main.cpp's own setup() and loop()
// on the PC with stubbed hardware. Usage: host_ui <normal|noscreen|oled3d|noclock|nolock>   or   host_ui feed <file>
// The rule that matters most: the screen is never updated while the board is sweeping (that brings the overruns back).
#include "../src/main.cpp"
static int bad = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)

static bool sweeping() { return currentState == STATE_SWEEPING; }
static void run(unsigned long ms) { for (unsigned long t = 0; t < ms; t += 10) { loop(); g_ms += 10; } }   // one loop pass per 10 ms
static void sweepDone(uint32_t missed) {           // the sampler task finished a sweep that was late for `missed` slots
    ETSSampler::missedSlots = missed; ETSSampler::firstMissIdx = missed ? 500 : -1; ETSSampler::sweepReady = true; loop(); g_ms += 100;
}
static bool shows(const char* a, const char* b, const char* c) { return !strcmp(oled.shown[0], a) && !strcmp(oled.shown[1], b) && !strcmp(oled.shown[2], c); }
static void showNow() { fprintf(stderr, "  screen: [%s] [%s] [%s]\n", oled.shown[0], oled.shown[1], oled.shown[2]); }
static int count(const char* what) { int k = 0; for (const char* p = Serial.txt; (p = strstr(p, what)); p++) k++; return k; }

static void normal() {
    CHECK(oledOk && oled.addr == 0x3C && !oled.periphBegin);                  // found at 0x3C, did not re-init Wire
    CHECK(currentState == STATE_IDLE && shows("Ready", "", "Hold button to measure"));
    CHECK(count("INFO: FW=12") == 1 && count("POST_PASSED") == 1 && count("INFO: OLED at 0x3C") == 1);
    hostFeed("V"); run(10); CHECK(count("INFO: FW=12") == 2);                // 'V' answers with the build

    // An app that never sends 'H' (build 11 and older): no timeout, however long
    run(10000); CHECK(!errLaptop && shows("Ready", "", "Hold button to measure"));

    // Capture: Measuring... before the sweep, nothing drawn during it, one update with the result after it
    hostFeed("S"); run(10);
    CHECK(sweeping() && shows("Measuring...", "", "Keep holding button"));
    int d0 = oled.displays;
    sweepDone(0); sweepDone(3); sweepDone(0); sweepDone(1); hostFeed("S"); run(50);   // a repeated 'S' while sweeping is ignored
    CHECK(sweeping() && oled.displays == d0 && totalSweeps == 4 && droppedSweeps == 1);
    CHECK(count("WARN: SAMPLER_OVERRUN idx=500 missed=3") == 1 && count("WARN: SAMPLER_OVERRUN idx=500 missed=1") == 1);
    hostFeed("I"); hostFeed("R:Open circuit|9.31 m|30.5 ft\n"); run(400);
    CHECK(!sweeping() && shows("Open circuit", "9.31 m", "30.5 ft") && oled.displays == d0 + 1);   // drawn once, no flicker

    // The result arrives a little after 'I', and in two pieces: the 'S' in "Short" must not start a sweep
    hostFeed("S"); run(10); sweepDone(0); sweepDone(0);
    hostFeed("I"); run(100); CHECK(shows("Measuring...", "", "Keep holding button"));   // still waiting for 'R'
    hostFeed("R:Sh"); run(10); hostFeed("ort circuit|3.05 m|10.0 ft\n"); run(10);
    CHECK(!sweeping() && shows("Short circuit", "3.05 m", "10.0 ft"));

    // No result from the app at all
    hostFeed("S"); run(10); sweepDone(0); hostFeed("I"); run(400);
    CHECK(shows("Stopped", "", "Result on laptop"));

    // More than half the sweeps dropped for missed slots: shown with the result, or on its own when no result comes
    hostFeed("S"); run(10); sweepDone(3); sweepDone(4); sweepDone(0); hostFeed("I\nR:Short circuit|5.00 m|16.4 ft\n"); run(400);
    CHECK(shows("Short circuit", "5.00 m", "Dropping sweeps!"));
    hostFeed("S"); run(10); sweepDone(3); sweepDone(4); sweepDone(0); hostFeed("I"); run(400);
    CHECK(shows("WARNING", "Dropping", "sweeps, see app"));
    hostFeed("S"); run(10); sweepDone(3); sweepDone(0); sweepDone(0); hostFeed("I\nR:Open circuit|1.00 m|3.3 ft\n"); run(400);
    CHECK(shows("Open circuit", "1.00 m", "3.3 ft"));                          // 1 of 3 dropped: no warning

    // Heartbeat: once the app has sent 'H', 2 s of silence stops the sweep and shows "No laptop"
    hostFeed("H"); run(10); hostFeed("S"); run(10);
    for (int k = 0; k < 10; k++) { hostFeed("H"); run(500); }                  // 5 s with heartbeats: keeps sweeping
    CHECK(sweeping() && !errLaptop);
    run(1400); CHECK(sweeping());                                              // 1.9 s since the last 'H': not yet
    run(300);  CHECK(!sweeping() && errLaptop && shows("ERROR", "No laptop", "Check USB / app") && count("WARN: NO_HEARTBEAT") == 1);
    run(5000); CHECK(count("WARN: NO_HEARTBEAT") == 1);                        // said once, not every loop
    hostFeed("H"); run(10); CHECK(!errLaptop && shows("Stopped", "", "Capture again"));   // back: that capture never finished
    hostFeed("S"); run(10); CHECK(sweeping() && shows("Measuring...", "", "Keep holding button"));
    hostFeed("I"); run(400);

    // A result line that is too long, junk bytes, and half a line that never ends
    char longLine[160] = "R:"; for (int k = 0; k < 120; k++) strcat(longLine, "x"); strcat(longLine, "\n");
    hostFeed(longLine); hostFeed("zq\x01\x7f"); run(10); CHECK(!sweeping() && strlen(screenText) == 62 && shows("xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", "", ""));   // cut to fit, nothing overflows
    hostFeed("R:Open|1"); run(300); hostFeed("S"); run(10); CHECK(sweeping());   // the half line was dropped, 'S' works
    hostFeed("I"); run(400);

    CHECK(oled.drawnWhileSweeping == 0);
    showNow();
}

int main(int argc, char** argv) {
    const char* mode = argc > 1 ? argv[1] : "normal";
    Serial.quiet = true; oled.isSweeping = sweeping;
    if (!strcmp(mode, "noclock")) Wire.present[0x60] = false;                  // clock board missing
    if (!strcmp(mode, "nolock"))  Wire.regs[0] = 0x20;                         // PLL A never locks
    if (strcmp(mode, "noscreen")) Wire.present[strcmp(mode, "oled3d") ? 0x3C : 0x3D] = true;
    setup();

    if (!strcmp(mode, "normal")) normal();
    else if (!strcmp(mode, "oled3d")) { CHECK(oledOk && oled.addr == 0x3D && shows("Ready", "", "Hold button to measure")); }
    else if (!strcmp(mode, "noscreen")) {                                      // everything works the same with no screen
        CHECK(!oledOk && oled.beginCalls == 0 && count("INFO: NO_OLED") == 1 && currentState == STATE_IDLE);
        hostFeed("H"); hostFeed("S"); run(10); sweepDone(0); sweepDone(5); hostFeed("I\nR:Open circuit|2.00 m|6.6 ft\n"); run(400);
        CHECK(!sweeping() && oled.displays == 0 && count("missed=5") == 1);
        run(2500); CHECK(errLaptop && !sweeping());
    }
    else if (!strcmp(mode, "noclock") || !strcmp(mode, "nolock")) {           // "No clock" stays up whatever happens
        CHECK(currentState == STATE_ERROR && errClock && shows("ERROR", "No clock", "Check clock board") && count("ERR: SI5351_I2C_FAILED") == 1);
        hostFeed("H"); hostFeed("S"); run(3000); CHECK(currentState == STATE_ERROR);
        hostFeed("R:Open circuit|1.00 m|3.3 ft\n"); run(3000);                 // laptop also silent by now
        CHECK(shows("ERROR", "No clock", "Check clock board"));
    }
    else if (!strcmp(mode, "feed") && argc > 2) {                              // a line made by the web app (js/device.js resultLine)
        FILE* f = fopen(argv[2], "rb"); char line[512] = ""; size_t n = f ? fread(line, 1, sizeof(line) - 1, f) : 0; if (f) fclose(f); line[n] = 0;
        hostFeed("S"); run(10); sweepDone(0); hostFeed("I"); hostFeed(line); run(400);
        fprintf(stderr, "SHOWN:%s|%s|%s\n", oled.shown[0], oled.shown[1], oled.shown[2]);
    }
    else { fprintf(stderr, "unknown mode %s\n", mode); return 2; }
    if (bad) return 1;
    if (strcmp(mode, "feed")) fprintf(stderr, "screen + commands (%s) OK\n", mode);
    return 0;
}

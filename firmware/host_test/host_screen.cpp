// Checks ResultScreen: when it draws, when it does not, and what text ends up on the screen.
#include <Arduino.h>
#include <Wire.h>
#include "result_screen.h"
static int bad = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)
static bool has(const char* s) { return g_oled_frame.find(s) != std::string::npos; }
static ParsedResult R(ResultKind k, bool hasD, float m) { ParsedResult r; r.kind = k; r.hasDistance = hasD; r.meters = m; return r; }

int main() {
    // ---- no screen plugged in (POC board): every call does nothing
    {
        Wire.nackAddr = SCREEN_I2C_ADDR; g_oled_display_calls = 0;
        ResultScreen s;
        CHECK(!s.begin() && !s.isPresent());
        s.setMessage("READY", "x"); s.setResult(R(RES_OPEN, true, 1.0f));
        s.service(false); s.drawNow();
        CHECK(g_oled_display_calls == 0);
        Wire.nackAddr = -1;
    }

    // ---- a screen that was found once and is then unplugged: begin() must say so
    {
        ResultScreen s2;
        CHECK(s2.begin() && s2.isPresent());
        Wire.nackAddr = SCREEN_I2C_ADDR;
        CHECK(!s2.begin() && !s2.isPresent());
        Wire.nackAddr = -1;
    }

    // ---- screen present
    g_millis = 10000; g_oled_display_calls = 0;
    ResultScreen s;
    CHECK(s.begin() && s.isPresent());
    int base = g_oled_display_calls;                                   // begin() clears the screen once
    CHECK(base == 1);

    // storing text never draws by itself
    s.setMessage("READY", "Waiting for app");
    CHECK(g_oled_display_calls == base);

    // sampler busy: nothing is drawn, however long we wait
    g_millis += 1000; s.service(true);
    CHECK(g_oled_display_calls == base);

    // sampler idle: one draw, with the message text; a second service() has nothing to do
    s.service(false);
    CHECK(g_oled_display_calls == base + 1 && has("TDR FAULT LOCATOR") && has("READY") && has("Waiting for app"));
    g_millis += 1000; s.service(false);
    CHECK(g_oled_display_calls == base + 1);

    // a result: type, metres, feet
    s.setResult(R(RES_OPEN, true, 9.30f)); g_millis += 1000; s.service(false);
    CHECK(g_oled_display_calls == base + 2 && has("OPEN|") && has("9.30 m") && has("30.5 ft") && !has("READY"));

    // the same result again does not redraw; a result that differs by less than 5 mm does not either
    s.setResult(R(RES_OPEN, true, 9.30f)); s.setResult(R(RES_OPEN, true, 9.303f)); g_millis += 1000; s.service(false);
    CHECK(g_oled_display_calls == base + 2);

    // a changed distance, or a changed type, redraws
    s.setResult(R(RES_OPEN, true, 9.35f)); g_millis += 1000; s.service(false);
    CHECK(g_oled_display_calls == base + 3 && has("9.35 m"));
    s.setResult(R(RES_SHORT, true, 9.35f)); g_millis += 1000; s.service(false);
    CHECK(g_oled_display_calls == base + 4 && has("SHORT|"));

    // minimum time between redraws: a change right after a draw waits, then draws once
    s.setResult(R(RES_RESISTIVE, true, 1.70f));
    g_millis += SCREEN_MIN_REDRAW_MS - 50; s.service(false);
    CHECK(g_oled_display_calls == base + 4);
    g_millis += 100; s.service(false);
    CHECK(g_oled_display_calls == base + 5 && has("RESISTIVE") && has("1.70 m") && has("5.6 ft"));

    // several results while the sampler is busy: only the last one is drawn, once, when it is idle again
    s.setResult(R(RES_OPEN, true, 2.0f)); s.setResult(R(RES_SHORT, true, 3.0f)); s.setResult(R(RES_OPEN, true, 4.0f));
    g_millis += 1000; s.service(true); s.service(true);
    CHECK(g_oled_display_calls == base + 5);
    s.service(false);
    CHECK(g_oled_display_calls == base + 6 && has("OPEN|") && has("4.00 m") && !has("3.00 m"));

    // no fault and intermittent: a label and no distance
    s.setResult(R(RES_NO_FAULT, false, 0)); g_millis += 1000; s.service(false);
    CHECK(has("NO FAULT|") && !has(" m|") && !has(" ft|"));
    s.setResult(R(RES_INTERMITTENT, false, 0)); g_millis += 1000; s.service(false);
    CHECK(has("INTERMIT.|") && !has(" ft|"));

    // a status message replaces the result; drawNow() draws at once, and only if something changed
    s.setMessage("NO SYNC", "no sweep signal"); int c = g_oled_display_calls; s.drawNow();
    CHECK(g_oled_display_calls == c + 1 && has("NO SYNC") && has("no sweep signal") && !has("OPEN"));
    s.drawNow();
    CHECK(g_oled_display_calls == c + 1);

    // over-long text is cut, not overflowed (run with the address sanitizer to catch overflows)
    s.setMessage("THIS TEXT IS WAY TOO LONG", "this text is also far too long to fit in the buffer"); s.drawNow();
    CHECK(has("THIS TEXT I|") || has("THIS TEXT I"));

    // a distance of 35 m (the longest the app reports) still fits a 128 px line at 18 px per character
    s.setResult(R(RES_OPEN, true, 35.0f)); g_millis += 1000; s.service(false);
    CHECK(has("35.00 m|") && strlen("35.00 m") * 18 <= 128);

    if (bad) return 1;
    puts("screen OK");
    return 0;
}

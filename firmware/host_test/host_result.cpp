// Checks parseResultLine / resultTypeText / resultDistanceText (the result line the app sends for the OLED screen).
#include <Arduino.h>
#include "result_parser.h"
static int bad = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)
static bool near(float a, float b) { return fabsf(a - b) < 1e-4f; }
int main() {
    ParsedResult r; char m[16], ft[16];

    // the example from the team chat: Open at 9.3 m (30.5 ft)
    CHECK(parseResultLine("RES,OPEN,9.30", r) && r.kind == RES_OPEN && r.hasDistance && near(r.meters, 9.30f));
    resultDistanceText(r, m, sizeof m, ft, sizeof ft);
    CHECK(strcmp(m, "9.30 m") == 0 && strcmp(ft, "30.5 ft") == 0 && strcmp(resultTypeText(r.kind), "OPEN") == 0);

    CHECK(parseResultLine("RES,SHORT,2.97", r) && r.kind == RES_SHORT && near(r.meters, 2.97f));
    CHECK(parseResultLine("RES,RESISTIVE,1.7", r) && r.kind == RES_RESISTIVE && near(r.meters, 1.7f));
    CHECK(parseResultLine("RES,open,0.5", r) && r.kind == RES_OPEN);                 // lower case is fine
    CHECK(parseResultLine("RES,NONE", r) && r.kind == RES_NO_FAULT && !r.hasDistance);
    CHECK(parseResultLine("RES,INTERMITTENT", r) && r.kind == RES_INTERMITTENT && !r.hasDistance);
    CHECK(parseResultLine("RES,NONE,", r) && r.kind == RES_NO_FAULT && !r.hasDistance);
    CHECK(parseResultLine("RES,SPLICE,4.2", r) && r.kind == RES_UNKNOWN && r.hasDistance);   // unknown name: shown as UNKNOWN
    CHECK(parseResultLine("RES,OPEN,35.00\r", r) && near(r.meters, 35.0f));          // CR from a CRLF line end
    resultDistanceText(r, m, sizeof m, ft, sizeof ft);
    CHECK(strcmp(m, "35.00 m") == 0);                                                // 7 characters: fits size-3 text on 128 px
    CHECK(parseResultLine("RES,OPEN,100", r));
    resultDistanceText(r, m, sizeof m, ft, sizeof ft);
    CHECK(strcmp(m, "100.0 m") == 0 && strcmp(ft, "328.1 ft") == 0);                  // 100 / 0.3048 = 328.08
    CHECK(parseResultLine("RES,SHORT,1.00", r));
    resultDistanceText(r, m, sizeof m, ft, sizeof ft);
    CHECK(strcmp(ft, "3.3 ft") == 0);
    CHECK(parseResultLine("RES,OPEN,123.456", r));
    resultDistanceText(r, m, sizeof m, ft, sizeof ft);
    CHECK(strcmp(m, "123.5 m") == 0);

    // bad lines must be rejected and must not change `r`
    r.kind = RES_SHORT; r.meters = 7.0f;
    CHECK(!parseResultLine("", r));
    CHECK(!parseResultLine("S", r));
    CHECK(!parseResultLine("RESULT,OPEN,1", r));
    CHECK(!parseResultLine("RES,OPEN", r));              // a fault needs a distance
    CHECK(!parseResultLine("RES,OPEN,", r));
    CHECK(!parseResultLine("RES,OPEN,abc", r));
    CHECK(!parseResultLine("RES,OPEN,1.5x", r));
    CHECK(!parseResultLine("RES,OPEN,-2", r));
    CHECK(!parseResultLine("RES,OPEN,nan", r));
    CHECK(!parseResultLine("RES,OPEN,5000", r));
    CHECK(r.kind == RES_SHORT && near(r.meters, 7.0f));

    // every label fits size-2 text on a 128 px screen (6 px x 2 per character = 12 px, so at most 10 characters)
    for (int k = RES_NO_FAULT; k <= RES_UNKNOWN; k++) CHECK(strlen(resultTypeText((ResultKind)k)) <= 10);

    if (bad) return 1;
    puts("result parser OK");
    return 0;
}

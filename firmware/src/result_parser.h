#ifndef RESULT_PARSER_H
#define RESULT_PARSER_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

// ---------------------------------------------------------------------------
// Result line from the web app -> ESP32 (shown on the OLED screen)
//
//   RES,<TYPE>[,<metres>]\n
//
//   RES,OPEN,9.30          open circuit 9.30 m from the probe
//   RES,SHORT,2.97         short to ground
//   RES,RESISTIVE,1.70     resistive fault (corrosion, damaged insulation)
//   RES,INTERMITTENT       sweeps keep changing: flex the harness and retest (no distance)
//   RES,NONE               no fault found (no distance)
//   RES,<anything else>    shown as UNKNOWN
//
// OPEN, SHORT and RESISTIVE need a distance. Distance is in metres, 0 to 1000.
// This file has no Arduino code in it, so host_test/host_result.cpp can check it on a computer.
// ---------------------------------------------------------------------------

enum ResultKind : uint8_t { RES_NO_FAULT = 0, RES_OPEN, RES_SHORT, RES_RESISTIVE, RES_INTERMITTENT, RES_UNKNOWN };

struct ParsedResult {
    ResultKind kind;
    bool       hasDistance;
    float      meters;
};

static inline bool resultWordIs(const char* s, size_t n, const char* word) {
    if (strlen(word) != n) return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c != word[i]) return false;
    }
    return true;
}

// `line` has no newline. Returns false if it is not a valid result line (nothing is changed then).
static inline bool parseResultLine(const char* line, ParsedResult& out) {
    if (!line || strncmp(line, "RES,", 4) != 0) return false;
    const char* t   = line + 4;
    const char* end = strchr(t, ',');
    size_t      n   = end ? (size_t)(end - t) : strlen(t);

    ResultKind kind;
    bool needsDistance = false;
    if      (resultWordIs(t, n, "OPEN"))         { kind = RES_OPEN;         needsDistance = true; }
    else if (resultWordIs(t, n, "SHORT"))        { kind = RES_SHORT;        needsDistance = true; }
    else if (resultWordIs(t, n, "RESISTIVE"))    { kind = RES_RESISTIVE;    needsDistance = true; }
    else if (resultWordIs(t, n, "INTERMITTENT")) { kind = RES_INTERMITTENT; }
    else if (resultWordIs(t, n, "NONE"))         { kind = RES_NO_FAULT; }
    else                                         { kind = RES_UNKNOWN; }

    bool  hasDist = false;
    float m       = 0.0f;
    if (end && *(end + 1) != '\0') {
        char*  stop = nullptr;
        double d    = strtod(end + 1, &stop);
        if (stop == end + 1) return false;                       // "RES,OPEN,abc"
        while (*stop == ' ' || *stop == '\r') stop++;
        if (*stop != '\0') return false;                         // trailing junk
        if (!(d >= 0.0 && d <= 1000.0)) return false;            // also rejects NaN
        hasDist = true;
        m       = (float)d;
    }
    if (needsDistance && !hasDist) return false;

    out.kind        = kind;
    out.hasDistance = hasDist;
    out.meters      = m;
    return true;
}

// Text for the screen. typeLine fits size-2 text on a 128 px screen (at most 10 characters).
static inline const char* resultTypeText(ResultKind k) {
    switch (k) {
        case RES_OPEN:         return "OPEN";
        case RES_SHORT:        return "SHORT";
        case RES_RESISTIVE:    return "RESISTIVE";
        case RES_NO_FAULT:     return "NO FAULT";
        case RES_INTERMITTENT: return "INTERMIT.";
        default:               return "UNKNOWN";
    }
}

static inline void resultDistanceText(const ParsedResult& r, char* metersLine, size_t mN, char* feetLine, size_t fN) {
    if (!r.hasDistance) { metersLine[0] = '\0'; feetLine[0] = '\0'; return; }
    float m = r.meters;
    if (m < 100.0f) snprintf(metersLine, mN, "%.2f m", (double)m);      // 0.01 m steps: the app's accuracy is +/-5 cm
    else            snprintf(metersLine, mN, "%.1f m", (double)m);
    snprintf(feetLine, fN, "%.1f ft", (double)(m / 0.3048f));
}

#endif

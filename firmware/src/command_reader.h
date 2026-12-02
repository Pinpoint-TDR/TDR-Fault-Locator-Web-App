#ifndef COMMAND_READER_H
#define COMMAND_READER_H

#include <stdint.h>
#include <stddef.h>

// ---------------------------------------------------------------------------
// Reads the bytes the web app sends to the board, one at a time.
//
//   'S'                 start measuring            -> CMD_START
//   'I'                 stop measuring             -> CMD_STOP
//   "RES,...\n"         a result for the screen    -> CMD_LINE (line() holds the text, no newline)
//
// A line starts with 'R'. Everything up to the newline belongs to the line, so the 'S' inside
// "RES,SHORT,2.97" can never be taken as the start command. A line that is longer than the buffer is
// thrown away. If the newline never arrives (the app was unplugged mid-line), the half line is
// dropped after LINE_TIMEOUT_MS, so the next 'S' from the app still works.
//
// No Arduino code in here, so host_test/host_cmd.cpp can check it on a computer.
// ---------------------------------------------------------------------------

enum CmdEvent : uint8_t { CMD_NONE = 0, CMD_START, CMD_STOP, CMD_LINE };

class CommandReader {
public:
    static const uint32_t LINE_TIMEOUT_MS = 100;
    static const size_t   CMD_LINE_MAX        = 40;      // longest accepted line, including "RES,"

    // nowMs: current time in ms. Returns what this byte completed, if anything.
    CmdEvent feed(char c, uint32_t nowMs) {
        if (state != 0 && (uint32_t)(nowMs - lastByteMs) > LINE_TIMEOUT_MS) state = 0;   // stale half line
        lastByteMs = nowMs;

        if (state == 1) {                                            // collecting a line
            if (c == '\n' || c == '\r') { buf[len] = '\0'; state = 0; return CMD_LINE; }
            if (len < CMD_LINE_MAX - 1)     { buf[len++] = c; return CMD_NONE; }
            state = 2;                                               // too long: skip the rest of it
            return CMD_NONE;
        }
        if (state == 2) {                                            // skipping a too-long line
            if (c == '\n' || c == '\r') state = 0;
            return CMD_NONE;
        }
        if (c == 'R') { buf[0] = 'R'; len = 1; state = 1; return CMD_NONE; }
        if (c == 'S') return CMD_START;
        if (c == 'I') return CMD_STOP;
        return CMD_NONE;                                             // newlines and anything else are ignored
    }

    const char* line() const { return buf; }                         // valid after CMD_LINE until the next feed()

private:
    char     buf[CMD_LINE_MAX] = {0};
    size_t   len           = 0;
    uint8_t  state         = 0;                                      // 0 normal, 1 collecting, 2 skipping
    uint32_t lastByteMs    = 0;
};

#endif

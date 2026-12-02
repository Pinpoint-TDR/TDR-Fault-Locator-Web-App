// Checks CommandReader: 'S' / 'I' / "RES,...\n" from the web app, including bad input.
#include <Arduino.h>
#include <string>
#include <vector>
#include <random>
#include "command_reader.h"
static int bad = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)

struct Out { int start = 0, stop = 0; std::vector<std::string> lines; };
// Feed a string, one byte every `gapMs` milliseconds, starting at time t.
static Out run(CommandReader& r, const std::string& s, uint32_t& t, uint32_t gapMs = 1) {
    Out o;
    for (char c : s) {
        t += gapMs;
        CmdEvent e = r.feed(c, t);
        if (e == CMD_START) o.start++;
        else if (e == CMD_STOP) o.stop++;
        else if (e == CMD_LINE) o.lines.push_back(r.line());
    }
    return o;
}

int main() {
    uint32_t t = 1000; Out o;

    { CommandReader r; o = run(r, "S", t);  CHECK(o.start == 1 && o.stop == 0 && o.lines.empty()); }
    { CommandReader r; o = run(r, "I", t);  CHECK(o.start == 0 && o.stop == 1 && o.lines.empty()); }
    { CommandReader r; o = run(r, "S\n", t); CHECK(o.start == 1 && o.lines.empty()); }          // the app may add a newline
    { CommandReader r; o = run(r, "SSS", t); CHECK(o.start == 3); }                              // the app repeats S every second

    // a result line is one CMD_LINE and never a start or stop (the S in SHORT, the I in RESISTIVE / INTERMITTENT)
    { CommandReader r; o = run(r, "RES,SHORT,2.97\n", t);
      CHECK(o.start == 0 && o.stop == 0 && o.lines.size() == 1 && o.lines[0] == "RES,SHORT,2.97"); }
    { CommandReader r; o = run(r, "RES,RESISTIVE,1.70\n", t);
      CHECK(o.start == 0 && o.stop == 0 && o.lines.size() == 1 && o.lines[0] == "RES,RESISTIVE,1.70"); }
    { CommandReader r; o = run(r, "RES,INTERMITTENT\r\n", t);                                    // CRLF: the CR ends the line, the LF is ignored
      CHECK(o.start == 0 && o.stop == 0 && o.lines.size() == 1 && o.lines[0] == "RES,INTERMITTENT"); }

    // commands and lines mixed in one stream, in order
    { CommandReader r; o = run(r, "SRES,OPEN,9.30\nIRES,NONE\nS", t);
      CHECK(o.start == 2 && o.stop == 1 && o.lines.size() == 2 && o.lines[0] == "RES,OPEN,9.30" && o.lines[1] == "RES,NONE"); }
    { CommandReader r; o = run(r, "RES,OPEN,1\nRES,SHORT,2\n", t); CHECK(o.lines.size() == 2 && o.start == 0); }

    // a line arriving in pieces (slow serial) with short gaps is still one line
    { CommandReader r; o = run(r, "RES,OP", t, 30); Out p = run(r, "EN,9.3\n", t, 30);
      CHECK(o.lines.empty() && p.lines.size() == 1 && p.lines[0] == "RES,OPEN,9.3"); }

    // a line that is too long is dropped completely, even the S / I characters inside it, and the reader recovers
    { CommandReader r; std::string longLine = "RES,OPEN," + std::string(60, '1') + "SI\n";
      o = run(r, longLine, t);
      CHECK(o.lines.empty() && o.start == 0 && o.stop == 0);
      o = run(r, "S", t); CHECK(o.start == 1); }
    { CommandReader r; std::string exact = "R" + std::string(CommandReader::CMD_LINE_MAX - 2, 'x') + "\n";   // longest line that fits
      o = run(r, exact, t); CHECK(o.lines.size() == 1 && o.lines[0].size() == CommandReader::CMD_LINE_MAX - 1); }
    { CommandReader r; std::string over = "R" + std::string(CommandReader::CMD_LINE_MAX - 1, 'x') + "\n";    // one byte too many
      o = run(r, over, t); CHECK(o.lines.empty()); }

    // a half line whose newline never arrives must not swallow the next real command
    { CommandReader r; o = run(r, "RES,OPEN,9", t); CHECK(o.lines.empty());
      t += 500;                                                          // the app was unplugged, then comes back
      o = run(r, "S", t); CHECK(o.start == 1 && o.lines.empty()); }
    { CommandReader r; std::string lng = "R" + std::string(60, 'x'); o = run(r, lng, t);   // stuck skipping a too-long line
      t += 500; o = run(r, "I", t); CHECK(o.stop == 1); }

    // junk is ignored
    { CommandReader r; o = run(r, "xyz\n\r\n  \t", t); CHECK(o.start == 0 && o.stop == 0 && o.lines.empty()); }
    { CommandReader r; o = run(r, "s", t); CHECK(o.start == 0); }                                   // lower case is not a command

    // 300,000 random bytes: nothing crashes, and start / stop / line events only come from S, I, R
    { CommandReader r; std::mt19937 g(12345); uint32_t tt = 5000; long events = 0;
      for (int i = 0; i < 300000; i++) {
          unsigned char c = (unsigned char)(g() & 0xFF);
          tt += g() % 3;
          CmdEvent e = r.feed((char)c, tt);
          if (e == CMD_LINE) { events++; CHECK(r.line()[0] == 'R' && strlen(r.line()) < CommandReader::CMD_LINE_MAX); }
          if (e == CMD_START) CHECK(c == 'S');
          if (e == CMD_STOP)  CHECK(c == 'I');
      }
      CHECK(events > 0); }

    if (bad) return 1;
    puts("command reader OK");
    return 0;
}

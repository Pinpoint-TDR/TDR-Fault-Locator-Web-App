# Firmware with OLED result screen (Rev A, header J8)

Base: the Demo 2 firmware from David's repo (commit f59d650, flush-then-arm). Unchanged files:
adc_sampler.h, serial_protocol.h, si5351_driver.h. Changed: main.cpp, platformio.ini.
New: result_parser.h and command_reader.h (no Arduino code, host-tested), result_screen.h (the OLED).
main.cpp.diff shows every change to main.cpp.

## What it does
- The web app sends one text line per result:  `RES,<TYPE>[,<metres>]\n`
  `RES,OPEN,9.30`  `RES,SHORT,2.97`  `RES,RESISTIVE,1.70`  `RES,INTERMITTENT`  `RES,NONE`
- Screen shows the type, the distance in m (2 decimals) and in ft: e.g. OPEN / 9.30 m / 30.5 ft.
- Also shows READY, MEASURING, NO SYNC and CLOCK ERR. After Stop it keeps the last result.
- No screen plugged in (POC board): prints `INFO: SCREEN=ABSENT` and works exactly as before.
- 'S' and 'I' commands are unchanged. A line that starts with 'R' is read up to its newline,
  so the S in "RES,SHORT" can never start a measurement.

## Why it cannot cause SAMPLER_OVERRUN
The screen is only drawn when the sampler is not running: before arming, in IDLE, or right after a
packet is sent and before re-arming (about 25 ms of the roughly 100 ms available). While the sampler
is armed or capturing, new results are only stored, never drawn.

## One fix beyond the screen
The NO_SWEEP_SYNC warning could fire while a sweep was being sampled (if the sync edge came more than
1 s after arming). It now waits until the sampler is not capturing, so it cannot cause a false warning or
a screen draw during a capture.

## Tests (sh host_test/run.sh, or SAN="-fsanitize=address,undefined" sh host_test/run.sh)
host_result  result-line parser: good lines, 14 kinds of bad line, feet conversion, label widths
host_cmd     command reader: S / I / RES lines, split lines, too-long lines, half lines, 300,000 random bytes
host_screen  screen: draws only when idle, no redraw of the same result, minimum redraw time, text, no screen
host_proto   packet: CRC-16 test value, field layout, one write, oversize sweep refused
host_main    the real main.cpp setup() and loop() on a computer: never draws while armed or capturing,
             RES,SHORT never starts a measurement, packet + warning order, re-arm, NO_SWEEP_SYNC,
             clock failure, no screen plugged in
plus the existing checks: Si5351 registers, packets decoded by the web app's parser, fillSlots,
the warning text format, and main.cpp compiling for Arduino-ESP32 2.x and 3.x.

## For David (web app)
After each analysis, send one line (only when the result changes, at most about 5 per second):
    this._send(`RES,${type},${distM.toFixed(2)}\n`)   // type: OPEN | SHORT | RESISTIVE
    this._send('RES,NONE\n') / this._send('RES,INTERMITTENT\n')
Distance in metres, 0 to 1000. Bad lines are ignored.

## Build
platformio.ini now has lib_deps: Adafruit SSD1306 and Adafruit GFX (PlatformIO downloads them).
Run `sh host_test/run.sh` (needs g++, node, python3) for the computer-side tests.

## NOT yet checked (needs the real board and screen)
1. It has not been compiled for a real ESP32 or run on hardware; only the host tests and a
   syntax check against stubs were run. Build it once with `pio run` before relying on it.
2. Adafruit's page lists the 1.3 in. module as SSD1306 at 0x3C. If the picture is shifted by
   2 pixels or has garbage on the edges, it is an SH1106: swap Adafruit_SSD1306 for Adafruit_SH110X.
3. Bench test: with the screen plugged in, send `RES,OPEN,9.30` from a serial monitor and confirm
   the screen, then run live sweeps with results arriving and confirm no WARN: SAMPLER_OVERRUN.
4. 5 V current draw with the screen on (schematic open item).

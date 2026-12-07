// Run: node test/screen.test.js - Build 12 board link: the 'R' screen line, the heartbeat, queued writes, saturation count.
const D = require('../js/device.js');
let fails = 0; const ok = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('pass', m); };

// ---- 'R' line for the board's screen (firmware main.cpp parses this)
ok(D.resultLine(['Open circuit', '9.31 m', '30.5 ft']) === 'R:Open circuit|9.31 m|30.5 ft\n', 'R line: plain result');
const long = D.resultLine(['A label that is much too long for the screen', '12345678901234', 'a note that is also much too long']);
ok(long === 'R:A label that is much|1234567890|a note that is also m\n', 'R line: fields cut to 21 / 10 / 21 characters');
ok(long.length <= 64 && D.resultLine(['x'.repeat(99), 'y'.repeat(99), 'z'.repeat(99)]).length === 57, 'R line: never more than 57 bytes (firmware buffer is 64)');
ok(D.resultLine(['a|b', '±5 Ω\n', 'ok\r']) === 'R:a/b|5|ok\n', 'R line: "|" inside a field and non-ASCII / newlines cannot break the line');
ok(D.resultLine(['Only one']) === 'R:Only one||\n' && D.resultLine() === 'R:||\n', 'R line: missing fields are empty');

// ---- saturation: samples at the top of the ADC range (volts, as sweepsToText makes them)
{
  const v = Array.from({ length: 540 }, (_, i) => (i < 80 ? 0.4 : i < 200 ? 1.6 : 3.3));     // clipped from sample 200 on
  ok(D.railSamples(v, 3.3, 12) === 340, 'saturation: 340 samples at full scale counted');
  ok(D.railSamples(v.map((x) => Math.min(x, 3.29)), 3.3, 12) === 0, 'saturation: 3.29 V of 3.3 V (4082 counts) is not counted');
  ok(D.railSamples(v.map((x) => x * 3.1 / 3.3), 3.1, 12) === 340, 'saturation: follows the ADC reference set in Setup');
}

// ---- writes are queued: a second write while one is in progress must not throw or be lost
(async () => {
  const sent = []; let busy = false;
  const port = { writable: { getWriter() { if (busy) throw new TypeError('locked'); busy = true; return { write: (b) => new Promise((r) => setTimeout(() => { sent.push(Buffer.from(b).toString()); r(); }, 5)), releaseLock() { busy = false; } }; } } };
  const dev = new D.SerialDevice({}); dev.port = port; dev.mode = 'sweep';
  // firmware before build 12 never says FW=: no screen lines for it (it would read the 'S' in "Short" as a command)
  await dev.showResult(['Short circuit', '1 m', '3 ft']); await dev._tx;
  ok(sent.length === 0, 'old firmware (no FW= line seen): no R line sent');
  dev._onStatus('INFO: FW=12'); ok(dev.fw === 12, 'firmware build read from its INFO: FW=12 line');
  const ps = [dev._send('I'), dev.showResult(['Short circuit', '3.05 m', '10.0 ft']), dev._send('H'), dev._send('S')];
  let threw = false; try { await Promise.all(ps); } catch (e) { threw = true; }
  ok(!threw && sent.join('') === 'IR:Short circuit|3.05 m|10.0 ft\nHS', 'writes: 4 at once all go out, in order (' + JSON.stringify(sent.join('')) + ')');
  // heartbeat: at most one 'H' per BEAT_MS, however often it is asked for
  sent.length = 0; dev.lastBeat = 0; for (let k = 0; k < 20; k++) dev._beat(); await dev._tx;
  ok(sent.join('') === 'H', 'heartbeat: 20 calls in a row send one H');
  { const d2 = new D.SerialDevice({}); d2.port = port; d2.mode = 'sweep'; const before = sent.length; d2._beat(); await d2._tx; ok(sent.slice(before).join('') === 'HV', 'heartbeat: asks for the firmware build (V) until it answers'); }
  sent.length = 0; dev.lastBeat = Date.now() - D.SerialDevice.BEAT_MS; dev._beat(); await dev._tx;
  ok(sent.join('') === 'H', 'heartbeat: next H after ' + D.SerialDevice.BEAT_MS + ' ms');
  // text-mode boards (other firmware) get neither heartbeat nor screen lines
  sent.length = 0; dev.mode = 'text'; dev.lastBeat = 0; dev._beat(); await dev.showResult(['x', 'y', 'z']); await dev._tx;
  ok(sent.length === 0, 'text protocol: no H and no R sent');
  // a closed port: showResult resolves quietly, _send rejects (callers catch it)
  dev.mode = 'sweep'; dev.port = null; let rej = false; await dev.showResult(['a', 'b', 'c']); try { await dev._send('S'); } catch (e) { rej = true; }
  ok(rej, 'closed port: showResult is quiet, _send rejects');
  console.log(fails ? fails + ' FAILED' : 'ALL PASSED'); process.exit(fails ? 1 : 0);
})();

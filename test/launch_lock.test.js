// Run: node test/launch_lock.test.js - Build 12 launch lock, on simulated final-board sweeps.
// The final board has DC-block caps (C28/C29) in the probe path. With a short or low-resistance cable they charge to the
// 1.65 V average, so the baseline sits at mid-scale and the level-based launch finder grabs the wrong edge. The launch
// lock fixes that by using the launch index saved from a capture with the far end open.
// Each capture goes through the real path: binary packets -> SerialDevice (alignSweep, sweepsToText) -> parseCapture ->
// the app's own connectorState() (taken from js/app.js) -> the engine (tdr.js).
const fs = require('fs'), path = require('path');
const D = require('../js/device.js'), T = require('../js/tdr.js');
let fails = 0; const ok = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('pass', m); };

// ---- the app's connector check, read from js/app.js so this test always uses the real one
const appSrc = fs.readFileSync(path.join(__dirname, '../js/app.js'), 'utf8');
function grab(name) {
  const a = appSrc.indexOf('function ' + name + '('); if (a < 0) throw new Error(name + ' not found in app.js');
  let i = appSrc.indexOf('{', a), depth = 0;
  for (; i < appSrc.length; i++) { if (appSrc[i] === '{') depth++; else if (appSrc[i] === '}' && --depth === 0) break; }
  return appSrc.slice(a, i + 1);
}
const S = { cfg: { openStepV: 2.4, scale: 100000, z0: 120, vp: 0.66, rise: 3, minStep: 0.05 } };
const engCfg = () => ({ z0: S.cfg.z0, vp: S.cfg.vp, riseTime: S.cfg.rise * 1e-9, minGamma: S.cfg.minStep });
const connectorState = new Function('S', 'T', 'engCfg', grab('connectorState') + '\nreturn connectorState;')(S, T, engCfg);

// ---- final-board sweep model (1 sample = 1 ns equivalent time, 1000 samples = one 1 MHz period)
const N = 1000, VP = 0.66, C = 0.299792458;                       // m/ns
const rtNs = (d) => 2 * d / (VP * C);                              // round trip in ns (= samples)
function erf(x) { const s = Math.sign(x); x = Math.abs(x); const t = 1 / (1 + 0.3275911 * x); return s * (1 - (((((1.061405429 * t - 1.453152027) * t) + 1.421413741) * t - 0.284496736) * t + 0.254829592) * t * Math.exp(-x * x)); }
const edge = (t, rise) => 0.5 * (1 + erf(t / ((rise / 2.563) * Math.SQRT2)));
const sq = (t, rise) => { let x = 0; for (let m = -2; m <= 2; m++) x += edge(t - m * N, rise) - edge(t - 500 - m * N, rise); return x; };
let seed = 11; const rnd = () => ((seed = (seed * 16807) % 2147483647) / 2147483647);
/** One raw sweep in ADC counts. L: launch index (where the rise is), faults: [{d, g}] (metres, reflection coefficient),
 *  caps: DC-block caps in the path (final board) or not (proof-of-concept board). */
function sweep(L, faults, o) {
  o = Object.assign({ caps: true, rise: 1.2, noise: 40, sag: 1100, glitches: true }, o || {});
  const node = new Float64Array(N);
  for (let i = 0; i < N; i++) {
    const t = i - L; let x = sq(t, o.rise);
    for (const f of faults) x += f.g * sq(t - rtNs(f.d), o.rise);
    if (o.glitches) for (const g0 of [-25, -15]) x += 0.35 * (edge(t - g0, o.rise) - edge(t - g0 - 3, o.rise));   // the board's two pre-launch pulses
    node[i] = (o.amp || 1.65) * x;   // o.amp: pulse size (the final board's may be smaller than the POC board's)
  }
  if (o.caps) { let m = 0; for (const x of node) m += x; m /= N; for (let i = 0; i < N; i++) node[i] += 1.65 - m; }   // no DC through the caps
  for (let i = 0; i < N; i++) node[i] = Math.min(3.3, Math.max(0, node[i]));                                        // sampler input range
  const out = new Array(N); let y = 0, prev = node[0]; const a = Math.exp(-1 / o.sag);
  for (let r = 0; r < 4; r++) for (let i = 0; i < N; i++) {                                                         // sag: AC coupling, steady state
    y = a * (y + node[i] - prev); prev = node[i];
    if (r === 3) out[i] = Math.max(0, Math.min(4095, Math.round(1900 + 1000 * y + (rnd() - 0.5) * o.noise)));
  }
  return out;
}
const pkt = (samples, id) => { const n = samples.length, b = Buffer.alloc(8 + n * 2 + 2); b.writeUInt16LE(0xAA55, 0); b.writeUInt16LE(n, 2); b.writeUInt32LE(id, 4); samples.forEach((v, k) => b.writeUInt16LE(v, 8 + k * 2)); b.writeUInt16LE(D.crc16(new Uint8Array(b), 8, n * 2), 8 + n * 2); return b; };
const JITTER = [0, 1, -1, 0, 1, 0, -1, 1];                         // sync bounce: sweeps start up to a sample apart
/** A full capture through SerialDevice. -> {text, info, dev} */
function capture(faults, o) {
  o = Object.assign({ L: 640, avg: 8, lockIdx: null }, o || {});
  const info = []; let text = null, err = null;
  const dev = new D.SerialDevice({ onCapture: (t) => { text = t; }, onInfo: (m) => info.push(m), onWarning: (m) => info.push(m), onError: (m) => { err = m; } });
  dev.port = { writable: true }; dev._send = async () => {};
  dev.opt = { avg: o.avg, lockIdx: o.lockIdx }; dev.sweeps = []; dev._resetCounts(); dev.want = o.avg;
  for (let k = 0; k < 6 * o.avg + 10 && !text && !err; k++) dev.parser.push(new Uint8Array(pkt(sweep(o.L + JITTER[k % JITTER.length], faults, o), k + 1)));
  return { text, err, info: info.join(' / '), dev };
}
/** What the app would report: connector state, else the first reflection above the fault threshold. */
function verdict(cap) {
  if (!cap.text) return { what: 'no capture: ' + (cap.err || cap.info) };
  const q = D.parseCapture(cap.text, { valueMode: 'volts' });
  const conn = connectorState({ t: q.t, v: q.v });
  if (conn) return { what: conn.kind + ' at connector', conn };
  let a; try { a = T.findReflections(Float64Array.from(q.t, (x) => x / S.cfg.scale), q.v, engCfg()); } catch (e) { return { what: 'error: ' + e.message }; }
  const r = a.reflections.filter((x) => Math.abs(x.delta) >= 0.05 && x.distance <= 35);
  return { what: r.length ? r[0].kind.split(' ')[0] + ' ' + r[0].delta.toFixed(2) + ' at ' + r[0].distance.toFixed(3) + ' m' : 'nothing', r };
}
const gOf = (ohm) => (ohm - 120) / (ohm + 120);
const near = (a, b, t) => Math.abs(a - b) <= t;
function check(name, faults, o, want) {
  const cap = capture(faults, o), V = verdict(cap), r = V.r && V.r[0];
  const good = r && near(r.distance, want.d, 0.05) && near(r.delta, want.g, 0.15) && cap.dev.cnt.used === (o.avg || 8);
  ok(good, name + ' -> ' + V.what + ' (' + cap.info + ')');
  return cap;
}

// ---- 1. the bug, unlocked, on the final board. Build 12b: the automatic launch finder (edgeLaunch) and the self-scaling
//      connector check fix it without a lock, so a short now reads at its real distance, and a real connector short still reads as one.
for (const d of [1, 1.5, 3.05, 5, 10]) {
  const V = verdict(capture([{ d, g: -1 }])), r = V.r && V.r[0];
  ok(r && r.kind.startsWith('SHORT') && near(r.distance, d, 0.06), 'unlocked, final board: short at ' + d + ' m -> ' + V.what);
}
for (const amp of [0.6, 0.4]) for (const d of [1.5, 3.05, 5]) {           // smaller pulse than the POC board: was always "short at the connector"
  const V = verdict(capture([{ d, g: -1 }], { amp })), r = V.r && V.r[0];
  ok(r && r.kind.startsWith('SHORT') && near(r.distance, d, 0.06), 'unlocked, smaller pulse (' + amp + '): short at ' + d + ' m -> ' + V.what);
}
for (const d of [0.1, 0.25]) {
  const V = verdict(capture([{ d, g: -1 }]));
  ok(/short at connector/.test(V.what), 'unlocked: short right at the connector (' + d + ' m) -> ' + V.what);
}
// ---- 2. lock from an open capture, then measure
const open = capture([{ d: 3.05, g: 1 }]);
const lockIdx = open.dev.lastLaunch && open.dev.lastLaunch.idx;
ok(lockIdx != null && Math.abs(lockIdx - 640) <= 2, 'open capture gives the lock index (' + lockIdx + ', launch is at 640)');
check('locked: short at 3.05 m', [{ d: 3.05, g: -1 }], { lockIdx }, { d: 3.05, g: -1 });
check('locked: open at 3.05 m', [{ d: 3.05, g: 1 }], { lockIdx }, { d: 3.05, g: 1 });
check('locked: 16 ohm at 3.05 m', [{ d: 3.05, g: gOf(16) }], { lockIdx }, { d: 3.05, g: gOf(16) });
check('locked: 150 ohm at 3.05 m', [{ d: 3.05, g: gOf(150) }], { lockIdx }, { d: 3.05, g: gOf(150) });
for (const d of [1.5, 5, 10]) check('locked: short at ' + d + ' m', [{ d, g: -1 }], { lockIdx }, { d, g: -1 });
check('locked: open at 10 m', [{ d: 10, g: 1 }], { lockIdx }, { d: 10, g: 1 });
// ---- 3. edge cases
check('proof-of-concept board (no caps), locked: short at 3.05 m', [{ d: 3.05, g: -1 }], { lockIdx, caps: false }, { d: 3.05, g: -1 });
check('proof-of-concept board (no caps), unlocked: short at 3.05 m', [{ d: 3.05, g: -1 }], { caps: false }, { d: 3.05, g: -1 });
check('lock saved 3 samples off still snaps to the launch', [{ d: 3.05, g: -1 }], { lockIdx: lockIdx + 3 }, { d: 3.05, g: -1 });
check('sharp edges (0.3 ns) and more noise, locked: short at 5 m', [{ d: 5, g: -1 }], { lockIdx, rise: 0.3, noise: 60 }, { d: 5, g: -1 });
{
  const cap = capture([{ d: 0.02, g: -1 }], { lockIdx }), V = verdict(cap);
  ok(/short at connector/.test(V.what) && cap.dev.cnt.lockMiss > 0 && /no edge at the locked launch/.test(cap.info), 'locked: short right at the connector still reads as a connector short, falls back -> ' + V.what);
}
{
  const cap = capture([{ d: 3.05, g: 1 }], { lockIdx: (lockIdx + 300) % N }), V = verdict(cap);
  ok(cap.dev.cnt.lockMiss > 0 && V.r && near(V.r[0].distance, 3.05, 0.05), 'stale lock (300 samples off): falls back to automatic, open still at 3.05 m -> ' + V.what);
}
{ // the lock follows the launch wherever the sweep starts, including across the end of the window
  const L2 = 998, o2 = capture([{ d: 3.05, g: 1 }], { L: L2 }), k2 = o2.dev.lastLaunch.idx;
  const cap = capture([{ d: 3.05, g: -1 }], { L: L2, lockIdx: k2 }), V = verdict(cap);
  ok(V.r && near(V.r[0].distance, 3.05, 0.05) && V.r[0].delta < -0.8 && cap.dev.cnt.used === 8, 'launch at the end of the window (' + k2 + '), locked: short at 3.05 m -> ' + V.what);
}
{ // the locked snap lands on the same sample relative to the real launch every sweep, even on fast noisy edges. (The edge is
  // put 0.4 sample past a sample point. Exactly ON a sample point, noise decides which side half-way falls, for any finder.)
  for (const rise of [0.3, 1.2]) {
    const offs = new Set(); for (let k = 0; k < 300; k++) { const L = 640.4 + JITTER[k % JITTER.length]; offs.add(D.sweepLaunch(sweep(L, [{ d: 3.05, g: -1 }], { rise, noise: 60 }), 20, lockIdx).idx - Math.round(L - 0.4)); }
    ok(offs.size === 1, 'locked snap is stable on a ' + rise + ' ns edge with noise: offset from the real launch is always ' + [...offs].join(' or '));
  }
}
{ // the same short, captured 10 times, reads the same each time
  const ds = []; for (let k = 0; k < 10; k++) { const V = verdict(capture([{ d: 3.05, g: -1 }], { lockIdx })); if (V.r) ds.push(V.r[0].distance); }
  const spread = Math.max(...ds) - Math.min(...ds);
  ok(ds.length === 10 && spread <= 0.05, 'repeatability: 10 locked captures of a short at 3.05 m spread ' + (spread * 100).toFixed(1) + ' cm');
}
console.log(fails ? fails + ' FAILED' : 'ALL PASSED');
process.exit(fails ? 1 : 0);

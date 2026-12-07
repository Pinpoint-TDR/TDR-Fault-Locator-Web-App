/* carmesh.js - placeholder pickup body (mm, same frame as the example harness) and an STL reader.
 * Returns flat Float32Array triangle lists (x,y,z per vertex, 9 floats per triangle). Exposes window.TDRCar. */
(function (root) {
  'use strict';
  function quad(out, a, b, c, d) { out.push(...a, ...b, ...c, ...a, ...c, ...d); }
  /** 8 corners: 0-3 bottom loop, 4-7 top loop above them. */
  function hex(out, p) {
    quad(out, p[0], p[3], p[2], p[1]); quad(out, p[4], p[5], p[6], p[7]);
    quad(out, p[0], p[1], p[5], p[4]); quad(out, p[1], p[2], p[6], p[5]);
    quad(out, p[2], p[3], p[7], p[6]); quad(out, p[3], p[0], p[4], p[7]);
  }
  function box(out, x0, x1, y0, y1, z0, z1) {
    hex(out, [[x0, y0, z0], [x1, y0, z0], [x1, y1, z0], [x0, y1, z0], [x0, y0, z1], [x1, y0, z1], [x1, y1, z1], [x0, y1, z1]]);
  }
  function wheel(out, cx, cz, r, y0, y1) {
    const N = 20;
    for (let i = 0; i < N; i++) {
      const a0 = 2 * Math.PI * i / N, a1 = 2 * Math.PI * (i + 1) / N;
      const p = (a, y) => [cx + r * Math.cos(a), y, cz + r * Math.sin(a)];
      quad(out, p(a0, y0), p(a1, y0), p(a1, y1), p(a0, y1));
      out.push(...[cx, y0, cz], ...p(a1, y0), ...p(a0, y0));
      out.push(...[cx, y1, cz], ...p(a0, y1), ...p(a1, y1));
    }
  }
  /** Slanted block: bottom x0..x1 at z0, top xt0..xt1 at z1, half-widths wb (bottom) and wt (top). */
  function slab(o, x0, x1, z0, xt0, xt1, z1, wb, wt) {
    hex(o, [[x0, -wb, z0], [x1, -wb, z0], [x1, wb, z0], [x0, wb, z0], [xt0, -wt, z1], [xt1, -wt, z1], [xt1, wt, z1], [xt0, wt, z1]]);
  }
  function wheels(o, xs) { for (const x of xs) for (const s of [-1, 1]) wheel(o, x, -240, 380, s > 0 ? 700 : -940, s > 0 ? 940 : -700); }
  /** Placeholder bodies, all in the example harness's frame: front bumper at x = -700, wheels at x = 500 and 3500, ground at z = -620. */
  const BODIES = {
    truck: { name: 'Pickup truck', build(o) {
      box(o, -700, 4500, -880, 880, -420, 120);                                                   // chassis / lower body
      hex(o, [[-700, -860, 120], [700, -860, 120], [700, 860, 120], [-700, 860, 120],
              [-700, -860, 250], [700, -860, 330], [700, 860, 330], [-700, 860, 250]]);            // hood
      slab(o, 700, 2300, 330, 1250, 2080, 900, 840, 730);                                          // cabin
      box(o, 2300, 4500, -880, -790, 120, 440); box(o, 2300, 4500, 790, 880, 120, 440);           // bed walls
      box(o, 2300, 2400, -790, 790, 120, 440); box(o, 4400, 4500, -790, 790, 120, 440);           // bed front, tailgate
      wheels(o, [500, 3500]);
    } },
    van: { name: 'Van', build(o) {
      box(o, -700, 4500, -900, 900, -420, 120);
      slab(o, -700, 300, 120, -700, 200, 450, 890, 870);                                           // short nose
      slab(o, 200, 4500, 120, 800, 4460, 1550, 900, 860);                                          // tall body, raked windshield
      wheels(o, [500, 3500]);
    } },
    suv: { name: 'SUV', build(o) {
      box(o, -700, 4500, -890, 890, -420, 160);
      slab(o, -700, 800, 160, -700, 800, 360, 880, 860);                                           // hood
      slab(o, 800, 4500, 360, 1350, 4380, 1050, 870, 760);                                         // cabin to the tailgate
      wheels(o, [500, 3500]);
    } },
    sedan: { name: 'Sedan', build(o) {
      box(o, -700, 4400, -870, 870, -420, 100);
      slab(o, -700, 900, 100, -700, 900, 260, 860, 840);                                           // hood
      slab(o, 900, 3200, 260, 1550, 2800, 760, 840, 720);                                          // cabin
      slab(o, 3200, 4400, 100, 3200, 4350, 300, 860, 840);                                         // trunk
      wheels(o, [500, 3500]);
    } }
  };
  /** -> Float32Array of triangles. kind: truck | van | suv | sedan. fit: bounds {mn, mx} of the wiring; if any wire would stick
   *  out of the body, the body is scaled up (same factor on every axis) and moved so the wiring sits inside it. */
  function placeholder(kind, fit) {
    const o = []; (BODIES[kind] || BODIES.truck).build(o); const tri = Float32Array.from(o);
    if (!fit) return tri;
    const b = bounds(tri), m = 150;                                                                // keep wires 150 mm inside the skin
    const inside = [0, 1, 2].every((k) => fit.mn[k] >= b.mn[k] + (k === 2 ? 0 : m) && fit.mx[k] <= b.mx[k] - m);
    if (inside) return tri;
    const s = Math.max(1, ...[0, 1].map((k) => (fit.mx[k] - fit.mn[k] + 2 * m) / (b.mx[k] - b.mn[k])));
    // after scaling, line the body's centre up with the wiring's centre in x and y, and keep the wiring at the same height share
    const fc = [0, 1, 2].map((k) => (fit.mn[k] + fit.mx[k]) / 2), bc = b.c, zc = -100;                // wiring sits around z = -100..200 in the example
    for (let i = 0; i < tri.length; i += 3) {
      tri[i] = fc[0] + (tri[i] - bc[0]) * s; tri[i + 1] = fc[1] + (tri[i + 1] - bc[1]) * s; tri[i + 2] = fc[2] + (tri[i + 2] - zc) * s;
    }
    return tri;
  }
  const kinds = () => Object.keys(BODIES).map((k) => ({ id: k, name: BODIES[k].name }));
  /** STL (binary or ASCII) -> Float32Array of triangles. */
  function parseSTL(ab) {
    const dv = new DataView(ab);
    if (ab.byteLength > 84) {
      const n = dv.getUint32(80, true);
      if (84 + 50 * n === ab.byteLength) {
        const out = new Float32Array(n * 9); let o = 84, q = 0;
        for (let i = 0; i < n; i++) { o += 12; for (let k = 0; k < 9; k++) { out[q++] = dv.getFloat32(o, true); o += 4; } o += 2; }
        return out;
      }
    }
    const txt = new TextDecoder().decode(ab), re = /vertex\s+(\S+)\s+(\S+)\s+(\S+)/g, a = []; let m;
    while ((m = re.exec(txt))) a.push(+m[1], +m[2], +m[3]);
    if (a.length < 9 || a.length % 9) throw new Error('This file is not a valid STL (no triangles found).');
    return Float32Array.from(a);
  }
  function bounds(tri) {
    const mn = [1e30, 1e30, 1e30], mx = [-1e30, -1e30, -1e30], step = Math.max(3, Math.floor(tri.length / 3 / 40000) * 3);
    for (let i = 0; i < tri.length; i += step) for (let k = 0; k < 3; k++) { const v = tri[i + k]; if (v < mn[k]) mn[k] = v; if (v > mx[k]) mx[k] = v; }
    return { mn, mx, c: mn.map((v, i) => (v + mx[i]) / 2), e: Math.max(mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2], 1) };
  }
  root.TDRCar = { placeholder, kinds, parseSTL, bounds };
  if (typeof module === 'object' && module.exports) module.exports = root.TDRCar;
})(typeof window !== 'undefined' ? window : globalThis);

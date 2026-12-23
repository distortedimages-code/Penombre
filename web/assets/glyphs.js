// Pénombre — the small diagrams printed under every control, and one sentence about what each control does.
// The same drawing is used twice: printed small on the panel (the value it shows is the control's), and large on
// the screen while the control moves. Everything is drawn from the value: turning a knob moves its diagram.
//
//   PNB_GLYPH.kindOf(id, d)            which drawing a parameter uses (id without "tN.", d = layout entry)
//   PNB_GLYPH.draw(g, kind, o)         o: { w, h, n: 0..1, v: plain value, d, ph: 0..1 or null (moving), ink, hot, lw, ctx }
//   PNB_GLYPH.help(id, d)              the sentence
'use strict';
(() => {
  const TAU = Math.PI * 2;
  const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
  const hash = (k) => { const s = Math.sin(k * 127.1 + 311.7) * 43758.5453; return s - Math.floor(s); };
  const DIV = [4, 2, 1, 0.5, 0.25, 0.125, 2 / 3, 1 / 3, 1 / 6, 0.75, 0.375];
  const STACKS = [[0, 2, 4, 7], [0, 2, 4, 6], [0, 2, 6, 8], [0, 3, 6, 9], [0, 4, 7, 11], [0, 1, 4, 7], [0, 2, 4, 7], [0, 1, 2, 3]];
  const FIGURES = [[0, 1, 2, 3], [0, 1, 2, 3, 2, 1], [0, 2], [0, 2, 1, 2], [0, 2, 1, 3, 2, 4, 3, 5], [0, 1, 2, 1], [0, 1, 2], [0, 1, 2, 3, 4, 5, 4, 3, 2, 1]];
  const ORDERS = [null, [0, 1, 2, 3], [3, 2, 1, 0], [0, 1, 2, 3, 2, 1], [0, 3, 1, 2], [1, 2, 0, 3], [2, 0, 3, 1, 2, 0], null];
  const OSTINATI = [[[2], [2], [2], [2]], [[2], [1], [2], [1]], [[0], [1], [2], [3]], [[3], [2], [1], [0]], [[0, 1, 2], [], [0, 1, 2], []], [[0, 2], [1, 3], [0, 2], [1, 3]]];
  const BASS = [[0, 0, 0, 0], [0, null, null, null], [0, 2, 1, 3], [0, 0, 0, 0, 0, 0, 0, 0], [0, 1, 2, 3, 2, 1], [0, 3, 0, 3, 0, 3], [0, 2, 3, 2, 0, 2, 3, 2], [3, 1, 2, 0]];
  const contour = (p, x, k) => {
    switch (p) {
      case 1: return x; case 2: return 1 - x; case 3: return Math.sin(Math.PI * x); case 4: return 1 - Math.sin(Math.PI * x);
      case 5: return 0.5 + 0.5 * Math.sin(TAU * x); case 6: return (k % 2 ? 0.35 : 0) + 0.65 * x;
      case 7: return x < 0.6 ? 0.5 + 0.5 * x : 0.8 * (1 - (x - 0.6) / 0.4); case 8: return ((k % 3) + Math.floor(k / 3)) / 5; case 9: return hash(k + 3);
      default: return 0;
    }
  };

  // ---- drawing helpers, bound to one drawing
  function pen(g, o) {
    const lw = o.lw || 1.2, c = {
      g, w: o.w, h: o.h, n: o.n, v: o.v, d: o.d, ph: o.ph, ink: o.ink, hot: o.hot, lw, ctx: o.ctx || {}, bare: !!o.bare,
      line(pts, col, width) { g.strokeStyle = col || c.ink; g.lineWidth = width || lw; g.beginPath(); pts.forEach(([x, y], k) => (k ? g.lineTo(x, y) : g.moveTo(x, y))); g.stroke(); },
      seg(x0, y0, x1, y1, col, width) { c.line([[x0, y0], [x1, y1]], col, width); },
      fn(f, col, width, x0 = 0, x1 = o.w) { const p = [], N = Math.max(24, Math.round((x1 - x0) / 2)); for (let k = 0; k <= N; k++) { const x = x0 + (x1 - x0) * k / N; p.push([x, f((x - x0) / (x1 - x0))]); } c.line(p, col, width); },
      dot(x, y, r, col) { g.fillStyle = col || c.ink; g.beginPath(); g.arc(x, y, r, 0, TAU); g.fill(); },
      box(x, y, w, h, col) { g.fillStyle = col || c.ink; g.fillRect(x, y, w, h); },
      frame(x, y, w, h, col) { g.strokeStyle = col || c.ink; g.lineWidth = lw; g.strokeRect(x + lw / 2, y + lw / 2, w - lw, h - lw); },
      arrow(x0, y0, x1, y1, col) { const a = Math.atan2(y1 - y0, x1 - x0), s = Math.min(5 * lw / 1.2, Math.hypot(x1 - x0, y1 - y0)); c.seg(x0, y0, x1, y1, col);
        c.line([[x1 - s * Math.cos(a - 0.6), y1 - s * Math.sin(a - 0.6)], [x1, y1], [x1 - s * Math.cos(a + 0.6), y1 - s * Math.sin(a + 0.6)]], col); },
      alpha(a, f) { const p = g.globalAlpha; g.globalAlpha = p * a; f(); g.globalAlpha = p; },
      // k-th of n things on a time axis: lit as the moving phase passes over it
      lit(k, n, len = 1) { return c.ph != null && c.ph * n >= k && c.ph * n < k + len; },
    };
    return c;
  }
  const env = (c, pts, hotFrom, hotTo) => { c.line(pts); c.line(pts.slice(hotFrom, hotTo + 1), c.hot, c.lw * 1.5); };
  const row = (c, N, f) => {  // a row (two when long) of N cells
    const rows = N > 24 ? 2 : 1, per = Math.ceil(N / rows), cw = c.w / per, s = Math.min(cw * 0.72, c.h / rows * 0.62), ch = c.h / rows;
    for (let k = 0; k < N; k++) f(k, (k % per) * cw + (cw - s) / 2, Math.floor(k / per) * ch + (ch - s) / 2, s);
  };
  const hits = (steps, pulses, rot) => Array.from({ length: steps }, (_, s) => { const q = (((s - rot) % steps) + steps) % steps; return pulses > 0 && (q * pulses) % steps < pulses; });

  const D = {
    // ================================================================= rhythm
    division(c) { const n = Math.min(32, Math.round(4 / DIV[c.v] * 100) / 100), N = Math.ceil(n - 1e-6); c.seg(0, c.h - 1, c.w, c.h - 1);
      for (let k = 0; k < N; k++) { const x = k / n * (c.w - 2) + 1; c.seg(x, c.h - 1, x, k ? c.h * 0.35 : 0, c.hot, c.lit(k, N) ? c.lw * 2 : c.lw); } },
    steps(c) { row(c, c.v, (k, x, y, s) => c.frame(x, y, s, s, c.lit(k, c.v) ? c.hot : c.n && k === c.v - 1 ? c.hot : c.ink)); },
    pulses(c) { const N = c.ctx.steps || 16, H = hits(N, Math.min(c.v, N), c.ctx.rotate || 0); row(c, N, (k, x, y, s) => (H[k] ? c.box(x, y, s, s, c.hot) : c.dot(x + s / 2, y + s / 2, 0.9 * c.lw))); },
    rotate(c) { const N = c.ctx.steps || 16, r = c.v % N, H = hits(N, Math.min(c.ctx.pulses == null ? 5 : c.ctx.pulses, N), r);
      row(c, N, (k, x, y, s) => { if (H[k]) c.box(x, y, s, s, k === r ? c.hot : c.ink); else c.dot(x + s / 2, y + s / 2, 0.9 * c.lw); }); },
    repeats(c) { c.seg(0, c.h - 1, c.w, c.h - 1); for (let k = 0; k <= c.v; k++) { const x = 3 + k * (c.w - 8) / 8; c.seg(x, c.h - 1, x, c.h * (1 - 0.95 * Math.pow(0.82, k)), k ? c.hot : c.ink, k ? c.lw * 1.4 : c.lw * 1.4); } },
    rtime(c) { const s = [1, 0.5, 1 / 3, 0.25, 1 / 6, 0.125][c.v]; c.seg(0, c.h - 1, c.w, c.h - 1); for (let k = 0; k < 4; k++) { const x = 3 + k * s * (c.w - 8); if (x > c.w) break; c.seg(x, c.h - 1, x, c.h * (0.05 + 0.18 * k), k ? c.hot : c.ink, c.lw * 1.4); } },
    bounce(c) { const r = 1 - 0.5 * c.v; let x = 2, s = c.w * (r < 1 ? 0.36 : r > 1 ? 0.09 : 0.19), H = c.h - 3; const y = c.h - 1; c.seg(0, y, c.w, y);
      for (let k = 0; k < 7 && x + s < c.w + 6 && s > 1.2; k++) { const x0 = x, s0 = s, H0 = H; c.fn((u) => y - H0 * 4 * u * (1 - u), c.hot, c.lw * 1.2, x0, x0 + s0); x += s; s *= r; H *= r < 1 ? Math.max(0.5, r) : 0.92; } },
    accent(c) { const P = 8, a = Math.min(P, Math.round(c.v / (c.d.max || 16) * P)); c.seg(0, c.h - 1, c.w, c.h - 1);
      for (let k = 0; k < P; k++) { const x = 4 + k * (c.w - 8) / (P - 1), on = a > 0 && (k * a) % P < a; c.seg(x, c.h - 1, x, on ? 1 : c.h * 0.5, on ? c.hot : c.ink, on ? c.lw * 1.8 : c.lw); } },
    gate(c) { const st = c.w / 3.2, H = c.h * 0.26; for (let k = 0; k < 3; k++) { const x = 1 + k * st; c.seg(x, 1, x, c.h - 1); c.box(x, c.h * 0.17 + k * H, Math.max(1.5, Math.min(st * c.v, c.w - x)), H * 0.72, c.lit(k, 3.2) ? c.hot : c.hot); } },
    swing(c) { const n = 4, st = c.w / 4.2, off = (c.v - 50) / 50 * st; c.seg(0, c.h - 1, c.w, c.h - 1);
      for (let k = 0; k < n; k++) { const x = 3 + k * st, odd = k & 1; if (odd) c.alpha(0.5, () => c.seg(x, c.h - 1, x, c.h * 0.6)); const xx = x + (odd ? off : 0); c.dot(xx, c.h * 0.32, 2.4 * c.lw, odd ? c.hot : c.ink); c.seg(xx, c.h - 1, xx, c.h * 0.32, odd ? c.hot : c.ink); } },
    human(c) { const n = 6, st = c.w / n, seed = c.ph != null ? Math.floor(c.ph * 6) * 7 : 0; c.seg(0, c.h - 1, c.w, c.h - 1);
      for (let k = 0; k < n; k++) { const x = 3 + k * st, j = c.n * hash(k + seed + 1) * st * 0.62, y = c.h * (0.3 + (hash(k + seed + 40) - 0.5) * 0.5 * c.n); c.alpha(0.45, () => c.seg(x, c.h - 1, x, c.h * 0.62)); c.dot(x + j, y, 2 * c.lw, c.hot); } },
    prob(c) { const n = 8, seed = c.ph != null ? Math.floor(c.ph * 4) * 11 : 0; for (let k = 0; k < n; k++) { const x = (k + 0.5) * c.w / n, on = hash(k + seed + 5) <= c.n; if (on) c.dot(x, c.h / 2, 2.5 * c.lw, c.hot); else { c.g.strokeStyle = c.ink; c.g.lineWidth = c.lw * 0.8; c.g.beginPath(); c.g.arc(x, c.h / 2, 2.2 * c.lw, 0, TAU); c.g.stroke(); } } },
    vel(c) { const n = 5; for (let k = 0; k < n; k++) { const x = (k + 0.5) * c.w / n, H = (c.h - 2) * (0.1 + 0.9 * c.n) * (k % 2 ? 0.78 : 1); c.seg(x, c.h - 1, x, c.h - 1 - H, c.hot, c.lw * (1.2 + 1.6 * c.n)); } c.seg(0, c.h - 1, c.w, c.h - 1); },
    lock(c) { const on = c.v > 0.5, y = c.h / 2, m = c.w / 2; for (let r = 0; r < 2; r++) for (let k = 0; k < 5; k++) { const x = (r ? m + 6 : 0) + k * (m - 8) / 5 + 2; c.dot(x, c.h * (0.2 + 0.6 * hash(k + (on ? 0 : r * 17) + 2)), 1.7 * c.lw, r ? c.hot : c.ink); } c.seg(m, 2, m, c.h - 2); if (on) c.alpha(0.6, () => c.fn((u) => 2 + 0 * u, c.hot, c.lw * 0.8, 0, c.w)); void y; },
    seed(c) { for (let k = 0; k < 7; k++) c.dot((k + 0.5) * c.w / 7, 3 + (c.h - 6) * hash(k * 3 + c.v * 1.7 + 1), 2 * c.lw, c.hot); c.alpha(0.5, () => c.line(Array.from({ length: 7 }, (_, k) => [(k + 0.5) * c.w / 7, 3 + (c.h - 6) * hash(k * 3 + c.v * 1.7 + 1)]))); },
    follow(c) { const y = [0.7, 0.4, 0.55, 0.2]; for (let k = 0; k < 4; k++) { const x = k * c.w / 4 + 1, w = c.w / 4 - 3; c.box(x, c.h * y[k] - 1, w, 2 * c.lw, c.ink); c.dot(x + w / 2, c.v ? c.h * y[k] - 5 * c.lw : c.h * 0.12, 1.9 * c.lw, c.hot); } },
    // ================================================================= pitch
    oct(c) { const n = 7, s = c.w / n; for (let k = 0; k < n; k++) { const on = k === c.v - 1; if (on) c.box(k * s + 1, 1, s - 2, c.h - 2, c.hot); else c.frame(k * s + 1, 1, s - 2, c.h - 2); } },
    pitch(c) { const y = c.h / 2, m = Math.max(1, Math.abs(c.d.max)); c.alpha(0.6, () => c.seg(0, y, c.w, y)); const yy = y - c.v / m * (y - 3); for (let k = 0; k < 4; k++) { const x = (k + 0.5) * c.w / 4; c.box(x - c.w * 0.09, yy - 1.5 * c.lw - (k % 2) * 2, c.w * 0.18, 3 * c.lw, c.hot); } },
    voicing(c) { for (let k = 0; k < 6; k++) { const y = c.h - 2 - k * (c.h - 3) / 5.4; const on = k < c.v; c.alpha(on ? 1 : 0.35, () => c.box(c.w * 0.25, y - c.lw, c.w * 0.5, 2 * c.lw, on ? c.hot : c.ink)); } },
    range(c) { const n = 4; for (let o = 0; o < n; o++) { const on = o < c.v; c.alpha(on ? 1 : 0.35, () => { for (let k = 0; k < 3; k++) c.box((o * 3 + k + 0.2) * c.w / 12, c.h - 3 - ((o * 3 + k) / 11) * (c.h - 5), c.w / 12 * 0.7, 2 * c.lw, on ? c.hot : c.ink); }); } },
    stack(c) { const s = STACKS[c.v] || STACKS[0]; for (let k = 0; k < 4; k++) c.seg(c.w * 0.18, c.h - 2 - s[k] / 11.5 * (c.h - 4), c.w * 0.82, c.h - 2 - s[k] / 11.5 * (c.h - 4), k && c.v === 6 ? c.ink : c.hot, c.lw * 1.7); },
    order(c) { const o = ORDERS[c.v]; const Y = (i) => c.h - 3 - i / 3 * (c.h - 6);
      if (!o) { for (let r = 0; r < 2; r++) for (let k = 0; k < 4; k++) c.box(r * c.w / 2 + 4 + (c.v === 7 ? k * 3 * c.lw : 0), Y(k) - c.lw, c.w * 0.26, 2 * c.lw, c.hot); return; }
      const st = c.w / o.length; c.alpha(0.5, () => c.line(o.map((i, k) => [(k + 0.5) * st, Y(i)]))); o.forEach((i, k) => c.dot((k + 0.5) * st, Y(i), (c.lit(k, o.length) ? 3 : 2) * c.lw, c.hot)); },
    phrase(c) { D.contourOf(c, c.v, 1, 1); },
    phamt(c) { D.contourOf(c, c.ctx.phrase || 3, c.n, 1); },
    phlen(c) { const N = c.v; for (let k = 0; k < 16; k++) { const on = k < N; c.alpha(on ? 1 : 0.3, () => c.box(k * c.w / 16 + 0.6, c.h - 3 * c.lw, c.w / 16 - 1.2, 2 * c.lw, on ? c.hot : c.ink)); } c.fn((u) => c.h - 5 * c.lw - contour(c.ctx.phrase || 3, u, Math.floor(u * 9)) * (c.h - 7 * c.lw), c.ink, c.lw, 0, c.w * N / 16); },
    contourOf(c, p, amt) { const N = p === 8 ? 9 : 10, Y = (y) => c.h - 3 - y * amt * (c.h - 6); if (!p) { c.seg(0, c.h / 2, c.w, c.h / 2); return; }
      for (let k = 0; k < N; k++) { const u = k / (N - 1), y = Y(contour(p, u, k)); c.dot(2 + u * (c.w - 4), y, (c.lit(k, N) ? 2.7 : 1.7) * c.lw, c.hot); } if (p !== 9 && p !== 6 && p !== 8) c.alpha(0.5, () => c.fn((u) => Y(contour(p, u, 0)), c.ink, c.lw, 2, c.w - 2)); },
    melody(c) { let y = 0, pts = []; const N = 9; for (let k = 0; k < N; k++) { if (hash(k + 60) < c.n) y += hash(k + 90) < 0.5 ? -1 : 1; pts.push([2 + k * (c.w - 4) / (N - 1), c.h / 2 - clamp(y, -3, 3) * (c.h / 2 - 3) / 3]); } c.alpha(0.5, () => c.line(pts)); pts.forEach((p, k) => c.dot(p[0], p[1], (c.lit(k, N) ? 2.6 : 1.7) * c.lw, c.hot)); },
    // ================================================================= process, ostinato, bass
    gfig(c) { const f = FIGURES[c.v] || FIGURES[0], m = Math.max(2, ...f), st = c.w / f.length, Y = (i) => c.h - 3 - i / m * (c.h - 6); c.alpha(0.5, () => c.line(f.map((i, k) => [(k + 0.5) * st, Y(i)]))); f.forEach((i, k) => c.dot((k + 0.5) * st, Y(i), (c.lit(k, f.length) ? 3 : 2) * c.lw, c.hot)); },
    gproc(c) { const S = [[4, 4, 4, 4, 4, 4, 4], [1, 2, 3, 4, 5, 6, 7], [7, 6, 5, 4, 3, 2, 1], [1, 3, 5, 7, 5, 3, 1], [2, 4, 7, 4]][c.v]; const st = c.w / S.length; S.forEach((s, k) => c.box(k * st + 1, c.h - 1 - s / 7 * (c.h - 2), st - 2, s / 7 * (c.h - 2), c.lit(k, S.length) || c.ph == null ? c.hot : c.ink)); },
    greps(c) { const n = c.v; for (let k = 0; k < 16; k++) { const x = k * c.w / 16, on = k < n; c.alpha(on ? 1 : 0.3, () => c.line([[x + 0.5, c.h - 3], [x + c.w / 48, 4], [x + c.w / 24, c.h - 3]], on ? c.hot : c.ink)); } },
    gcross(c) { const A = [0, 2, 3, 3, 4][c.v], B = [0, 3, 4, 2, 4][c.v]; for (let k = 0; k < (A || 4); k++) c.dot((k + 0.5) / (A || 4) * c.w - c.w / (A || 4) / 2 + 3, c.h * 0.25, 2 * c.lw, c.ink); for (let k = 0; k < B; k++) c.dot(k / B * c.w + 3, c.h * 0.78, 2 * c.lw, c.hot); },
    ginv(c) { const T = [0, 4, 7]; const k0 = Math.max(0, c.v - 1); for (let k = 0; k < 3; k++) { const i = T[(k + k0) % 3] + 12 * Math.floor((k + k0) / 3); c.seg(c.w * 0.25, c.h - 2 - i / 17 * (c.h - 4), c.w * 0.75, c.h - 2 - i / 17 * (c.h - 4), c.v === 0 || (k + k0) % 3 === 0 ? c.hot : c.ink, c.lw * 1.8); } },
    gacc(c) { for (let k = 0; k < 9; k++) { const x = (k + 0.5) * c.w / 9, a = k % 3 === 0; c.seg(x, c.h - 1, x, c.h * (a ? 0.55 - 0.52 * c.n : 0.55), a ? c.hot : c.ink, a ? c.lw * 1.8 : c.lw); } },
    fost(c) { const o = OSTINATI[c.v]; for (let r = 0; r < 2; r++) o.forEach((nn, k) => nn.forEach((i) => c.dot((r * 4 + k + 0.5) * c.w / 8, c.h - 3 - i / 3 * (c.h - 6), (c.lit(r * 4 + k, 8) ? 2.8 : 1.9) * c.lw, c.hot))); },
    fmel(c) { const p = [[0.05, 0.4], [0.3, 0.2], [0.42, 0.3], [0.6, 0.05]]; for (let k = 0; k < 10; k++) c.dot((k + 0.5) * c.w / 10, c.h - 2.5, 1.1 * c.lw); c.alpha(0.15 + 0.85 * c.n, () => p.forEach(([x, y], k) => c.box(x * c.w, y * c.h + 1, ((p[k + 1] || [0.95])[0] - x) * c.w - 2, 2.2 * c.lw, c.hot))); },
    fbass(c) { for (let k = 0; k < 8; k++) c.dot((k + 0.5) * c.w / 8, k % 2 ? 3 : 7, 1.3 * c.lw); c.alpha(c.v ? 1 : 0.25, () => c.box(1, c.h - 4 * c.lw, c.w - 2, 2.6 * c.lw, c.v ? c.hot : c.ink)); },
    fswell(c) { const per = clamp(c.v / 32, 0.06, 1); c.fn((u) => c.h - 2 - (0.5 - 0.5 * Math.cos(TAU * u / per)) * (c.h - 4), c.hot, c.lw * 1.4); },
    fswdep(c) { c.fn((u) => c.h - 2 - (1 - c.n + c.n * (0.35 + 0.65 * (0.5 - 0.5 * Math.cos(TAU * u * 1.5)))) * (c.h - 5), c.hot, c.lw * 1.4); c.seg(0, c.h - 1, c.w, c.h - 1); },
    frub(c) { let x = 2; for (let k = 0; k < 9; k++) { c.seg(x, 3, x, c.h - 2, k > 5 ? c.hot : c.ink, c.lw * 1.3); x += c.w / 11 * (1 + c.n * (k > 4 ? 0.35 * (k - 4) : 0)); if (x > c.w) break; } },
    fbreath(c) { const cut = 1 - 0.5 * c.n; for (let k = 0; k < 12; k++) { const u = (k + 0.5) / 12, on = u < cut; if (on) c.dot(u * c.w, k % 2 ? c.h * 0.32 : c.h * 0.6, 1.8 * c.lw, c.ink); } if (cut < 0.98) c.line([[cut * c.w + 2, 3], [cut * c.w + 2, 1.5], [c.w - 1, 1.5], [c.w - 1, 3]], c.hot); },
    dens(c) { for (let k = 0; k < 14; k++) { const on = hash(k + 21) < 0.08 + c.n * 0.95; c.seg((k + 0.5) * c.w / 14, c.h - 2, (k + 0.5) * c.w / 14, on ? c.h * 0.2 : c.h - 4, on ? c.hot : c.ink, on ? c.lw * 1.5 : c.lw); } },
    ring(c) { const st = c.w / 4.4; for (let k = 0; k < 4; k++) { const x = 1 + k * st, y = c.h * (0.15 + 0.2 * k); c.box(x, y, 2 * c.lw, c.h * 0.17, c.hot); c.alpha(0.6, () => c.box(x, y + c.h * 0.05, Math.min(c.w - x, st * (0.6 + 3.4 * c.n * c.n)), 1.4 * c.lw, c.hot)); } },
    bsrc(c) { for (let k = 0; k < 6; k++) { const x = (k + 0.5) * c.w / 6, on = k === c.v; c.dot(x, 4, (on ? 2.6 : 1.6) * c.lw, on ? c.hot : c.ink); if (on) c.arrow(x, 8, x, c.h - 6, c.hot); } c.box(c.w * 0.1, c.h - 3 * c.lw, c.w * 0.8, 2 * c.lw, c.hot); },
    bstyle(c) { const o = BASS[c.v], st = c.w / o.length; o.forEach((i, k) => { if (i != null) c.box(k * st + 1, c.h - 4 - i / 3 * (c.h - 7), c.v === 1 ? c.w - 2 : st - 2.4, 2.2 * c.lw, c.lit(k, o.length) || c.ph == null ? c.hot : c.ink); }); },
    brhy(c) { const top = [0.02, 0.2, 0.32, 0.55, 0.7, 0.88], bot = c.v === 1 ? top : c.v === 0 ? [0.02, 0.27, 0.52, 0.77] : [0.02, 0.52]; top.forEach((x) => c.box(x * c.w, 3, 4 * c.lw, 2 * c.lw)); bot.forEach((x, k) => c.box(x * c.w, c.h - 6, (c.v === 2 ? 0.45 * c.w : 5 * c.lw), 2.4 * c.lw, c.hot)); if (c.v === 1) top.forEach((x) => c.alpha(0.5, () => c.seg(x * c.w + 2, 8, x * c.w + 2, c.h - 8))); },
    glide(c) { const u0 = c.d.type === 3 ? (c.v ? 0.5 : 0.02) : 0.03 + 0.6 * c.n, y0 = c.h - 4, y1 = 4, m = c.w * 0.3; c.seg(0, y0, m, y0, c.ink, c.lw * 1.5); c.fn((u) => y0 + (y1 - y0) * (0.5 - 0.5 * Math.cos(Math.PI * u)), c.hot, c.lw * 1.5, m, m + c.w * u0); c.seg(m + c.w * u0, y1, c.w, y1, c.ink, c.lw * 1.5); },
    // ================================================================= harmony
    key(c) { D.pcs(c, new Set([c.v]), null); },
    scale(c) { D.pcs(c, new Set((c.ctx.scale || [0, 2, 4, 5, 7, 9, 11]).map((i) => (i + (c.ctx.tonic || 0)) % 12)), c.ctx.tonic || 0); },
    pcs(c, on, root) { const wh = [0, 2, 4, 5, 7, 9, 11], bl = [[1, 0], [3, 1], [6, 3], [8, 4], [10, 5]], s = c.w / 7;
      wh.forEach((p, k) => { if (on.has(p)) c.box(k * s + 1, c.h * 0.52, s - 2, c.h * 0.46, root === p ? c.hot : root == null ? c.hot : c.ink); else c.frame(k * s + 1, c.h * 0.52, s - 2, c.h * 0.46); });
      bl.forEach(([p, k]) => { const x = (k + 1) * s - s * 0.36; if (on.has(p)) c.box(x, 1, s * 0.72, c.h * 0.42, root === p || root == null ? c.hot : c.ink); else c.frame(x, 1, s * 0.72, c.h * 0.42); }); },
    bpb(c) { const n = [2, 3, 4, 5, 6, 7][c.v]; c.seg(0, c.h - 1, c.w, c.h - 1); for (let k = 0; k < n; k++) { const x = 3 + k * (c.w - 6) / n; c.seg(x, c.h - 1, x, k ? c.h * 0.45 : 1, k ? c.ink : c.hot, k ? c.lw * 1.3 : c.lw * 2); } },
    prog(c) { const P = [[0, 8, 0, 8], [0, 0, 0, 0], [0, 5, 9, 5], [0, 1, 0, 10], [0, 5, 7, 0]][c.v], B = [0, 7, 5, 3]; P.forEach((r, k) => { const x = k * c.w / 4 + 1, w = c.w / 4 - 3; [0, 4, 7].forEach((i) => c.box(x, c.h - 5 - ((r + i) % 19) / 19 * (c.h - 7), w, 1.7 * c.lw, c.v === 4 ? c.hot : c.ink)); if (c.v === 1) c.box(x, c.h - 2.4 - B[k] / 7 * 0.3 * c.h, w, 1.9 * c.lw, c.hot); else if (c.v !== 4) c.box(x, c.h - 5 - (r % 19) / 19 * (c.h - 7), w, 1.9 * c.lw, c.hot); }); },
    changes(c) { for (let k = 0; k < 8; k++) { const on = k < c.v, x = k * c.w / 8 + 1, w = c.w / 8 - 2; if (on) c.box(x, 3, w, c.h - 6, c.lit(k, c.v) || c.ph == null ? c.hot : c.ink); else c.alpha(0.5, () => c.frame(x, 3, w, c.h - 6)); } },
    bars(c) { const b = [0.5, 1, 2, 4, 8][c.v]; for (let k = 0; k <= 8; k++) c.alpha(0.6, () => c.seg(0.6 + k * (c.w - 1.2) / 8, c.h - 5, 0.6 + k * (c.w - 1.2) / 8, c.h)); c.box(1, 3, (c.w - 2) * b / 8 - 1, c.h - 10, c.hot); },
    nth(c) { const N = c.d.max - c.d.min + 1, k0 = c.v - c.d.min; for (let k = 0; k < N; k++) { const x = (k + 0.5) * c.w / N; if (k === k0) c.dot(x, c.h / 2, 3 * c.lw, c.hot); else c.dot(x, c.h / 2, 1.3 * c.lw); } },
    mutation(c) { const seed = c.ph != null ? Math.floor(c.ph * 3) * 5 : 0; for (let k = 0; k < 6; k++) { const m = k > 0 && hash(k + 31 + seed) < c.n, x = k * c.w / 6 + 1, w = c.w / 6 - 3; [0.1, 0.4, 0.7].forEach((y, j) => c.box(x, (y + (m ? [0.14, -0.12, 0.12][j] : 0)) * c.h + 1, w, 1.9 * c.lw, m ? c.hot : c.ink)); } },
    keychord(c) { D.pcs(c, new Set([0, 4, 7]), c.v ? null : -1); },
    tuning(c) { const s = c.ctx.cents && c.ctx.cents.length ? c.ctx.cents : null, per = c.ctx.period || 1200, a = c.d.type === 2 ? 1 : c.n; c.seg(0, c.h / 2, c.w, c.h / 2); for (let k = 0; k <= 12; k++) c.alpha(0.6, () => c.seg(1 + k / 12 * (c.w - 2), c.h / 2, 1 + k / 12 * (c.w - 2), 3));
      if (s) s.concat([per]).forEach((x) => { const near = Math.round(x / per * 12) / 12 * per, xx = near + (x - near) * a; c.seg(1 + xx / per * (c.w - 2), c.h / 2, 1 + xx / per * (c.w - 2), c.h - 2, c.hot, c.lw * 1.5); }); },
    fork(c) { const m = c.w / 2, a = c.ph != null ? Math.sin(c.ph * TAU * 6) * 1.5 : 0; c.line([[m - 6 - a, 2], [m - 6, c.h * 0.55], [m, c.h * 0.7], [m + 6, c.h * 0.55], [m + 6 + a, 2]], c.hot, c.lw * 1.6); c.seg(m, c.h * 0.7, m, c.h - 1, c.hot, c.lw * 1.6); const x = c.n * c.w; c.seg(x, c.h - 4, x, c.h, c.ink); },
    link(c) { const m = c.w / 2; c.frame(m - 22, 5, 16, c.h - 10, c.v ? c.hot : c.ink); c.frame(m + 6, 5, 16, c.h - 10, c.v ? c.hot : c.ink); if (c.v) c.arrow(c.v === 2 ? m - 5 : m + 5, c.h / 2, c.v === 2 ? m + 5 : m - 5, c.h / 2, c.hot); },
    // ================================================================= sound: envelope
    attack(c) { const x = 2 + c.n * c.w * 0.55; env(c, [[0, c.h - 2], [2, c.h - 2], [x, 2], [c.w * 0.8, 2], [c.w, c.h - 2]], 1, 2); },
    decay(c) { const k = 1.2 + 14 * Math.pow(1 - c.n, 2); c.seg(3, c.h - 2, 3, 2); c.fn((u) => c.h - 2 - (c.h - 4) * Math.exp(-k * u), c.hot, c.lw * 1.5, 3, c.w); },
    sustain(c) { const y = c.h - 2 - c.n * (c.h - 5); env(c, [[1, c.h - 2], [6, 2], [c.w * 0.25, y], [c.w * 0.75, y], [c.w * 0.9, c.h - 2]], 2, 3); },
    release(c) { const x = c.w * 0.4; c.line([[1, c.h - 2], [5, 3], [x, 3]]); const k = 1.5 + 14 * Math.pow(1 - c.n, 2); c.fn((u) => c.h - 2 - (c.h - 5) * Math.exp(-k * u), c.hot, c.lw * 1.5, x, c.w); },
    // spectrum
    lowpass(c) { const x = 4 + c.n * (c.w - 12); c.fn((u) => { const f = u * c.w; return 5 + (f > x ? Math.min(c.h - 6, (f - x) * 1.6) : 0); }, c.hot, c.lw * 1.5); c.seg(0, c.h - 1, c.w, c.h - 1); },
    highpass(c) { const x = 2 + c.n * (c.w * 0.75); c.fn((u) => { const f = u * c.w; return 5 + (f < x ? Math.min(c.h - 6, (x - f) * 1.6) : 0); }, c.hot, c.lw * 1.5); c.seg(0, c.h - 1, c.w, c.h - 1); },
    reso(c) { const x = c.w * 0.55; c.fn((u) => { const f = u * c.w, p = Math.exp(-Math.pow((f - x) / (3 + 4 * (1 - c.n)), 2)) * c.n * c.h * 0.55; return clamp(c.h * 0.6 - p + (f > x ? (f - x) * 1.2 : 0), 1, c.h - 1); }, c.hot, c.lw * 1.5); },
    tilt(c) { const N = 11; for (let k = 0; k < N; k++) { const u = k / (N - 1), a = Math.exp(-u * (3.6 - 3.4 * c.n)); c.seg((k + 0.5) * c.w / N, c.h - 1, (k + 0.5) * c.w / N, c.h - 1 - a * (c.h - 3), u > 0.35 ? c.hot : c.ink, c.lw * 1.5); } },
    partials(c) { const N = 8; for (let k = 0; k < N; k++) { const x0 = (k + 0.6) * c.w / (N + 1.4), x = x0 + c.n * c.n * k * k * 0.28 * c.w / 70; c.alpha(0.4, () => c.seg(x0, c.h - 1, x0, c.h - 5)); c.seg(x, c.h - 1, x, 2 + k * (c.h - 6) / N, k ? c.hot : c.ink, c.lw * 1.4); } },
    damp(c) { for (let r = 0; r < 3; r++) { const k = 1.4 + r * 6 * c.n; c.fn((u) => 3 + r * (c.h - 5) / 3 + (c.h / 3.4) * (1 - Math.exp(-k * u)), r ? c.hot : c.ink, c.lw * (1.6 - r * 0.3), 1, c.w); } },
    drive(c) { const G = 1 + 7 * c.n, p = (c.ph || 0) * TAU; c.fn((u) => c.h / 2 - Math.tanh(G * Math.sin(u * TAU * 2 + p)) / Math.tanh(G) * (c.h / 2 - 2), c.hot, c.lw * 1.4); },
    wave(c) { const s = c.v, p = c.ph || 0, r = (u) => { const f = (u * 2 + p) % 1; switch (s) { case 0: return Math.sin(TAU * f); case 1: return 1 - 4 * Math.abs(f - 0.5); case 2: return 2 * f - 1; case 3: return 1 - 2 * f; case 4: return f < 0.5 ? 1 : -1; case 5: return 2 * hash(Math.floor((u * 2 + p) * 3)) - 1; case 6: { const q = (u * 2 + p) * 2, a = Math.floor(q), e = q - a, m = e * e * (3 - 2 * e); return 2 * (hash(a) * (1 - m) + hash(a + 1) * m) - 1; } default: return Math.sin(TAU * f) * 0.6 + 0.4 * Math.sin(TAU * f * 3.1); } }; c.fn((u) => c.h / 2 - r(u) * (c.h / 2 - 2), c.hot, c.lw * 1.4); },
    pw(c) { const d = 0.08 + 0.84 * (1 - c.n); const pts = []; for (let k = 0; k < 3; k++) { const x = k * c.w / 3; pts.push([x, c.h - 3], [x, 3], [x + d * c.w / 3 * 0.6, 3], [x + d * c.w / 3 * 0.6, c.h - 3]); } pts.push([c.w, c.h - 3]); c.line(pts, c.hot, c.lw * 1.4); },
    noise(c) { for (let k = 0; k < 46; k++) { const on = k / 46 < c.n; c.alpha(on ? 1 : 0.25, () => c.dot(hash(k * 2 + 1 + (c.ph != null ? Math.floor(c.ph * 12) : 0)) * c.w, 2 + hash(k * 3 + 7) * (c.h - 4), 0.9 * c.lw, on ? c.hot : c.ink)); } },
    formant(c) { const o = c.n; c.g.strokeStyle = c.hot; c.g.lineWidth = c.lw * 1.5; c.g.beginPath(); c.g.ellipse(c.w / 2, c.h / 2, 7 + 8 * (1 - Math.abs(o - 0.5)), 2 + (c.h / 2 - 4) * Math.sin(Math.PI * clamp(o, 0.08, 0.92)), 0, 0, TAU); c.g.stroke(); },
    // movement
    vibrato(c) { const p = (c.ph || 0) * TAU; c.alpha(0.5, () => c.seg(0, c.h / 2, c.w, c.h / 2)); c.fn((u) => c.h / 2 - Math.sin(u * TAU * 3.5 - p) * c.n * (c.h / 2 - 2), c.hot, c.lw * 1.4); },
    rate(c) { const p = (c.ph || 0) * TAU, f = 1 + 9 * c.n; c.fn((u) => c.h / 2 - Math.sin(u * TAU * f - p) * (c.h / 2 - 4), c.hot, c.lw * 1.3); },
    onset(c) { const p = (c.ph || 0) * TAU, x0 = c.n * 0.8; c.fn((u) => c.h / 2 - Math.sin(u * TAU * 5 - p) * clamp((u - x0) * 5, 0, 1) * (c.h / 2 - 3), c.hot, c.lw * 1.3); c.seg(x0 * c.w, 2, x0 * c.w, c.h - 2); },
    tremolo(c) { c.g.fillStyle = c.hot; const p = (c.ph || 0) * TAU; for (let k = 0; k < 26; k++) { const a = (1 - c.n * (0.5 + 0.5 * Math.cos(k * 0.72 - p))) * (c.h / 2 - 2); c.seg((k + 0.5) * c.w / 26, c.h / 2 - a, (k + 0.5) * c.w / 26, c.h / 2 + a, c.hot, c.lw); } },
    detune(c) { const p = (c.ph || 0) * TAU; c.fn((u) => c.h / 2 - Math.sin(u * TAU * 4 + p) * (c.h / 2 - 3), c.ink, c.lw); c.fn((u) => c.h / 2 - Math.sin(u * TAU * (4 + 1.3 * c.n) + p) * (c.h / 2 - 3), c.hot, c.lw * 1.3); },
    wear(c) { const s = c.ph != null ? Math.floor(c.ph * 8) : 0; c.fn((u) => c.h / 2 - (Math.sin(u * 23 + s) * 0.5 + Math.sin(u * 61 + s * 2) * 0.3 + Math.sin(u * 9 - s) * 0.5) * c.n * (c.h / 2 - 3), c.hot, c.lw * 1.4); c.alpha(0.5, () => c.seg(0, c.h / 2, c.w, c.h / 2)); },
    // gesture on the instrument
    hard(c) { const w = c.w * (0.34 - 0.29 * c.n), m = c.w * 0.42; c.seg(0, c.h - 2, c.w, c.h - 2); c.fn((u) => c.h - 2 - Math.sin(Math.PI * u) * (c.h - 4) * (0.6 + 0.4 * c.n), c.hot, c.lw * 1.5, m - w, m + w); },
    place(c) { const y = c.h * 0.6, x = 4 + c.n * (c.w - 8); c.seg(1, 3, 1, c.h - 1); c.seg(c.w - 1, 3, c.w - 1, c.h - 1); c.seg(1, y, c.w - 1, y, c.ink, c.lw * 1.3); c.arrow(x, 1, x, y - 1.5, c.hot); },
    force(c) { const y = c.h * 0.8, b = c.n * c.h * 0.2; c.line([[1, y - b], [c.w / 2, y + b * 0.6], [c.w - 1, y - b]], c.ink, c.lw * 1.4); c.g.lineWidth = 1; c.arrow(c.w / 2, 1, c.w / 2, y - b * 0.2 - 2, c.hot); c.seg(c.w / 2 - 3 - 9 * c.n, 1.5, c.w / 2 + 3 + 9 * c.n, 1.5, c.hot, c.lw * (1 + 1.6 * c.n)); },
    speed(c) { const L = 8 + c.n * (c.w - 14); c.seg(1, c.h * 0.7, c.w - 1, c.h * 0.7); c.arrow(3, c.h * 0.35, 3 + L, c.h * 0.35, c.hot); },
    air(c) { for (let r = 0; r < 3; r++) c.fn((u) => c.h * (0.25 + 0.25 * r) + Math.sin(u * 7 + r + (c.ph || 0) * TAU) * 2.2 * c.n, r * 0.34 < c.n + 0.05 ? c.hot : c.ink, c.lw * (0.7 + 1.1 * c.n), 2, 6 + (c.w - 8) * (0.3 + 0.7 * c.n)); },
    legato(c) { const on = c.v > 0.5 || (c.d.type === 0 && c.n > 0.5); for (let k = 0; k < 3; k++) c.box(1 + k * c.w / 3, c.h * (0.65 - 0.2 * k), c.w / 3 - (on ? 0 : 7), 2.4 * c.lw, on ? c.hot : c.ink); if (on) c.fn((u) => 5 - Math.sin(Math.PI * u) * 4, c.hot, c.lw, 4, c.w - 4); },
    // space
    level(c) { const N = 12, k0 = Math.round(c.n * N); for (let k = 0; k < N; k++) c.box(k * c.w / N + 0.8, c.h - 2 - (k + 1) / N * (c.h - 4), c.w / N - 1.6, (k + 1) / N * (c.h - 4), k < k0 ? c.hot : 'rgba(255,255,255,.10)'); },
    pan(c) { const y = c.h * 0.7, x = 4 + c.n * (c.w - 8); c.seg(4, y, c.w - 4, y); c.seg(c.w / 2, y - 4, c.w / 2, y + 4); c.dot(x, y, 3 * c.lw, c.hot); },
    send(c) { const y = c.h / 2; c.frame(1, y - 6, 12, 12); for (let k = 0; k < 3; k++) c.g.lineWidth = c.lw; if (c.n > 0.004) c.arrow(16, y, 18 + c.n * (c.w - 42), y, c.hot); c.g.strokeStyle = c.ink; for (let r = 0; r < 3; r++) c.alpha(0.3 + c.n * 0.7, () => { c.g.strokeStyle = r / 3 < c.n ? c.hot : c.ink; c.g.lineWidth = c.lw; c.g.beginPath(); c.g.arc(c.w - 18, y, 4 + r * 4, -0.9, 0.9); c.g.stroke(); }); },
    mix(c) { c.line([[1, 3], [c.w - 1, c.h - 3]]); c.line([[1, c.h - 3], [c.w - 1, 3]], c.hot, c.lw * 1.2); const x = 1 + c.n * (c.w - 2); c.seg(x, 1, x, c.h - 1); c.dot(x, c.h - 3 - c.n * (c.h - 6), 2.5 * c.lw, c.hot); },
    width(c) { const m = c.w / 2, s = 3 + c.n * (m - 8); c.g.strokeStyle = c.hot; for (const q of [-1, 1]) for (let r = 0; r < 2; r++) { c.g.lineWidth = c.lw * 1.3; c.g.beginPath(); c.g.arc(m + q * (s - 6), c.h / 2, 5 + r * 3.5, q > 0 ? -1 : Math.PI - 1, q > 0 ? 1 : Math.PI + 1); c.g.stroke(); } c.dot(m, c.h / 2, 1.6 * c.lw); },
    distance(c) { const x = 12 + c.n * (c.w - 22); c.dot(4, c.h / 2, 2.6 * c.lw, c.ink); c.g.strokeStyle = c.hot; for (let r = 1; r < 5; r++) { const q = r * (x - 6) / 5; c.alpha(1 - r * 0.17, () => { c.g.lineWidth = c.lw; c.g.beginPath(); c.g.arc(4, c.h / 2, q, -Math.asin(Math.min(1, (c.h / 2 - 1) / Math.max(q, c.h / 2 - 1))) * 0.8, Math.asin(Math.min(1, (c.h / 2 - 1) / Math.max(q, c.h / 2 - 1))) * 0.8); c.g.stroke(); }); } c.frame(x, c.h / 2 - 5, 5, 10, c.hot); },
    room(c) { const s = 0.3 + 0.7 * c.n, w = c.w * 0.9 * s, h = (c.h - 2) * s, x = (c.w - w) / 2, y = (c.h - h) / 2; c.frame(x, y, w, h, c.hot); c.frame(x + w * 0.27, y + h * 0.27, w * 0.46, h * 0.46); [[0, 0], [1, 0], [0, 1], [1, 1]].forEach(([a, b]) => c.seg(x + a * w, y + b * h, x + w * (0.27 + 0.46 * a), y + h * (0.27 + 0.46 * b))); },
    tail(c) { const k = 0.8 + 12 * Math.pow(1 - c.n, 2); for (let i = 0; i < 30; i++) { const u = i / 30, a = Math.exp(-k * u) * (0.55 + 0.45 * hash(i + 3)); c.seg(1 + u * (c.w - 2), c.h / 2 - a * (c.h / 2 - 1), 1 + u * (c.w - 2), c.h / 2 + a * (c.h / 2 - 1), c.hot, c.lw); } },
    predelay(c) { const x = 4 + c.n * c.w * 0.5; c.seg(2, 1, 2, c.h - 1, c.ink, c.lw * 1.6); for (let i = 0; i < 14; i++) { const a = Math.exp(-i * 0.2); c.seg(x + 3 + i * 2.6, c.h / 2 - a * c.h * 0.42, x + 3 + i * 2.6, c.h / 2 + a * c.h * 0.42, c.hot, c.lw); } },
    taps(c) { const s = 0.07 + 0.4 * c.n; c.seg(0, c.h - 1, c.w, c.h - 1); for (let k = 0; k < 12; k++) { const x = 3 + k * s * c.w; if (x > c.w) break; c.seg(x, c.h - 1, x, c.h - 1 - (c.h - 2) * Math.pow(0.72, k), k ? c.hot : c.ink, c.lw * 1.5); } },
    feedback(c) { c.seg(0, c.h - 1, c.w, c.h - 1); for (let k = 0; k < 9; k++) c.seg(3 + k * c.w / 9, c.h - 1, 3 + k * c.w / 9, c.h - 1 - (c.h - 2) * Math.pow(clamp(c.n, 0, 0.99), k), k ? c.hot : c.ink, c.lw * 1.5); },
    heads(c) { const on = String((c.d.choices || [])[c.v] || ''); for (let k = 0; k < 3; k++) { const x = c.w * (0.2 + 0.3 * k), o = on.includes(String(k + 1)); if (o) c.box(x - 5, 5, 10, c.h - 9, c.hot); else c.frame(x - 5, 5, 10, c.h - 9); } c.seg(0, c.h - 3, c.w, c.h - 3); },
    tape(c) { const r = c.h / 2 - 2, p = (c.ph || 0) * TAU * (c.d.min < 0 ? c.v / 12 : 1); [r + 2, c.w - r - 2].forEach((x) => { c.g.strokeStyle = c.ink; c.g.lineWidth = c.lw; c.g.beginPath(); c.g.arc(x, c.h / 2, r, 0, TAU); c.g.stroke(); for (let k = 0; k < 3; k++) c.seg(x, c.h / 2, x + r * 0.8 * Math.cos(p + k * 2.09), c.h / 2 + r * 0.8 * Math.sin(p + k * 2.09), c.hot); }); c.seg(r + 2, c.h - 1.5, c.w - r - 2, c.h - 1.5); },
    loop(c) { const y = c.h / 2, m = c.w / 2, on = c.v > 0.5 || c.d.type !== 3; c.g.strokeStyle = on ? c.hot : c.ink; c.g.lineWidth = c.lw * 1.4; c.g.beginPath(); c.g.ellipse(m, y, c.w * 0.26, c.h / 2 - 3, 0, 0.5, TAU - 0.1); c.g.stroke(); c.line([[m + c.w * 0.26 - 5, y - 5], [m + c.w * 0.26, y - 1], [m + c.w * 0.26 + 4, y - 6]], on ? c.hot : c.ink); },
    freeze(c) { const m = c.w / 2, r = c.h / 2 - 1, on = c.v > 0.5; for (let k = 0; k < 3; k++) { const a = k * Math.PI / 3 + Math.PI / 2; c.seg(m - r * Math.cos(a), c.h / 2 - r * Math.sin(a), m + r * Math.cos(a), c.h / 2 + r * Math.sin(a), on ? c.hot : c.ink, c.lw * 1.3); } },
    reverse(c) { const on = c.v > 0.5, y = c.h / 2; if (on) c.arrow(c.w - 6, y, 6, y, c.hot); else c.arrow(6, y, c.w - 6, y); },
    shimmer(c) { for (let k = 0; k < 5; k++) { const on = k / 5 < c.n + 0.02 && c.n > 0.01; c.alpha(on ? 1 : 0.3, () => c.seg(4 + k * c.w / 5, c.h - 3 - k * (c.h - 6) / 5, c.w / 5 + k * c.w / 5, c.h - 3 - (k + 0.8) * (c.h - 6) / 5, on ? c.hot : c.ink, c.lw * 1.5)); } },
    sympathy(c) { for (let r = 0; r < 4; r++) { const a = r === 0 ? 2.6 : c.n * 2.4 * (1 - r * 0.16); c.fn((u) => 3 + r * (c.h - 6) / 3 + Math.sin(Math.PI * u) * Math.sin(u * TAU * 3 + r + (c.ph || 0) * TAU * 2) * a, r ? c.hot : c.ink, c.lw); } },
    body(c) { const m = c.w / 2, s = 0.5 + 0.5 * c.n, y = c.h / 2; c.g.strokeStyle = c.hot; c.g.lineWidth = c.lw * 1.4; c.g.beginPath(); c.g.ellipse(m - 9 * s, y, 11 * s, (c.h / 2 - 1) * s, 0, 0.6, TAU - 0.6); c.g.stroke(); c.g.beginPath(); c.g.ellipse(m + 9 * s, y, 8 * s, (c.h / 2 - 3) * s, 0, Math.PI + 0.7, Math.PI - 0.7 + TAU); c.g.stroke(); c.dot(m, y, 2 * c.lw); },
    glue(c) { const y = c.h / 2, a = [0.9, 0.35, 0.7, 0.25, 0.8, 0.5]; a.forEach((v, k) => { const t = 0.6, r = v + (t - v) * c.n * 0.8; c.seg((k + 0.5) * c.w / 6, y - r * (y - 1), (k + 0.5) * c.w / 6, y + r * (y - 1), c.hot, c.lw * 2); }); c.alpha(0.5, () => { c.seg(0, y * 0.4, c.w, y * 0.4); c.seg(0, y * 1.6, c.w, y * 1.6); }); },
    count(c) { const N = Math.min(24, Math.round(c.d.max)), k0 = Math.round(c.v), rows = N > 12 ? 2 : 1, per = Math.ceil(N / rows); for (let k = 0; k < N; k++) { const x = ((k % per) + 0.5) * c.w / per, y = rows === 1 ? c.h / 2 : c.h * (0.28 + 0.44 * Math.floor(k / per)); if (k < k0) c.dot(x, y, 2 * c.lw, c.hot); else c.alpha(0.5, () => c.dot(x, y, 1.1 * c.lw)); } },
    drawbar(c) { const L = c.n * (c.h - 7); c.frame(c.w / 2 - 5, 1, 10, c.h - 2); c.box(c.w / 2 - 5, 1, 10, 4 + L, c.hot); },
    macro(c) { const m = c.w / 2, x = c.n * c.w, y = c.h - 4; c.seg(0, y, c.w, y); c.seg(m, y - 4, m, y + 3); c.box(Math.min(m, x), y - 9, Math.abs(x - m), 5, c.hot); c.seg(x, y - 13, x, y + 1, c.hot, c.lw * 1.5); },
    choice(c) { const N = c.d.max - c.d.min + 1; if (N <= 16) { D.nth(c); return; } const x = c.n * (c.w - 8); c.seg(0, c.h / 2, c.w, c.h / 2); c.box(x, c.h / 2 - 4, 8, 8, c.hot); },
    onoff(c) { c.g.strokeStyle = c.v > 0.5 ? c.hot : c.ink; c.g.lineWidth = c.lw * 1.4; c.g.beginPath(); c.g.arc(c.w / 2, c.h / 2, 5, 0, TAU); c.g.stroke(); if (c.v > 0.5) c.dot(c.w / 2, c.h / 2, 2.6, c.hot); },
    amount(c) { const y = c.h * 0.62, bip = c.d.min < 0 && c.d.max > 0, z = bip ? -c.d.min / (c.d.max - c.d.min) : 0; c.frame(0.5, y - 4, c.w - 1, 8); c.box(1 + Math.min(z, c.n) * (c.w - 2), y - 4, Math.max(1.5, Math.abs(c.n - z) * (c.w - 2)), 8, c.hot); },
  };

  // ---- which drawing: exact names of the sequencer and the harmony, then families of sound parameters
  const EXACT = {
    // harmony
    'g.tonic': 'key', 'g.scale': 'scale', 'g.bpb': 'bpb', 'g.style': 'prog', 'g.changes': 'changes', 'g.bars': 'bars', 'g.variation': 'nth', 'g.mutation': 'mutation', 'g.keychord': 'keychord',
    'g.tuning': 'tuning', 'g.tunamt': 'tuning', 'g.anchor': 'nth', 'g.diapason': 'fork', 'g.mts': 'link',
    'g.echoret': 'level', 'g.revret': 'level', 'g.spaceret': 'level', 'g.echo2rev': 'send', 'g.echo2space': 'send',
    // pattern
    div: 'division', oct: 'oct', vel: 'vel', gate: 'gate', swing: 'swing', human: 'human', prob: 'prob', seed: 'seed', lock: 'lock', follow: 'follow',
    steps: 'steps', pulses: 'pulses', rotate: 'rotate', repeats: 'repeats', rtime: 'rtime', pace: 'bounce', voicing: 'voicing', style: 'order', range: 'range', pitch: 'pitch', harm: 'stack',
    phrase: 'phrase', phamt: 'phamt', phlen: 'phlen', melody: 'melody', accent: 'accent',
    gfig: 'gfig', gproc: 'gproc', greps: 'greps', gcross: 'gcross', ginv: 'ginv', gacc: 'gacc',
    fost: 'fost', fmel: 'fmel', fbass: 'fbass', fswell: 'fswell', fswdep: 'fswdep', frub: 'frub', fbreath: 'fbreath', fdens: 'dens', fped: 'ring',
    bsrc: 'bsrc', bstyle: 'bstyle', brhy: 'brhy', bdens: 'dens', bglide: 'glide',
    // mixer
    'mix.level': 'level', 'mix.pan': 'pan', 'mix.echo': 'send', 'mix.reverb': 'send', 'mix.space': 'send', 'mix.bodymix': 'mix', 'mix.bodysize': 'body', 'mix.transp': 'pitch', 'mix.chan': 'nth', 'mix.lo': 'lowlimit', 'mix.hi': 'highlimit', 'mix.engine': 'engine',
  };
  // [pattern on the last part of the id, drawing, sentence]
  const FAMILY = [
    [/^m_.*(length)$/, 'release', 'How long the notes last'],
    [/^m_(space|distance)$/, 'distance', 'From close to the ear to far away in the room'],
    [/^m_(motion|expr|vibrato)$/, 'vibrato', 'How much the sound moves while it lasts'],
    [/^m_(age|wear)$/, 'wear', 'From a well-kept instrument to a worn one'],
    [/^m_(strike|touch|hard|attack)$/, 'hard', 'From a soft gesture to a hard one'],
    [/^m_(ring|decay)$/, 'decay', 'How long the instrument keeps ringing'],
    [/^m_(tone|colour|contour|bright)$/, 'tilt', 'From dark to bright'],
    [/^m_(breath|air|wind)$/, 'air', 'How much breath is in the sound'],
    [/^m_(resonance|body)$/, 'sympathy', 'How much the rest of the instrument sings along'],
    [/^m_(pressure|rub|effort|bark)$/, 'force', 'How hard the gesture presses'],
    [/^m_(thick|choir|drawbars)$/, 'detune', 'From one voice to many'],
    [/^m_shimmer$/, 'shimmer', 'How much the high partials bloom'],
    [/^m_/, 'macro', 'One gesture that moves several details of the sound together'],
    [/^(attack|fattack|rubattack|onset)$/, 'attack', 'How fast the note rises'],
    [/^(decay|fdecay|perc.?decay|rvdecay)$/, 'decay', 'How long the note takes to fade'],
    [/^(sustain|fsustain)$/, 'sustain', 'The level held while the key is down'],
    [/^(release|frelease|damper|relnoise)$/, 'release', 'What remains after the key is released'],
    [/^(cutoff|highcut)$/, 'lowpass', 'Removes what is above this frequency'],
    [/^(lowcut|hpf)$/, 'highpass', 'Removes what is below this frequency'],
    [/^(res|otfocus|ring)$/, 'reso', 'A peak at the edge of the filter'],
    [/^(bright|brightness|tone|treble|bass|edge|coil|voicing|color|rvlow|fx\.rev\.color)$/, 'tilt', 'The balance between dark and bright'],
    [/^(stiffness|inharm|stretch|aspect|air)$/, 'partials', 'Spreads the partials: from harmonic to bell-like'],
    [/^(hfdamp|damping|rvdamp)$/, 'damp', 'How fast the high partials fade'],
    [/^(drive|saturation|grip|nonlin|bias|warmth|coloramt|chaleur)$/, 'drive', 'Bends the wave: warmth, then grain'],
    [/^(pw|pwm)$/, 'pw', 'The shape of the pulse wave'],
    [/^(noise|hiss|breath|mechanics|mech|pedalnoise|click|buzz|leakage|chiff|dust)$/, 'noise', 'The noises of the machine and of the hand'],
    [/^(vowel|size|nasal|hum|formant)$/, 'formant', 'The opening of the mouth'],
    [/^(vib.?depth|vibrato|chdepth|bendin|scoop|depth)$/, 'vibrato', 'How wide the movement is'],
    [/^(vibrate|vibrate|tremrate|lforate|chrate|colorrate|motorspeed|rate|flutter|beat|beating)$/, 'rate', 'How fast it moves'],
    [/^(vibdelay|vibonset|lfodelay)$/, 'onset', 'When the vibrato arrives'],
    [/^(tremolo|motor|roll|perc.?vol)$/, 'tremolo', 'A regular pulse in the level'],
    [/^(detune|unison|spread|loose|ensemble|scanner)$/, 'detune', 'How far the voices drift from each other'],
    [/^(wear|life|wander|drift|vdrift|wow|vibirreg|degrade)$/, 'wear', 'Small differences from one note to the next'],
    [/^(hardness|exciter|dynamics|velamp|velcut|touch|accent|perc)$/, 'hard', 'How sharp the contact is'],
    [/^(position|strike|preppos|pluck|pickup|embouchure|phase)$/, 'place', 'Where the instrument is touched'],
    [/^(pressure|force|effort|overblow|glue)$/, 'force', 'How hard it presses'],
    [/^(bowspeed|rubspeed|speed|stroke|inertia)$/, 'speed', 'How fast the gesture travels'],
    [/^(glide|portamento)$/, 'glide', 'Slides from one note to the next'],
    [/^(legato|trigger|smooth)$/, 'legato', 'Joins the notes together'],
    [/^(sympathy|halo|soundboard|resonator|phantom|bloom|palmering)$/, 'sympathy', 'Other strings that answer the note'],
    [/^(body|bodysize|lid)$/, 'body', 'The wooden body around the strings'],
    [/^(distance|proximity)$/, 'distance', 'How far the microphones are'],
    [/^(width|seating|rvwidth)$/, 'width', 'How wide it spreads between the speakers'],
    [/^(level|volume|ceiling|saw|pulse|tri|sub|vco2|bell|bar|principal|palme|metal|gong|violin|viola|cello|horn|m_ens|r\d+[a-c]?)$/, 'level', 'How loud it is'],
    [/^db\d+$/, 'drawbar', 'One drawbar of the organ'],
    [/^(voices|players|singers|modes|octave|interval)$/, 'count', 'How many'],
    [/^(rvsize|fx\.space\.size|size)$/, 'room', 'The size of the room'],
    [/^(rvmix|chmix|mix|blend|prepamount|moderator|envamt|keytrack|mode2p|pedal|unacorda|overdub)$/, 'mix', 'How much of it is heard'],
    [/^(predelay|rvpredelay)$/, 'predelay', 'The silence before the room answers'],
    [/^time$/, 'taps', 'The time between two echoes'],
    [/^(feedback|erase)$/, 'feedback', 'How many times the echo comes back'],
    [/^shimmer$/, 'shimmer', 'The reverberation climbs an octave at each pass'],
    [/^(mod|rvmod|diffusion)$/, 'wear', 'How much the reverberation moves'],
    [/^(freeze)$/, 'freeze', 'Holds the sound still, for ever'],
    [/^(reverse)$/, 'reverse', 'Plays the tape backwards'],
    [/^(loop|looplen)$/, 'loop', 'The tape goes round in a loop'],
    [/^(motor|varispeed)$/, 'tape', 'The speed of the tape: pitch and time together'],
  ];
  const BYID = {
    'fx.rev.time': ['tail', 'How long the reverberation lasts'], 'fx.space.decay': ['tail', 'How long the room rings'], 'fx.space.size': ['room', 'The size of the room'],
    'fx.space.ir': ['choice', 'A real place, recorded'], 'fx.rev.color': ['tilt', 'The reverberation, from dark to bright'], 'fx.echo.motor': ['tape', 'The tape motor: off, the tape slows down and stops'],
    'fx.echo.division': ['division17', 'The echo follows the tempo'], 'fx.echo.heads': ['heads', 'The three play heads: three echoes at different distances'], 'fx.echo.sync': ['onoff', 'The echo follows the tempo'],
    'fx.master.glue': ['glue', 'Brings loud and soft closer together'], 'fx.space.air': ['tilt', 'The highest frequencies of the room'], 'vfx.rvsize': ['room', 'The size of the room'], 'vfx.rvdecay': ['tail', 'How long this sound rings in its own room'],
    'vfx.rvlow': ['tilt', 'How long the low notes ring in the room'], 'vfx.reverb': ['choice', 'The room built into this sound'], 'vfx.chorus': ['choice', 'The kind of chorus'], 'vfx.color': ['choice', 'A second character added to the sound'],
    'vfx.coloramt': ['drive', 'How much of that character is added'], 'strings.ring': ['release', 'Lets the string ring after the note'], 'voices.ring': ['reso', 'The bright ring of a trained voice'], 'voices.size': ['formant', 'The size of the singer'],
    'winds.air': ['noise', 'Air that escapes without becoming sound'], 'voices.breath': ['noise', 'Air that escapes without becoming sound'], 'voices.onset': ['choice', 'How each sung note begins'],
    'fx.echo.bass': ['lowshelf', 'The low end of the echo'], 'fx.echo.treble': ['highshelf', 'The high end of the echo'], 'fx.echo.erase': ['feedback', 'What the erase head leaves of the old sound at each turn'],
    'piano.moderator': ['mix', 'A strip of felt between the hammers and the strings'], 'piano.unacorda': ['mix', 'The soft pedal: the hammer leaves one string free'], 'piano.pedal': ['mix', 'How far the pedal lifts the dampers'], 'piano.prepamount': ['mix', 'How much the objects touch the strings'],
    'lames.blend': ['mix', 'From the first instrument to the second'], 'lames.pedal': ['mix', 'How far the pedal lifts the damper'], 'analog.envamt': ['mix', 'How far the envelope opens the filter'], 'analog.keytrack': ['mix', 'High notes open the filter further'], 'analog.mode2p': ['mix', 'From a steep filter to a gentle one'], 'fx.echo.overdub': ['mix', 'What is added at each turn of the loop'],
    'winds.breath': ['force', 'How hard the player blows'], 'winds.tongue': ['hard', 'The stroke of the tongue at the start of the note'], 'winds.holes': ['place', 'How much the open finger holes colour the note'],
    'winds.wind': ['tremolo', 'The bellows: an even or an unsteady wind'], 'voices.overtone': ['reso', 'A whistle above the voice: overtone singing'], 'voices.otmotion': ['vibrato', 'How much that whistle wanders over the harmonics'],
    'voices.otfollow': ['onoff', 'The whistle follows the melody'], 'strings.rosin': ['drive', 'How much the bow grips the string'], 'lames.shape': ['partials', 'How the bar is carved: it moves the partials'],
    'lames.resotune': ['detune', 'The tubes in tune with the bars, or slightly off'], 'electric.speaker': ['tilt', 'The loudspeaker of the instrument'], 'analog.lfocut': ['lowpass', 'How much the LFO moves the filter'],
    'analog.sync': ['onoff', 'The second oscillator restarts with the first'], 'piano.autopedal': ['onoff', 'The pedal follows the chords'],
    'electric.m_bell': ['partials', 'More of the bell in the attack'], 'electric.m_speakers': ['tremolo', 'The turning speakers, the resonant ones'], 'lames.m_char': ['partials', 'From pure to strange'],
    'analog.pulse': ['level', 'How loud the pulse wave is'], 'electric.perc': ['onoff', 'A short percussion on each note'], 'electric.scanner': ['choice', 'The vibrato and chorus of the organ'],
  };

  // ---- one sentence each: harmony and pattern
  const HELP = {
    'g.tonic': 'The note everything comes home to', 'g.scale': 'The notes every track is allowed to use', 'g.bpb': 'How many beats in a bar',
    'g.style': 'The chords change in the manner of these composers · Free writes its own', 'g.changes': 'How many chords before the progression starts again',
    'g.bars': 'How long each chord stays', 'g.variation': 'Eight other progressions in the same manner', 'g.mutation': 'The chance that a chord is replaced by a cousin, each time round',
    'g.keychord': 'Chords held on a keyboard replace the progression', 'g.tuning': 'Where each note of the scale really sits', 'g.tunamt': 'From equal steps to the full tuning', 'g.anchor': 'The note the tuning is built from',
    'g.diapason': 'The pitch of A', 'g.mts': 'Shares the tuning with other instruments', 'g.echoret': 'How loud the tape echo is', 'g.revret': 'How loud the reverberation is', 'g.spaceret': 'How loud the room is',
    'g.echo2rev': 'Echoes that go on into the reverberation', 'g.echo2space': 'Echoes that go on into the room',
    algo: 'How this track makes its notes', div: 'The length of one step', oct: 'How low or high the track plays', vel: 'How strong the notes are', gate: 'How long each note is held · over 1 they overlap',
    swing: 'Every second step comes late', human: 'Small imperfections in time and strength', prob: 'The chance that each note is played', seed: 'Another throw of the dice: other random notes', lock: 'ON: the same random choices come back with each phrase · OFF: always new',
    follow: 'Follows the chords, or stays on the scale', steps: 'The length of the loop', pulses: 'How many notes, spread as evenly as possible over the steps', rotate: 'Where in the loop the pattern begins',
    repeats: 'Each note bounces again this many times', rtime: 'The time between two bounces', pace: 'The bounces come closer, like a falling ball, or further apart', voicing: 'How many notes at once',
    style: 'In what order the notes of the chord are played', range: 'Over how many octaves they spread', pitch: 'Moves the pattern up or down the scale', harm: 'The intervals stacked above each note',
    phrase: 'The shape the melody draws', phamt: 'How far that shape climbs', phlen: 'How many loops the shape takes', melody: 'Lets the line wander by small steps', accent: 'How many notes are stressed',
    gfig: 'The small figure that repeats', gproc: 'How the figure grows and shrinks, note by note', greps: 'How many times each stage is repeated', gcross: 'A second voice in another rhythm', ginv: 'Which note of the chord is at the bottom', gacc: 'Stresses the first note of each figure',
    fost: 'The small movement that never stops', fmel: 'How often a melody sings above', fbass: 'Long low notes under the chords', fswell: 'The time of one slow wave of loudness', fswdep: 'How deep that wave is', frub: 'Slows down at the end of the phrase',
    fbreath: 'Silences at the end of the phrase', fdens: 'How many notes of the ostinato are played', fped: 'How long the notes ring into each other', bsrc: 'The track the bass listens to', bstyle: 'What the bass does with the chord',
    brhy: 'Its own rhythm, the rhythm of its source, or one note per chord', bdens: 'How many notes it plays', bglide: 'Each note slides into the next',
    'mix.engine': 'The instrument that plays this track', 'mix.level': 'How loud the track is', 'mix.pan': 'Left or right', 'mix.echo': 'Sent to the tape echo', 'mix.reverb': 'Sent to the reverberation', 'mix.space': 'Sent to the real room',
    'mix.body': 'A wooden body the sound goes through', 'mix.bodymix': 'How much of the body is heard', 'mix.bodysize': 'A smaller or a larger body', 'mix.dest': 'Plays its own sound, a MIDI instrument, or both', 'mix.chan': 'The MIDI channel of the track', 'mix.transp': 'Moves the MIDI notes up or down',
    'mix.lo': 'No MIDI note below this one', 'mix.hi': 'No MIDI note above this one', 'g.midipitch': 'How the exact pitches travel over MIDI', 'g.bendrange': 'The bend range set on the receiver', 'g.midiclock': 'Sends the tempo to other machines', 'g.tempo': 'Beats per minute', 'g.quality': 'Finer sound, more work for the computer',
  };

  const CHOICES = { articulation: 'How the string is played', mode: 'How the instrument is played', style: 'The manner of singing', humtype: 'The closed sound of the mouth', prep: 'What is placed on the strings', modelb: 'A second instrument, blended with the first',
    blendmode: 'How the two instruments are joined', exciter: 'What strikes the bar', beater: 'What strikes it', excite: 'Struck, or rubbed', motor: 'The turning discs of the vibraphone', profile: 'How the bell is tuned', tuning: 'How the reeds and tines are tuned',
    percharm: 'Which harmonic the percussion plays', percdecay: 'How fast the percussion fades', percvol: 'How loud the percussion is', wave: 'The waveform of the ondes', hands: 'How many voices', play: 'With the ribbon or with the keys', palmetuning: 'How the strings of the Palme speaker are tuned',
    filter: 'The kind of filter', range: 'The octave of the oscillators', wave2: 'The waveform of the second oscillator', lfowave: 'The shape of the movement', glidemode: 'When the notes slide', trigger: 'When the envelope starts again', looplen: 'How long the loop of tape is' };
  const last = (id) => id.slice(id.lastIndexOf('.') + 1);
  const cache = new Map();
  function find(id, d) {
    const key = id;
    if (cache.has(key)) return cache.get(key);
    let r = null;
    if (EXACT[id]) r = [EXACT[id], HELP[id] || ''];
    else if (id === 'algo') r = ['pattern', HELP.algo];
    else if (BYID[id]) r = BYID[id];
    else if (/^lfo\d\.shape$/.test(id)) r = ['wave', 'The shape of the movement'];
    else if (/^lfo\d\.div$/.test(id)) r = ['choice', 'The time of one turn, in bars and beats'];
    else if (/^lfo\d\.sync$/.test(id)) r = ['onoff', 'Follows the tempo'];
    else if (/^lfo\d\.smooth$/.test(id)) r = ['slew', 'Rounds off the corners of the movement'];
    else if (/^lfo\d\.phase$/.test(id)) r = ['phase', 'Where the movement starts'];
    else if (d.type === 2) r = last(id) === 'model' ? ['model', 'The instrument that is modelled'] : ['choice', HELP[id] || CHOICES[last(id)] || 'Choose one'];
    else {
      const f = FAMILY.find(([re]) => re.test(last(id)));
      r = f ? [f[1], f[2]] : d.type === 3 ? ['onoff', ''] : [d.type === 1 && d.max - d.min <= 24 && d.min >= 0 ? 'count' : 'amount', ''];
      if (d.type === 3 && !['glide', 'legato', 'freeze', 'reverse', 'loop', 'tape', 'lock'].includes(r[0])) r = ['onoff', r[1]];
    }
    if (HELP[id]) r = [r[0], HELP[id]];
    cache.set(key, r);
    return r;
  }
  D.division17 = D.choice;
  // shelves, limits, and the LFO's own
  D.lowshelf = (c) => { const m = c.h / 2, y = m - (c.n - 0.5) * (c.h - 5); c.alpha(0.5, () => c.seg(0, m, c.w, m)); c.fn((u) => m + (y - m) / (1 + Math.exp((u - 0.35) * 16)), c.hot, c.lw * 1.5); };
  D.highshelf = (c) => { const m = c.h / 2, y = m - (c.n - 0.5) * (c.h - 5); c.alpha(0.5, () => c.seg(0, m, c.w, m)); c.fn((u) => m + (y - m) / (1 + Math.exp((0.65 - u) * 16)), c.hot, c.lw * 1.5); };
  const keys = (c, on) => { const N = 22, s = c.w / N; for (let k = 0; k < N; k++) { const o = on((k + 0.5) / N); c.alpha(o ? 1 : 0.3, () => (o ? c.box(k * s + 0.4, 3, s - 0.9, c.h - 6, c.hot) : c.seg(k * s + s / 2, 4, k * s + s / 2, c.h - 4))); } };
  D.lowlimit = (c) => keys(c, (u) => u >= c.n);
  D.highlimit = (c) => keys(c, (u) => u <= c.n);
  D.slew = (c) => { const k = 40 - 37 * Math.sqrt(c.n); c.alpha(0.4, () => c.line([[0, c.h - 3], [c.w * 0.25, c.h - 3], [c.w * 0.25, 3], [c.w * 0.62, 3], [c.w * 0.62, c.h - 3], [c.w, c.h - 3]])); let y = 1, X = 0, pts = []; for (let q = 0; q <= 60; q++) { const u = q / 60, t = u >= 0.25 && u < 0.62 ? 0 : 1; y += (t - y) * Math.min(1, k * (u - X)); X = u; pts.push([u * c.w, 3 + y * (c.h - 6)]); } c.line(pts, c.hot, c.lw * 1.5); };
  D.phase = (c) => { const p = c.n * TAU; c.fn((u) => c.h / 2 - Math.sin(u * TAU * 1.5 + p) * (c.h / 2 - 3), c.ink, c.lw * 1.2); c.dot(2, c.h / 2 - Math.sin(p) * (c.h / 2 - 3), 2.6 * c.lw, c.hot); };
  // the eight engines: what vibrates
  D.engine = (c) => { const w = c.w, h = c.h, m = w / 2, S = Math.min(w, h * 2.2), x0 = m - S / 2, X = (u) => x0 + u * S;
    switch (c.v) {
      case 0: for (let k = 0; k < 5; k++) c.frame(X(0.06 + k * 0.176), 1.5, S * 0.176, h - 3); [0, 1, 3].forEach((k) => c.box(X(0.06 + (k + 0.72) * 0.176), 1.5, S * 0.1, h * 0.52, c.hot)); break;
      case 1: for (let k = 0; k < 4; k++) c.seg(X(0.1), h * (0.2 + 0.2 * k), X(0.9), h * (0.2 + 0.2 * k), c.ink, c.lw * 0.8); c.seg(X(0.36), h - 0.5, X(0.7), 0.5, c.hot, c.lw * 1.7); break;
      case 2: c.frame(X(0.04), h * 0.3, S * 0.92, h * 0.42); for (let k = 0; k < 4; k++) c.dot(X(0.42 + k * 0.14), h * 0.51, 1.2 * c.lw, c.hot); c.box(X(0.17), h * 0.4, S * 0.09, h * 0.22, c.hot); break;
      case 3: c.g.strokeStyle = c.hot; c.g.lineWidth = c.lw * 1.3; c.g.beginPath(); c.g.ellipse(m, h / 2, S * 0.3, h * 0.42, 0, 0, TAU); c.g.stroke(); c.g.beginPath(); c.g.ellipse(m, h / 2, S * 0.15, h * 0.2, 0, 0, TAU); c.g.stroke(); break;
      case 4: for (let k = 0; k < 6; k++) { const L = h * (0.92 - k * 0.12); c.box(X(0.08 + k * 0.145), h / 2 - L / 2, S * 0.105, L, k === 3 ? c.hot : c.ink); } break;
      case 5: c.g.strokeStyle = c.hot; c.g.lineWidth = c.lw * 1.4; c.g.beginPath(); c.g.ellipse(m, h * 0.3, S * 0.36, h * 0.17, 0, 0, TAU); c.g.stroke(); c.g.strokeStyle = c.ink; c.g.lineWidth = c.lw; c.g.beginPath(); c.g.ellipse(m, h * 0.3, S * 0.36, h * 0.64, 0, 0, Math.PI); c.g.stroke(); break;
      case 6: c.line([[X(0.14), h * 0.72], [X(0.42), h * 0.72], [X(0.56), h * 0.28], [X(0.92), h * 0.28]]); c.line([[X(0.5), h - 1], [X(0.4), h * 0.5], [X(0.56), h * 0.55], [X(0.46), 0.5]], c.hot, c.lw * 1.4); break;
      default: c.line([[X(0.06), h - 2], [X(0.35), 2], [X(0.35), h - 2], [X(0.64), 2], [X(0.64), h - 2], [X(0.93), 2], [X(0.93), h - 2]], c.hot, c.lw * 1.3);
    } };
  D.model = (c) => D.engine({ ...c, v: c.ctx.eng >= 0 ? c.ctx.eng : 0 });
  // the seven pages
  D['page-harmony'] = (c) => [0, 1, 2].forEach((k) => [0, 1, 2].forEach((r) => c.box(k * c.w / 3 + 1, c.h - 4 - r * 5 - [0, 3, 1][k], c.w / 3 - 2.5, 2.2, r ? c.ink : c.hot)));
  D['page-sequence'] = (c) => { for (let k = 0; k < 6; k++) { const on = [1, 0, 1, 1, 0, 1][k], x = k * c.w / 6 + 0.6, y = c.h * [0.62, 0, 0.34, 0.1, 0, 0.62][k]; if (on) c.box(x, y + 1, c.w / 6 - 1.2, 3.4, c.hot); c.seg(x, c.h - 1, x + c.w / 6 - 1.6, c.h - 1, c.ink, 1); } };
  D['page-midi'] = (c) => { const r = c.h / 2 - 0.5, m = c.w / 2; c.g.strokeStyle = c.ink; c.g.lineWidth = c.lw * 1.1; c.g.beginPath(); c.g.arc(m, c.h / 2, r, 0, TAU); c.g.stroke(); for (let k = 0; k < 5; k++) { const a = Math.PI + k * Math.PI / 4; c.dot(m + r * 0.6 * Math.cos(a), c.h / 2 + 1 - r * 0.6 * Math.sin(-a) * -1, 1.1, c.hot); } };
  D['page-voix'] = (c) => { c.fn((u) => c.h / 2 - Math.sin(u * TAU * 2) * Math.sin(Math.PI * u) * (c.h / 2 - 1), c.hot, c.lw * 1.4); };
  D['page-mix'] = (c) => [0.3, 0.65, 0.45, 0.8].forEach((v, k) => { const x = (k + 0.5) * c.w / 4; c.seg(x, 1, x, c.h - 1); c.box(x - 2.4, c.h * v - 1.4, 4.8, 2.8, c.hot); });
  D['page-effets'] = (c) => { for (let k = 0; k < 5; k++) c.alpha(1 - k * 0.17, () => c.seg(3 + k * c.w / 5, c.h / 2 - (c.h / 2 - 1) * Math.pow(0.72, k), 3 + k * c.w / 5, c.h / 2 + (c.h / 2 - 1) * Math.pow(0.72, k), k ? c.hot : c.ink, c.lw * 1.7)); };
  D['page-modulation'] = (c) => { c.fn((u) => c.h / 2 - Math.sin(u * TAU) * (c.h / 2 - 2), c.hot, c.lw * 1.4); c.dot(c.w * 0.25, 2.2, 2, '#fff'); };
  D.pattern = (c) => {  // the four ways of making notes
    const w = c.w, h = c.h;
    if (c.v === 0) { const H = hits(8, 3, 0), r = h / 2 - 2; H.forEach((on, k) => { const a = k / 8 * TAU - Math.PI / 2; c.dot(w / 2 + r * Math.cos(a) * 1.0, h / 2 + r * Math.sin(a), (on ? 2.2 : 1) * c.lw, on ? c.hot : c.ink); }); }
    else if (c.v === 1) [1, 2, 3, 4, 3, 2, 1].forEach((s, k) => c.box(w * 0.18 + k * w * 0.093, h - 1 - s * (h - 2) / 4, w * 0.07, s * (h - 2) / 4, c.hot));
    else if (c.v === 2) { for (let k = 0; k < 10; k++) c.dot(w * (0.12 + 0.084 * k), h * (k % 2 ? 0.85 : 0.65), 1.4 * c.lw, c.ink); c.fn((u) => h * 0.45 - Math.sin(Math.PI * u) * h * 0.38, c.hot, c.lw * 1.4, w * 0.12, w * 0.88); }
    else { c.box(w * 0.15, h - 4, w * 0.7, 2.6 * c.lw, c.hot); [0.2, 0.42, 0.6, 0.78].forEach((x, k) => { c.dot(w * x, [5, 3, 7, 4][k], 1.6 * c.lw); c.alpha(0.5, () => c.seg(w * x, 9, w * x, h - 6)); }); }
  };

  window.PNB_GLYPH = {
    kindOf: (id, d) => find(id, d)[0],
    help: (id, d) => find(id, d)[1],
    has: (kind) => !!D[kind],
    moving: (kind) => !['amount', 'nth', 'choice', 'onoff', 'engine', 'lowlimit', 'highlimit', 'slew', 'phase', 'lowshelf', 'highshelf'].includes(kind),
    draw(g, kind, o) { g.lineCap = 'round'; g.lineJoin = 'round'; (D[kind] || D.amount)(pen(g, o)); },
    hits, contour, FIGURES, DIV, OSTINATI, BASS,
  };
})();

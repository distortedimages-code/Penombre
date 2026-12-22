// Pénombre — interface « Instrument » (navigateur et plugin, même code).
// Navigateur : le moteur WebAssembly tourne dans un AudioWorklet (worklet.js).
// Plugin : la page est affichée par juce::WebBrowserComponent ; voir docs/UI_BRIDGE.md.
'use strict';
(() => {
  const $ = (s) => document.querySelector(s);
  const el = (tag, cls, txt) => { const e = document.createElement(tag); if (cls) e.className = cls; if (txt != null) e.textContent = txt; return e; };
  const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
  const range = (a, n) => Array.from({ length: Math.max(0, n) }, (_, k) => a + k);
  const dec = new TextDecoder();
  // write to the DOM only when something changed: on phones every write costs a repaint
  const setText = (e, t) => { if (e.__t !== t) { e.__t = t; e.textContent = t; } };
  const setCls = (e, c) => { if (e.className !== c) e.className = c; };
  const parseMaybe = (m) => (m.json != null ? JSON.parse(m.json) : m.bytes ? JSON.parse(dec.decode(m.bytes)) : null);

  const LFOC = ['#3fd6b4', '#a879ff', '#f2c94c', '#4f8dff'];
  const SEQ = { Algo: 0, Mute: 1, Follow: 2, Division: 3, Octave: 4, Velocity: 5, Gate: 6, Swing: 7, Human: 8, Prob: 9, Seed: 10, Lock: 11, Steps: 12, Pulses: 13, BSource: 43 };
  const ALGO_RANGES = [[12, 28], [28, 34], [34, 43], [43, 48]];
  const MIX = { Engine: 0, Level: 1, Pan: 2, Echo: 3, Reverb: 4, Space: 5, Body: 6, BodyMix: 7, BodySize: 8 };
  const G = { Tempo: 0, Play: 1, Tonic: 2, Scale: 3, Bpb: 4, Style: 5, Changes: 6, Bars: 7, Variation: 8, Mutation: 9, KeyChord: 10, Quality: 11, EchoRet: 12, RevRet: 13, Echo2Rev: 14, SpaceRet: 15, Echo2Space: 16 };
  const PAGES = [['sequence', 'SEQ'], ['voix', 'VOICE'], ['mix', 'MIX'], ['midi', 'MIDI'], ['effets', 'FX'], ['modulation', 'MOD']];
  // scale intervals, in the engine's ScaleId order (Majeur, Mineur, Dorien, ...)
  const SCALES = [[0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10], [0, 2, 3, 5, 7, 9, 10], [0, 1, 3, 5, 7, 8, 10], [0, 2, 4, 6, 7, 9, 11],
    [0, 2, 4, 5, 7, 9, 10], [0, 2, 3, 5, 7, 8, 11], [0, 2, 3, 5, 7, 9, 11], [0, 2, 4, 7, 9], [0, 3, 5, 7, 10]];
  const FR = { scope: 64, notes: 320, nNotes: 48 };
  const isPlugin = !!(window.__JUCE__ && window.__JUCE__.backend);

  const S = {
    L: null, P: [], norm: [], ids: new Map(), track: 1, page: 'voix',
    bank: { sequence: 1, voix: 0, mix: 0, midi: 0, effets: 0, modulation: 0 }, banks: [], detail: false,
    vuDb: -90, ledOn: [], clearUndo: null,
    bow: { active: false, x: 0, y: 0.4, t: 0, speed: 0, pos: 0.4, pressure: 0.5, trail: [], sent: 0 }, bowOct: 0,
    lfo: 0, armed: false, mods: [new Map(), new Map(), new Map(), new Map()], modNorm: new Map(), watch: [],
    frame: null, chords: [], touch: null, octave: 4, held: new Map(), scene: 'Penumbra',
    presets: [null, null, null, null, null, null],  // per track: { e: engine id, p: preset name } (docs/UI_BRIDGE.md)
    wf: [], wfGain: 8, lfoHist: [[], [], [], []], speedHist: [], reel: [0, 0], drawPending: false, body: null,
  };
  let post = () => {};
  if (/[?&]debug/.test(location.search)) window.__pnb = S;

  // ======================================================================= parameters
  const toPlain = (i, n) => {
    const d = S.P[i]; n = clamp(n, 0, 1);
    if (d.type === 3) return n >= 0.5 ? 1 : 0;
    const v = d.skew !== 1 && n > 0 ? d.min + (d.max - d.min) * Math.pow(n, 1 / d.skew) : d.min + (d.max - d.min) * n;
    return d.type === 0 ? v : Math.round(v);
  };
  const toNorm = (i, v) => {
    const d = S.P[i]; if (d.max <= d.min) return 0;
    const n = clamp((v - d.min) / (d.max - d.min), 0, 1);
    return d.skew !== 1 && n > 0 ? Math.pow(n, d.skew) : n;
  };
  const plain = (i) => toPlain(i, S.norm[i]);
  const gi = (g) => S.L.global + g;
  const si = (t, k) => S.L.tracks[t].seq + k;
  const mi = (t, k) => S.L.tracks[t].mix + k;
  const pid = (id) => (S.ids.has(id) ? S.ids.get(id) : -1);
  const choiceName = (i) => { const d = S.P[i]; return d.choices ? d.choices[plain(i)] || '' : ''; };
  const choiceEn = (i) => tr(choiceName(i));
  const pname = (i) => up(tr(S.P[i].name));
  const EN = window.PNB_EN || {};
  const tr = (s) => (EN[s] != null ? EN[s] : s);
  const up = (s) => String(s).toLocaleUpperCase('en-US');

  function fmtVal(i, v) {
    const d = S.P[i];
    if (d.type === 2) return tr(d.choices[Math.round(v)] || String(v));
    if (d.type === 3) return v > 0.5 ? 'ON' : 'OFF';
    if (d.section === 'Macros') { const r = Math.round(v); return (r > 0 ? '+' : r < 0 ? '−' : '') + Math.abs(r) + ' %'; }
    let u = d.unit || '', x = v;
    if (d.type === 0 && !u && d.min >= 0 && d.max === 1) { x = v * 100; u = '%'; }
    if (u === 'Hz' && Math.abs(x) >= 1000) { x /= 1000; u = 'kHz'; }
    if (u === 'ms' && Math.abs(x) >= 1000) { x /= 1000; u = 's'; }
    let s = d.type === 1 || (u === '%' && Math.abs(x) >= 10) ? String(Math.round(x)) : Math.abs(x) >= 100 ? x.toFixed(0) : Math.abs(x) >= 10 ? x.toFixed(1) : x.toFixed(2);
    s = s.replace('-', '−');
    return u ? s + ' ' + u : s;
  }

  function setNorm(i, n, send = true) {
    n = clamp(n, 0, 1);
    if (S.norm[i] === n) return;
    const before = plain(i);
    // switching a track's engine here starts from that engine's first preset (a raw engine is rarely beautiful)
    const et = send && S.L ? S.L.tracks.findIndex((tk) => tk.mix + MIX.Engine === i) : -1;
    if (et >= 0 && toPlain(i, n) !== before && presetsOf(toPlain(i, n)).length) {
      applyPreset(et, toPlain(i, n), firstPreset(toPlain(i, n)), { keepLayer: true });  // e.g. the Engine encoder: stay on its page
      return;
    }
    S.norm[i] = n;
    if (send) post({ type: 'param', i, v: n });
    changed(i, before !== plain(i));
    saveSoon();
  }
  const setPlain = (i, v) => setNorm(i, toNorm(i, v));

  function changed(i, plainChanged) {
    const t = S.track;
    if (plainChanged && (i === si(t, SEQ.Algo) || i === mi(t, MIX.Engine))) { buildPage(); }
    else { updateEncoders(); updateSteps(); updateBodyStatic(); updatePath(); }
    updateTop(); updateTracks();
  }

  function setMod(lfo, i, amt) {
    if (i < 0 || !S.P[i] || !S.P[i].mod) return;
    amt = clamp(amt, -1, 1);
    const m = S.mods[lfo];
    if (!m.has(i) && m.size >= 12 && Math.abs(amt) >= 0.005) { flash('LFO ' + (lfo + 1) + ': 12 DESTINATIONS MAX'); return; }
    if (Math.abs(amt) < 0.005) { m.delete(i); amt = 0; } else m.set(i, amt);
    post({ type: 'mod', lfo, i, amt });
    sendWatch(); updateEncoders(); updateBodyStatic(); saveSoon();
  }
  function sendWatch() {
    const set = new Set(); S.mods.forEach((m) => m.forEach((_, i) => set.add(i)));
    if (S.L && S.L.macros) { const [f, n] = engineRange(S.track); S.L.macros.forEach(([m, tg]) => { if (m >= f && m < f + n) set.add(tg); }); }
    S.watch = [...set]; post({ type: 'watch', list: S.watch });
  }

  // ======================================================================= persistence (navigateur seulement)
  let saveTimer = 0;
  function saveSoon() { if (isPlugin) return; clearTimeout(saveTimer); saveTimer = setTimeout(save, 400); }
  function save() {
    try {
      const st = { v: {}, m: [], scene: S.scene, presets: S.presets };
      S.P.forEach((d, i) => { if (d.id !== 'g.play' && Math.abs(S.norm[i] - toNorm(i, d.def)) > 1e-6) st.v[d.id] = S.norm[i]; });
      S.mods.forEach((m, k) => m.forEach((a, i) => st.m.push([k, S.P[i].id, a])));
      localStorage.setItem('penombre-state-v3', JSON.stringify(st));
    } catch (e) { /* stockage indisponible */ }
  }
  function load() {
    try {
      const st = JSON.parse(localStorage.getItem('penombre-state-v3') || 'null');
      if (!st) return false;
      const list = [];
      for (const [id, n] of Object.entries(st.v)) { const i = pid(id); if (i >= 0) { S.norm[i] = n; list.push([i, n]); } }
      post({ type: 'params', list });
      for (const [k, id, a] of st.m) { const i = pid(id); if (i >= 0) { S.mods[k].set(i, a); post({ type: 'mod', lfo: k, i, amt: a }); } }
      if (st.scene) S.scene = st.scene;
      if (Array.isArray(st.presets) && st.presets.length === 6) S.presets = st.presets;
      sendWatch(); return true;
    } catch (e) { return false; }
  }

  // ======================================================================= banks (8 encodeurs par banque)
  function packBanks(indices, sectionOf) {
    const groups = [];
    for (const i of indices) {
      const s = tr(sectionOf ? sectionOf(i) : S.P[i].section);
      if (!groups.length || groups[groups.length - 1].s !== s) groups.push({ s, items: [] });
      groups[groups.length - 1].items.push(i);
    }
    const banks = [];
    for (const g of groups) {
      if (g.items.length > 8) {
        for (let k = 0; k < g.items.length; k += 8) banks.push({ name: g.s + ' ' + (k / 8 + 1), items: g.items.slice(k, k + 8), full: true });
        continue;
      }
      const last = banks[banks.length - 1];
      if (last && !last.full && last.items.length + g.items.length <= 8) { last.items.push(...g.items); last.parts.push(g.s); }
      else banks.push({ name: g.s, parts: [g.s], items: [...g.items] });
    }
    for (const b of banks) {
      if (!b.parts || b.parts.length < 2) continue;
      const pre = b.parts[0].includes(' · ') ? b.parts[0].split(' · ')[0] : null;
      b.name = pre && b.parts.every((p) => p.startsWith(pre + ' · ')) ? pre + ' · ' + b.parts.map((p) => p.slice(pre.length + 3)).join(' · ') : b.parts.join(' · ');
    }
    return banks.map((b) => ({ name: up(b.name), items: b.items }));
  }
  function engineRangeOf(t, e) {
    const starts = S.L.tracks[t].eng, f = starts[e];
    if (e + 1 < starts.length) return [f, starts[e + 1] - f];
    if (S.L.tracks[t].vfx != null) return [f, S.L.tracks[t].vfx - f];  // the voice effects follow the last engine
    let n = 0; while (f + n < S.P.length && S.P[f + n].page === S.P[f].page) n++;
    return [f, n];
  }
  const engineRange = (t) => engineRangeOf(t, plain(mi(t, MIX.Engine)));
  // voice effects (tN.vfx.*, VfxP order in core/src/fx/voice/VoiceFx.h)
  const VFX = { Chorus: 0, ChRate: 1, ChDepth: 2, ChMix: 3, Color: 4, ColorAmt: 5, ColorRate: 6, Reverb: 7, RvSize: 8, RvDecay: 9,
    RvPredelay: 10, RvDamp: 11, RvLow: 12, RvMod: 13, RvWidth: 14, RvMix: 15, Count: 16 };
  const vi = (t, k) => (S.L.tracks[t].vfx != null ? S.L.tracks[t].vfx + k : -1);
  const FX_MAIN = ['Reverb', 'RvDecay', 'RvMix', 'RvSize', 'Chorus', 'ChDepth', 'Color', 'ColorAmt'];
  const FX_MORE = ['ChRate', 'ChMix', 'ColorRate', 'RvPredelay', 'RvDamp', 'RvLow', 'RvMod', 'RvWidth'];
  const fxBank = (t, name, keys) => ({ name, items: keys.map((k) => vi(t, VFX[k])).filter((i) => i >= 0) });
  function banksFor(page) {
    const t = S.track;
    if (page === 'voix') {
      // two layers: the engine's 8 primary controls (macros), then every detail section
      // MACROS | FX | DETAIL ›: the 8 primary controls, the 8 main voice effects, then every detail section
      const [f, n] = engineRange(t), all = range(f, n);
      const prim = all.filter((i) => S.P[i].primary != null).sort((a, b) => S.P[a].primary - S.P[b].primary);
      const detail = packBanks([mi(t, MIX.Engine), ...all.filter((i) => S.P[i].section !== 'Macros')], (i) => (i === mi(t, MIX.Engine) ? 'Engine' : S.P[i].section));
      const fx = fxBank(t, 'FX', FX_MAIN), fxMore = fxBank(t, 'FX', FX_MORE);
      if (!fx.items.length) return prim.length && !S.detail ? [{ name: 'MACROS', items: prim }] : detail;
      if (!prim.length) return [...detail, fx, { name: 'FX · MORE', items: fxMore.items }];
      return S.detail ? [...detail, fxMore] : [{ name: 'MACROS', items: prim }, fx];
    }
    if (page === 'sequence') {
      const a = plain(si(t, SEQ.Algo)), [s0, s1] = ALGO_RANGES[a] || ALGO_RANGES[0];
      const algoName = up(choiceEn(si(t, SEQ.Algo)));
      const banks = [
        { name: 'HARMONY · ALL TRACKS', items: [G.Tonic, G.Scale, G.Bpb, G.Style, G.Changes, G.Bars, G.Variation, G.Mutation].map(gi) },
        { name: 'PATTERN · T' + (t + 1), items: [SEQ.Algo, SEQ.Division, SEQ.Octave, SEQ.Velocity, SEQ.Gate, SEQ.Swing, SEQ.Human, SEQ.Prob].map((k) => si(t, k)) },
      ];
      const items = range(s0, s1 - s0).map((k) => si(t, k));
      for (let k = 0; k < items.length; k += 8) banks.push({ name: algoName + (items.length > 8 ? ' ' + (k / 8 + 1) : ''), items: items.slice(k, k + 8) });
      banks.push({ name: 'CHANCE · LINKS', items: [si(t, SEQ.Seed), si(t, SEQ.Lock), si(t, SEQ.Follow), gi(G.KeyChord)] });
      banks.push(...tuningBanks());
      return banks;
    }
    if (page === 'mix') {
      const all = (k) => range(0, 6).map((tt) => mi(tt, k));
      return [
        { name: 'TRACK ' + (t + 1), items: [mi(t, MIX.Level), mi(t, MIX.Pan), mi(t, MIX.Echo), mi(t, MIX.Reverb), gi(G.EchoRet), gi(G.RevRet), gi(G.Echo2Rev)] },
        { name: 'SPACE · BODY ' + (t + 1), items: [mi(t, MIX.Space), gi(G.SpaceRet), gi(G.Echo2Space), mi(t, MIX.Body), mi(t, MIX.BodyMix), mi(t, MIX.BodySize)] },
        { name: 'LEVELS', items: [...all(MIX.Level), gi(G.EchoRet), gi(G.RevRet)] },
        { name: 'PANS', items: all(MIX.Pan) },
        { name: 'ECHO SENDS', items: [...all(MIX.Echo), gi(G.Echo2Rev)] },
        { name: 'REVERB SENDS', items: all(MIX.Reverb) },
        { name: 'SPACE SENDS', items: [...all(MIX.Space), gi(G.SpaceRet), gi(G.Echo2Space)] },
      ];
    }
    if (page === 'midi') return midiBanks(t);
    if (page === 'effets') {
      const ids = (pre, list) => list.map((k) => pid(pre + k)).filter((i) => i >= 0);
      return [
        { name: 'TAPE', items: ids('fx.echo.', ['time', 'sync', 'division', 'heads', 'feedback', 'drive', 'bass', 'treble']) },
        { name: 'WOW · WEAR', items: ids('fx.echo.', ['wow', 'flutter', 'wear', 'hiss', 'bias', 'erase', 'degrade', 'width']) },
        { name: 'MOTOR · LOOP', items: ids('fx.echo.', ['motor', 'inertia', 'varispeed', 'loop', 'looplen', 'overdub', 'freeze', 'reverse']) },
        { name: 'REVERB', items: ids('fx.rev.', ['predelay', 'time', 'diffusion', 'damping', 'width', 'mod', 'shimmer', 'color']) },
        { name: 'SPACE', items: ids('fx.space.', ['ir', 'predelay', 'size', 'decay', 'damping', 'lowcut', 'highcut', 'width']) },
        { name: 'SPACE · AIR', items: [...ids('fx.space.', ['proximity', 'air']), gi(G.SpaceRet), gi(G.Echo2Space)] },
        { name: 'MASTER', items: ids('fx.master.', ['tone', 'glue', 'warmth', 'ceiling', 'volume']) },
      ].filter((b) => b.items.length);
    }
    return range(0, 4).map((k) => ({ name: 'LFO ' + (k + 1), items: range(S.L.lfo[k], 7) }));
  }
  const curBank = () => S.banks[S.bank[S.page]] || { name: '', items: [] };

  // ======================================================================= encoders
  function buildEncoders() {
    const box = $('#encoders'); box.innerHTML = ''; S.enc = [];
    for (let k = 0; k < 8; k++) {
      const w = el('div', 'enc'), ring = el('div', 'ring'), mod = el('div', 'mod');
      ring.append(mod);
      const dots = [];
      for (let j = 0; j <= 24; j++) {
        const a = (135 + j * 11.25) * Math.PI / 180, d = el('i', 'dot');
        d.style.left = (56 + 46 * Math.cos(a) - 2.5).toFixed(1) + 'px'; d.style.top = (56 + 46 * Math.sin(a) - 2.5).toFixed(1) + 'px';
        ring.append(d); dots.push(d);
      }
      const img = el('img'); img.src = 'assets/knob.png'; img.alt = '';
      const ptr = el('i', 'ptr');
      ring.append(img, ptr);
      ring.tabIndex = 0; ring.setAttribute('role', 'slider'); ring.setAttribute('aria-label', 'Encoder ' + (k + 1));
      w.append(ring, el('div', 'n', String(k + 1)));
      box.append(w);
      const slot = { k, w, ring, mod, dots, ptr, idx: -1 };
      attachEncoder(slot);
      S.enc.push(slot);
    }
  }
  function touch(i) { S.touch = { i, t: performance.now() }; updateTouch(); }
  function attachEncoder(s) {
    let y0 = 0, x0 = 0, n0 = 0, a0 = 0, active = false, moved = false;
    s.ring.addEventListener('pointerdown', (e) => {
      if (s.idx < 0) return;
      e.preventDefault(); s.ring.focus({ preventScroll: true });
      s.ring.setPointerCapture(e.pointerId); active = true; moved = false;
      y0 = e.clientY; x0 = e.clientX; n0 = S.norm[s.idx]; a0 = S.mods[S.lfo].get(s.idx) || 0;
      if (!S.armed) post({ type: 'gesture', i: s.idx, on: true });
      s.w.classList.add('touch'); touch(s.idx);
    });
    s.ring.addEventListener('pointermove', (e) => {
      if (!active) return;
      const i = s.idx, d = S.P[i];
      const delta = (y0 - e.clientY) + (e.clientX - x0) * 0.5;
      if (Math.abs(delta) > 2) moved = true;
      if (S.armed && d.mod) setMod(S.lfo, i, a0 + delta / (e.shiftKey ? 640 : 160));
      else if (d.type === 0) setNorm(i, n0 + delta / (e.shiftKey ? 800 : 200));
      else setPlain(i, clamp(toPlain(i, n0) + Math.round(delta / (d.type === 3 ? 30 : 14)), d.min, d.max));
      touch(i);
    });
    const end = () => {
      if (!active) return;
      active = false; s.w.classList.remove('touch');
      const i = s.idx;
      if (!moved && i >= 0 && S.P[i].type === 3 && !S.armed) setPlain(i, plain(i) > 0.5 ? 0 : 1);
      if (!S.armed && i >= 0) post({ type: 'gesture', i, on: false });
    };
    s.ring.addEventListener('pointerup', end);
    s.ring.addEventListener('pointercancel', end);
    s.ring.addEventListener('dblclick', () => {
      if (s.idx < 0) return;
      if (S.armed) setMod(S.lfo, s.idx, 0); else setPlain(s.idx, S.P[s.idx].def);
      touch(s.idx);
    });
    const nudge = (dir, fine) => {
      const i = s.idx; if (i < 0) return;
      const d = S.P[i];
      if (S.armed && d.mod) setMod(S.lfo, i, (S.mods[S.lfo].get(i) || 0) + dir * (fine ? 0.005 : 0.02));
      else if (d.type === 0) setNorm(i, S.norm[i] + dir * (fine ? 0.002 : 0.01));
      else setPlain(i, clamp(plain(i) + dir, d.min, d.max));
      touch(i);
    };
    s.ring.addEventListener('wheel', (e) => { if (s.idx < 0) return; e.preventDefault(); nudge(-Math.sign(e.deltaY), e.shiftKey); }, { passive: false });
    s.ring.addEventListener('keydown', (e) => {
      if (e.key === 'ArrowUp' || e.key === 'ArrowRight') { e.preventDefault(); e.stopPropagation(); nudge(1, e.shiftKey); }
      else if (e.key === 'ArrowDown' || e.key === 'ArrowLeft') { e.preventDefault(); e.stopPropagation(); nudge(-1, e.shiftKey); }
    });
  }
  function modArcs(i, n) {
    const layers = [];
    S.mods.forEach((m, k) => {
      const a = m.get(i); if (!a) return;
      const lo = clamp(n - Math.abs(a), 0, 1), hi = clamp(n + Math.abs(a), 0, 1);
      const from = 225 + lo * 270, span = Math.max(2, (hi - lo) * 270);
      layers.push(`conic-gradient(from ${from}deg, ${LFOC[k]} 0deg ${span}deg, transparent ${span}deg)`);
    });
    return layers.length ? layers.join(',') : 'none';
  }
  function updateEncoders() {
    const bank = curBank();
    S.enc.forEach((s, k) => {
      const i = bank.items[k] ?? -1;
      s.idx = i;
      s.w.classList.toggle('empty', i < 0);
      s.w.classList.toggle('armed', S.armed && i >= 0 && S.P[i].mod);
      s.w.style.setProperty('--armc', LFOC[S.lfo]);
      if (i < 0) {
        s.dots.forEach((d) => (d.className = 'dot')); s.mod.style.background = 'none';
        s.ptr.style.transform = 'rotate(-135deg)'; s.ring.setAttribute('aria-valuetext', 'unused'); return;
      }
      const d = S.P[i], n = S.norm[i], lit = Math.round(n * 24);
      const bip = d.min < 0 && d.max > 0 && d.type === 0, mid = Math.round(toNorm(i, 0) * 24);
      const live = S.modNorm.has(i) ? Math.round(clamp(S.modNorm.get(i), 0, 1) * 24) : -1;
      s.live = live;
      s.dots.forEach((dot, j) => {
        const on = bip ? (j >= Math.min(mid, lit) && j <= Math.max(mid, lit)) : (n > 0.002 && j <= lit);
        dot.className = j === live && live !== lit ? 'dot live' : on ? 'dot on' : 'dot';
      });
      s.mod.style.background = modArcs(i, n);
      s.ptr.style.transform = `rotate(${(n * 270 - 135).toFixed(1)}deg)`;
      s.ring.setAttribute('aria-label', tr(d.name));
      s.ring.setAttribute('aria-valuetext', fmtVal(i, plain(i)));
    });
    updateStrip();
  }
  function updateLiveDots() {
    S.enc.forEach((s) => {
      const i = s.idx; if (i < 0 || !S.modNorm.has(i)) return;
      const lit = Math.round(S.norm[i] * 24), live = Math.round(clamp(S.modNorm.get(i), 0, 1) * 24);
      if (s.live === live) return;
      s.live = live;
      s.dots.forEach((dot, j) => {
        if (dot.classList.contains('live') && j !== live) dot.classList.remove('live');
        if (j === live && live !== lit) dot.classList.add('live');
      });
    });
  }

  // ======================================================================= the 8 soft labels on the screen
  function buildStrip() {
    const box = $('#pstrip'); box.innerHTML = ''; S.cells = [];
    for (let k = 0; k < 8; k++) {
      const c = el('div', 'pcell'), pn = el('div', 'pn'), pv = el('div', 'pv'), pm = el('div', 'pm');
      c.append(pn, pv, pm); box.append(c); S.cells.push({ c, pn, pv, pm });
    }
  }
  function updateStrip() {
    const bank = curBank(), tNow = performance.now();
    S.cells.forEach((cell, k) => {
      const i = bank.items[k] ?? -1;
      if (i < 0) { cell.pn.textContent = ''; cell.pv.textContent = ''; cell.pm.innerHTML = ''; cell.c.className = 'pcell'; return; }
      cell.pn.textContent = pname(i);
      cell.pv.textContent = fmtVal(i, plain(i));
      const marks = []; S.mods.forEach((m, j) => { if (m.has(i)) marks.push(`<i style="background:${LFOC[j]}"></i>`); });
      cell.pm.innerHTML = marks.join('');
      const touched = S.touch && S.touch.i === i && tNow - S.touch.t < 1500;
      cell.c.className = 'pcell' + (touched ? ' touch' : '') + (S.armed && S.P[i].mod ? ' armed' : '');
      cell.c.style.setProperty('--armc', LFOC[S.lfo]);
    });
  }
  function updateTouch() { S.touchOn = null; updateInfo(); }
  function updateInfo() {
    const info = $('#oInfo'), on = !!(S.touch && performance.now() - S.touch.t < 1500);
    if (on) {
      const i = S.touch.i, a = S.mods[S.lfo].get(i);
      const key = 't' + i + fmtVal(i, plain(i)) + (S.armed ? a : '');
      if (info.__k !== key) {
        info.__k = key; info.innerHTML = '';
        info.append(el('b', null, pname(i) + '  '), el('em', null, fmtVal(i, plain(i))));
        if (S.armed && S.P[i].mod) info.append(el('span', null, '  ·  LFO ' + (S.lfo + 1) + ' ' + (a ? (a > 0 ? '+' : '−') + Math.round(Math.abs(a) * 100) + ' %' : '0 %')));
      }
    } else {
      const f = S.frame, bpb = (S.P[gi(G.Bpb)] && parseInt(choiceName(gi(G.Bpb)), 10)) || 4;
      const beat = f ? f[2] : 0, bar = Math.floor(beat / bpb) + 1, bt = Math.floor(beat % bpb) + 1;
      const txt = (f && f[58] > 0.5 ? '▶  ' : '■  ') + 'BAR ' + bar + ' · ' + bt;
      if (info.__k !== txt) { info.__k = txt; info.textContent = txt; }
    }
    if (S.touchOn !== on) { S.touchOn = on; updateStrip(); }
  }
  function flash(msg) { S.touch = null; const info = $('#oInfo'); info.__k = null; info.innerHTML = ''; info.append(el('em', null, msg)); S.flashUntil = performance.now() + Math.max(1800, msg.length * 45); }

  // ======================================================================= header area (inside the screen)
  // engine names on screen (the eight slots of docs/MOTEURS_V2.md; the core names are English)
  const ENGINE_EN = { 'Lames': 'Mallets' };
  const engName = (c) => ENGINE_EN[c] || tr(c);
  // one line per engine in the engine menu (keys: the engine's display name in the core)
  const ENGINE_DESC = {
    'Piano': 'Struck strings: concert grand, baby grand, upright, felt upright, old upright, prepared piano',
    'Strings': 'Bowed and plucked strings: violin, viola, cello, double bass, viol, harp, guitars, pizzicato, sections',
    'Winds': 'Flutes, clarinet, reeds, pan flute, shakuhachi, ocarina, harmonium, accordion, pipe organ',
    'Voices': 'A physical vocal tract: choirs of different singers, vowels, humming, overtone singing',
    'Lames': 'Tuned percussion: marimba, vibraphone, glockenspiel, celesta, music box, kalimba, handpan, gendèr, crotales',
    'Resonators': 'Bells, singing bowls (struck and rubbed), gongs and tam-tam, plates, membranes, wood and stone, glass harmonica',
    'Electric': 'Tine piano, electrostatic reed piano, tonewheel organ, ondes (ribbon and speakers)',
    'Analog': 'Analog synthesis modelled at the component level: poly, bass, string machine; every voice its own card',
  };
  const SCALE_SHORT = { 'Majeur': 'MAJOR', 'Mineur': 'MINOR', 'Dorien': 'DORIAN', 'Phrygien': 'PHRYGIAN', 'Lydien': 'LYDIAN', 'Mixolydien': 'MIXOLYDIAN', 'Mineur harm.': 'HARM MINOR', 'Mineur mél.': 'MEL MINOR', 'Penta maj.': 'PENTA MAJ', 'Penta min.': 'PENTA MIN' };
  function updateTop() {
    $('#oScene').textContent = up(tr(S.scene));
    $('#oTempo').textContent = plain(gi(G.Tempo)).toFixed(1) + ' BPM';
    const fixed = tuningFixedMode();  // a maqam, raga, gamelan… tuning brings its own mode in place of the scale
    $('#oKey').textContent = up(choiceName(gi(G.Tonic))) + ' ' + (fixed || SCALE_SHORT[choiceName(gi(G.Scale))] || up(choiceEn(gi(G.Scale)))) + ' · ' + up(choiceEn(gi(G.Style))) + '   ' + choiceName(gi(G.Bpb)) + (fixed ? '' : tuningTag());
    $('#oQual').textContent = up(choiceEn(gi(G.Quality))) + ' QUALITY';
    $('#bPlay').classList.toggle('on', plain(gi(G.Play)) > 0.5);
  }
  function setupTop() {
    const tempo = $('#oTempo'); let y0 = 0, v0 = 0, drag = false;
    tempo.addEventListener('pointerdown', (e) => { drag = true; y0 = e.clientY; v0 = plain(gi(G.Tempo)); tempo.setPointerCapture(e.pointerId); post({ type: 'gesture', i: gi(G.Tempo), on: true }); });
    tempo.addEventListener('pointermove', (e) => { if (!drag) return; setPlain(gi(G.Tempo), clamp(v0 + (y0 - e.clientY) * (e.shiftKey ? 0.05 : 0.25), 40, 220)); touch(gi(G.Tempo)); });
    const endT = () => { if (drag) { drag = false; post({ type: 'gesture', i: gi(G.Tempo), on: false }); } };
    tempo.addEventListener('pointerup', endT); tempo.addEventListener('pointercancel', endT);
    tempo.addEventListener('dblclick', () => setPlain(gi(G.Tempo), S.P[gi(G.Tempo)].def));
    tempo.addEventListener('wheel', (e) => { e.preventDefault(); setPlain(gi(G.Tempo), clamp(plain(gi(G.Tempo)) - Math.sign(e.deltaY), 40, 220)); touch(gi(G.Tempo)); }, { passive: false });
    $('#oKey').addEventListener('click', () => goPage('sequence', 0));
    $('#oQual').addEventListener('click', () => { const i = gi(G.Quality); setPlain(i, (plain(i) + 1) % (S.P[i].max + 1)); touch(i); });
    const brand = $('.panel > .brand');
    brand.setAttribute('role', 'button'); brand.tabIndex = 0; brand.title = 'About Pénombre · updates';
    brand.addEventListener('click', (e) => { e.stopPropagation(); aboutMenu(); });
    brand.addEventListener('keydown', (e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); e.stopPropagation(); aboutMenu(); } });
    $('#oUpd').addEventListener('click', (e) => { e.stopPropagation(); aboutMenu(); });
    const menu = $('#sceneMenu');
    $('#oPath').addEventListener('click', (e) => {
      const cb = curBank();
      if (S.page !== 'voix' && cb.menu) {
        e.stopPropagation();
        if (!menu.hidden) { menu.hidden = true; return; }
        const list = cb.menu(); if (list) showMenu(list);
        return;
      }
      if (S.page !== 'voix') return;
      e.stopPropagation();
      if (e.target.closest('.pprev')) { stepPreset(-1); if (!menu.hidden && menu.dataset.kind === 'preset') presetMenu(true); return; }
      if (e.target.closest('.pnext')) { stepPreset(1); if (!menu.hidden && menu.dataset.kind === 'preset') presetMenu(true); return; }
      if (e.target.closest('.pp')) { presetMenu(); return; }
      if (!menu.hidden && menu.dataset.kind === 'engine') { menu.hidden = true; return; }
      menu.innerHTML = ''; menu.dataset.kind = 'engine';
      const ei = mi(S.track, MIX.Engine);
      S.P[ei].choices.forEach((c, k) => {
        const b = el('button', k === plain(ei) ? 'on' : null); b.append(document.createTextNode(up(engName(c))), el('small', null, ENGINE_DESC[c] || ''));
        b.addEventListener('click', () => {
          menu.hidden = true; S.detail = false;
          if (k === plain(ei)) return;
          if (presetsOf(k).length) applyPreset(S.track, k, 0);  // a new engine starts from its first preset
          else { S.presets[S.track] = null; presetsChanged(); setPlain(ei, k); touch(ei); }
        });
        menu.append(b);
      });
      menu.hidden = false;
    });
    $('#oScene').addEventListener('click', (e) => {
      e.stopPropagation();
      if (!menu.hidden) { menu.hidden = true; return; }
      menu.innerHTML = ''; menu.dataset.kind = '';
      S.L.scenes.forEach((sc, k) => {
        const b = el('button'); b.append(document.createTextNode(up(tr(sc.name))), el('small', null, tr(sc.desc)));
        b.addEventListener('click', () => { menu.hidden = true; applyScene(k); });
        menu.append(b);
      });
      menu.hidden = false;
    });
    document.addEventListener('click', (e) => { if (!menu.hidden && !menu.contains(e.target)) menu.hidden = true; });
    $('#bPlay').addEventListener('click', () => { const i = gi(G.Play); setPlain(i, plain(i) > 0.5 ? 0 : 1); });
    $('#bStop').addEventListener('click', () => { setPlain(gi(G.Play), 0); post({ type: 'allOff' }); });
    const vu = $('#vu'); S.vu = range(0, 10).map(() => { const i = el('i'); vu.append(i); return i; });
    $('#bClrT').addEventListener('click', () => clearTracks(false));
    $('#bClrA').addEventListener('click', () => clearTracks(true));
  }

  // ---- CLEAR: the sequence of a track (or of all tracks) goes back to an empty euclidean pattern.
  // Its sound (voice, mix) and the harmony stay. Pressing the same button again within 5 s undoes it.
  function clearTracks(all) {
    const u = S.clearUndo;
    if (u && u.all === all && performance.now() < u.until) { undoClear(u); return; }
    const tracks = all ? range(0, 6) : [S.track], list = [], removed = [];
    for (const t of tracks) {
      const first = si(t, 0), n = mi(t, 0) - first;
      const want = new Map(range(first, n).map((i) => [i, toNorm(i, S.P[i].def)]));
      want.set(si(t, SEQ.Algo), toNorm(si(t, SEQ.Algo), 0));
      want.set(si(t, SEQ.Mute), toNorm(si(t, SEQ.Mute), 0));
      want.set(si(t, SEQ.Steps), toNorm(si(t, SEQ.Steps), 16));
      want.set(si(t, SEQ.Pulses), toNorm(si(t, SEQ.Pulses), 0));
      ['phrase', 'melody', 'accent', 'repeats', 'rotate'].forEach((k) => { const i = pid('t' + (t + 1) + '.' + k); if (i >= 0) want.set(i, toNorm(i, 0)); });
      want.forEach((n1, i) => { list.push([i, S.norm[i]]); S.norm[i] = n1; });
      S.mods.forEach((m, k) => m.forEach((a, i) => { if (want.has(i)) { removed.push([k, i, a]); m.delete(i); post({ type: 'mod', lfo: k, i, amt: 0 }); } }));
      post({ type: 'drone', t, on: false });
    }
    post({ type: 'params', list: list.map(([i]) => [i, S.norm[i]]) });
    S.clearUndo = { all, list, removed, until: performance.now() + 5000 };
    setText($(all ? '#lClrA' : '#lClrT'), 'UNDO'); setText($(all ? '#lClrT' : '#lClrA'), all ? 'TRACK' : 'ALL');
    clearTimeout(S.clearTimer); S.clearTimer = setTimeout(() => { S.clearUndo = null; setText($('#lClrT'), 'TRACK'); setText($('#lClrA'), 'ALL'); }, 5000);
    sendWatch(); saveSoon();
    S.page = 'sequence'; S.bank.sequence = 2;   // the euclidean bank: PULSES brings notes back
    buildPage(); updateTop(); updateTracks();
    flash((all ? 'ALL TRACKS' : 'T' + (S.track + 1)) + ' CLEARED · TURN PULSES TO ADD NOTES · PRESS AGAIN TO UNDO');
  }
  function undoClear(u) {
    post({ type: 'params', list: u.list });
    u.list.forEach(([i, n]) => { S.norm[i] = n; });
    u.removed.forEach(([k, i, a]) => { S.mods[k].set(i, a); post({ type: 'mod', lfo: k, i, amt: a }); });
    S.clearUndo = null; clearTimeout(S.clearTimer); setText($('#lClrT'), 'TRACK'); setText($('#lClrA'), 'ALL');
    sendWatch(); saveSoon(); buildPage(); updateTop(); updateTracks();
    flash('UNDONE');
  }

  function applyScene(k) {
    const sc = S.L.scenes[k], list = [];
    S.P.forEach((d, i) => { if (d.id !== 'g.play') { S.norm[i] = toNorm(i, d.def); list.push([i, S.norm[i]]); } });
    sc.values.forEach(([i, v]) => { S.norm[i] = toNorm(i, v); list.push([i, S.norm[i]]); });
    post({ type: 'params', list });
    post({ type: 'clearMods' });
    S.mods.forEach((m) => m.clear());
    sc.mods.forEach(([lfo, i, a]) => { S.mods[lfo].set(i, a); post({ type: 'mod', lfo, i, amt: a }); });
    S.scene = sc.name;
    S.presets = [null, null, null, null, null, null];
    (sc.presets || []).forEach(([t, e, k]) => { const p = presetsOf(e)[k]; if (p) S.presets[t] = { e: engId(e), p: p.name }; });
    presetsChanged();
    sendWatch(); buildPage(); updateTop(); updateTracks(); save();
  }

  // ======================================================================= tracks, pages, LFO
  function buildTracks() {
    const box = $('#tracks'); box.innerHTML = ''; S.trows = [];
    for (let t = 0; t < 6; t++) {
      const row = el('div', 'trow'), pad = padButton('Track ' + (t + 1)), led = el('i', 'led');
      row.append(el('i', 'tick'), el('span', 'num', String(t + 1)), pad, led);
      pad.addEventListener('click', () => selectTrack(t));
      box.append(row); S.trows.push({ pad, led });
    }
  }
  function trackSummary(t) {
    const eng = engName(choiceName(mi(t, MIX.Engine))), a = plain(si(t, SEQ.Algo)), algo = choiceEn(si(t, SEQ.Algo));
    let detail = algo;
    if (a === 0) detail += ' ' + plain(si(t, SEQ.Steps)) + '/' + plain(si(t, SEQ.Pulses));
    if (a === 3) detail += ' ← T' + (plain(si(t, SEQ.BSource)) + 1);
    return { eng, detail, muted: plain(si(t, SEQ.Mute)) > 0.5 };
  }
  function updateTracks() {
    S.trows.forEach((r, t) => {
      const s = trackSummary(t);
      r.pad.classList.toggle('on', t === S.track);
      r.pad.title = 'T' + (t + 1) + ' · ' + s.eng + ' · ' + s.detail + (s.muted ? ' · muted' : '');
      r.led.classList.toggle('mute', s.muted);
    });
  }
  function selectTrack(t) {
    if (t === S.track) return;
    S.track = t; S.wf = [];
    post({ type: 'view', track: t });
    if (S.page === 'mix' && S.bank.mix === 0) S.bank.mix = 0;
    buildPage(); updateTracks();
  }
  function padButton(label) {
    const b = el('button', 'pad'); b.setAttribute('aria-label', label);
    const img = el('img'); img.src = 'assets/pad.png'; img.alt = '';
    b.append(img, el('i', 'lit'));
    return b;
  }
  function buildPages() {
    const box = $('#pages'); box.innerHTML = ''; S.pbtns = {};
    PAGES.forEach(([id, label]) => {
      const b = el('button', 'pagebtn'), pad = padButton(label), led = el('i', 'led');
      pad.tabIndex = -1;
      b.append(pad, led, el('span', null, label));
      b.addEventListener('click', () => goPage(id));
      box.append(b); S.pbtns[id] = { b, pad, led };
    });
    const lf = $('#lfos'); lf.innerHTML = ''; S.lbtns = [];
    LFOC.forEach((c, k) => {
      const cell = el('div', 'lfocell'), b = el('button', 'lfo');
      b.style.setProperty('--c', c); b.setAttribute('aria-label', 'LFO ' + (k + 1) + ': arm to assign');
      b.title = 'Click to arm LFO ' + (k + 1) + ', then turn any encoder to set its depth. Click again to disarm.';
      b.addEventListener('click', () => lfoClick(k));
      cell.append(b, el('span', null, 'LFO ' + (k + 1)));
      lf.append(cell); S.lbtns.push(b);
    });
  }
  function lfoClick(k) {
    if (S.armed && S.lfo === k) S.armed = false;
    else { S.lfo = k; S.armed = true; }
    if (S.page === 'modulation') S.bank.modulation = S.lfo;
    updatePages(); updateEncoders(); renderBodyForPage(); updateTouch();
  }
  function goPage(id, bank) {
    if (id === 'voix' && S.page === 'voix' && bank == null && engineHasLayer()) {
      if (!S.detail && S.bank.voix + 1 >= S.banks.length) { setLayer(true); return; }
      if (S.bank.voix + 1 >= S.banks.length) { setLayer(false); return; }
    }
    if (id === S.page && bank == null) {
      S.bank[id] = (S.bank[id] + 1) % Math.max(1, S.banks.length);
      if (id === 'modulation') S.lfo = S.bank[id];
      updateBanks(); updateEncoders(); updatePages(); updateSteps(); renderBodyForPage();
      return;
    }
    S.page = id;
    if (bank != null) S.bank[id] = bank;
    if (id === 'modulation') S.bank.modulation = S.lfo;
    buildPage();
  }
  function updatePages() {
    PAGES.forEach(([id]) => { const p = S.pbtns[id]; p.pad.classList.toggle('on', id === S.page); p.led.classList.toggle('on', id === S.page); });
    S.lbtns.forEach((b, k) => { b.classList.toggle('sel', k === S.lfo); b.classList.toggle('armed', S.armed && k === S.lfo); });
  }

  // ======================================================================= page assembly
  function buildPage() {
    sendWatch();
    S.banks = banksFor(S.page);
    S.bank[S.page] = clamp(S.bank[S.page] || 0, 0, Math.max(0, S.banks.length - 1));
    updateBanks(); updatePages(); updateEncoders(); buildSteps(); buildBody(); updateTouch();
  }
  function updateBanks() {
    const box = $('#banks'); box.innerHTML = '';
    const layered = S.page === 'voix' && engineHasLayer();
    const layerBtn = (label, detail) => {
      const btn = el('button', 'bank layer', label);
      btn.addEventListener('click', () => setLayer(detail));
      return btn;
    };
    if (layered && S.detail) box.append(layerBtn('‹ MACROS', false));
    S.banks.forEach((b, k) => {
      const btn = el('button', 'bank' + (k === S.bank[S.page] ? ' on' : ''), b.name);
      btn.addEventListener('click', () => {
        S.bank[S.page] = k; if (S.page === 'modulation') S.lfo = k;
        updateBanks(); updateEncoders(); updatePages(); renderBodyForPage();
      });
      box.append(btn);
    });
    if (layered && !S.detail) box.append(layerBtn('DETAIL ›', true));
    const t = S.track, s = trackSummary(t);
    const path = {
      voix: 'T' + (t + 1) + '  ▸  ' + up(s.eng) + ' ▾',  // replaced by updatePath() (engine ▸ preset)
      sequence: 'T' + (t + 1) + '  ▸  ' + up(s.detail) + (s.muted ? ' · MUTED' : ''),
      mix: 'MIXER  ▸  T' + (t + 1) + ' ' + up(s.eng),
      midi: 'MIDI',
      effets: 'EFFECTS',
      modulation: 'MODULATION' + (S.armed ? '  ▸  LFO ' + (S.lfo + 1) + ' ARMED' : ''),
    }[S.page];
    const cb = curBank();
    $('#oPath').__k = null;
    if (S.page === 'voix') updatePath(); else $('#oPath').textContent = cb.path ? cb.path() : path;
    $('#oPath').classList.toggle('hot', S.page === 'voix' || !!(cb.menu && !(isPlugin && cb.name.startsWith('MIDI'))));
    if (S.page === 'voix' && presetsOf(plain(mi(t, MIX.Engine))).length) {  // phones have no path line: the preset's name is a bank button
      const pb = el('button', 'bank presetbtn', presetLabel());
      pb.addEventListener('click', (e) => { e.stopPropagation(); presetMenu(); });
      box.prepend(pb);
    }
  }
  function presetLabel() {
    const t = S.track, e = plain(mi(t, MIX.Engine)), list = presetsOf(e), k = currentPreset(t);
    return (k >= 0 && list[k] ? up(list[k].name) + (presetEdited(t, e, k) ? '*' : '') : 'PRESET') + ' ▾';
  }
  // VOICE page path: "T2 ▸ PIANO ▸ FELT LULLABY* ▾" — the engine part opens the engine menu, the preset part the
  // preset menu; ‹ › step through the presets. '*': the sound was edited since the preset was applied.
  function updatePath() {
    if (S.page !== 'voix' || !S.L) return;
    const box = $('#oPath'), t = S.track, e = plain(mi(t, MIX.Engine)), list = presetsOf(e);
    const k = currentPreset(t), edited = k >= 0 && presetEdited(t, e, k);
    const key = t + '|' + e + '|' + k + '|' + edited;
    if (box.__k === key) return;
    box.__k = key;
    const pb = $('.presetbtn'); if (pb) pb.textContent = presetLabel();
    box.innerHTML = '';
    box.append(el('span', 'pe', 'T' + (t + 1) + '  ▸  ' + up(engName(choiceName(mi(t, MIX.Engine))))));
    if (!list.length) { box.append(document.createTextNode(' ▾')); return; }
    box.append(document.createTextNode('  ▸  '));
    box.append(el('span', 'pp', (k >= 0 ? up(list[k].name) + (edited ? '*' : '') : 'INIT') + ' ▾'));
    const prev = el('span', 'pnav pprev', '‹'), next = el('span', 'pnav pnext', '›');
    prev.title = 'Previous preset'; next.title = 'Next preset';
    box.append(prev, next);
  }

  // ======================================================================= presets (docs/UI_BRIDGE.md)
  // The engines' factory presets come with the layout (engines[e].presets: name, category, description, values with
  // ids relative to the track). Applying one posts the resulting parameter changes (host notified, undo works).
  function engId(e) { return S.L && S.L.engines && S.L.engines[e] ? S.L.engines[e].id : ''; }
  function presetsOf(e) { return S.L && S.L.engines && S.L.engines[e] ? S.L.engines[e].presets || [] : []; }
  function presetChanges(t, e, k) {
    const p = presetsOf(e)[k]; if (!p) return [];
    const list = [[mi(t, MIX.Engine), toNorm(mi(t, MIX.Engine), e)]];
    const [f, n] = engineRangeOf(t, e);
    for (const i of range(f, n)) list.push([i, toNorm(i, S.P[i].def)]);
    for (let j = 0; j < VFX.Count; j++) { const i = vi(t, j); if (i >= 0) list.push([i, toNorm(i, S.P[i].def)]); }
    const pre = 't' + (t + 1) + '.';
    for (const [id, v] of p.values) {
      const i = pid(/^(vfx|mix)\./.test(id) ? pre + id : pre + engId(e) + '.' + id);
      if (i < 0) { console.debug('preset', p.name, ': unknown parameter', id); continue; }
      list.push([i, toNorm(i, clamp(v, S.P[i].min, S.P[i].max))]);
    }
    return list;
  }
  /// True when the track's sound differs from preset k (engine parameters, voice effects, body values it sets).
  function presetEdited(t, e, k) {
    const want = new Map(presetChanges(t, e, k));
    for (const [i, n] of want) if (Math.abs(S.norm[i] - n) > 1e-4) return true;
    return false;
  }
  /// The preset the track uses: the one applied last (if its engine is still selected), else the first preset
  /// that matches the current values exactly; -1 if none.
  function currentPreset(t) {
    const e = plain(mi(t, MIX.Engine)), list = presetsOf(e), P = S.presets[t];
    if (P && P.e === engId(e)) { const k = list.findIndex((p) => p.name === P.p); if (k >= 0) return k; }
    for (let k = 0; k < list.length; k++) if (!presetEdited(t, e, k)) return k;
    return -1;
  }
  function applyPreset(t, e, k, opts = {}) {
    const list = presetChanges(t, e, k); if (!list.length) return;
    list.forEach(([i, n]) => { S.norm[i] = n; });
    post({ type: 'params', list });
    S.presets[t] = { e: engId(e), p: presetsOf(e)[k].name };
    presetsChanged();
    if (!opts.keepLayer) S.detail = false;
    buildPage(); updateTop(); updateTracks();
    flash(up(presetsOf(e)[k].name) + (presetsOf(e)[k].category ? ' · ' + up(presetsOf(e)[k].category) : ''));
  }
  /// The preset an engine starts from: its first, or the first matching S.presetHint (e.g. /bass/i for a bass line).
  function firstPreset(e) {
    const list = presetsOf(e), h = S.presetHint;
    const k = h ? list.findIndex((p) => h.test(p.category || '') || h.test(p.name)) : -1;
    return k >= 0 ? k : 0;
  }
  function presetsChanged() {
    if (isPlugin) post({ type: 'uiState', presets: S.presets });
    saveSoon();
  }
  function stepPreset(dir) {
    const t = S.track, e = plain(mi(t, MIX.Engine)), n = presetsOf(e).length; if (!n) return;
    const k = currentPreset(t);
    applyPreset(t, e, k < 0 ? (dir > 0 ? 0 : n - 1) : (k + dir + n) % n);
  }
  function presetMenu(refresh) {
    const menu = $('#sceneMenu'), t = S.track, e = plain(mi(t, MIX.Engine)), list = presetsOf(e);
    if (!refresh && !menu.hidden && menu.dataset.kind === 'preset') { menu.hidden = true; return; }
    if (!list.length) return;
    const cur = currentPreset(t), top = menu.scrollTop;
    menu.innerHTML = ''; menu.dataset.kind = 'preset';
    const cats = [];
    list.forEach((p) => { if (!cats.includes(p.category || '')) cats.push(p.category || ''); });
    for (const c of cats) {
      if (c) menu.append(el('div', 'mhead', up(c)));
      list.forEach((p, k) => {
        if ((p.category || '') !== c) return;
        const b = el('button', k === cur ? 'on' : null); b.append(document.createTextNode(up(p.name)), el('small', null, p.description || ''));
        b.addEventListener('click', (ev) => { ev.stopPropagation(); applyPreset(t, e, k); presetMenu(true); });
        menu.append(b);
      });
    }
    // previous / next (also ‹ › on the path line, and ← → while this menu is open)
    const nav = el('div', 'mnav'), pv = el('button', null, '‹ PREVIOUS'), nx = el('button', null, 'NEXT ›');
    pv.addEventListener('click', (ev) => { ev.stopPropagation(); stepPreset(-1); presetMenu(true); });
    nx.addEventListener('click', (ev) => { ev.stopPropagation(); stepPreset(1); presetMenu(true); });
    nav.append(pv, nx);
    menu.append(nav);
    menu.hidden = false;
    if (refresh) menu.scrollTop = top;
    else { const on = menu.querySelector('button.on'); if (on) on.scrollIntoView({ block: 'nearest' }); }
  }
  function engineHasLayer() { const [f, n] = engineRange(S.track); return range(f, n).some((i) => S.P[i].primary != null); }
  function setLayer(detail) { S.detail = detail; S.bank.voix = 0; buildPage(); }

  // ---- steps row (16 pads): pattern on Séquence/Voix, functions elsewhere
  function buildSteps() {
    const box = $('#steps');
    if (!S.steps) {
      box.innerHTML = ''; S.steps = [];
      for (let k = 0; k < 16; k++) {
        const w = el('div', 'step'), lab = el('span'), pad = padButton('Step ' + (k + 1));
        w.append(lab, pad); box.append(w);
        pad.addEventListener('click', () => { const f = S.stepDefs && S.stepDefs[k]; if (f && f.act) f.act(); });
        // momentary pads (notes on the BOW page)
        pad.addEventListener('pointerdown', (e) => { const f = S.stepDefs && S.stepDefs[k]; if (f && f.down) { pad.setPointerCapture(e.pointerId); f.down(); pad.classList.add('on'); } });
        const upFn = () => { const f = S.stepDefs && S.stepDefs[k]; if (f && f.up) { f.up(); pad.classList.remove('on'); } };
        pad.addEventListener('pointerup', upFn); pad.addEventListener('pointercancel', upFn);
        S.steps.push({ w, lab, pad });
      }
    }
    updateSteps();
  }
  function headsSet(i) { return new Set((choiceName(i).match(/\d/g) || []).map(Number)); }
  function stepDefsFor() {
    const blank = { label: '', blank: true };
    if (S.page === 'effets') {
      const heads = pid('fx.echo.heads'), tog = (id, label) => { const i = pid(id); return i < 0 ? blank : { label, on: plain(i) > 0.5, act: () => { setPlain(i, plain(i) > 0.5 ? 0 : 1); touch(i); } }; };
      const head = (h) => ({ label: 'HEAD ' + h, on: heads >= 0 && headsSet(heads).has(h), act: () => {
        const cur = headsSet(heads); if (cur.has(h)) { if (cur.size > 1) cur.delete(h); } else cur.add(h);
        const want = [...cur].sort().join('+'), idx = S.P[heads].choices.findIndex((c) => (c.match(/\d/g) || []).sort().join('+') === want);
        if (idx >= 0) { setPlain(heads, idx); touch(heads); } } });
      const vs = pid('fx.echo.varispeed'), vsp = (v, label) => ({ label, on: vs >= 0 && Math.abs(plain(vs) - v) < 0.01, act: () => { setPlain(vs, v); touch(vs); } });
      return [head(1), head(2), head(3), tog('fx.echo.sync', 'SYNC'), tog('fx.echo.motor', 'MOTOR'), tog('fx.echo.loop', 'LOOP'), tog('fx.echo.freeze', 'FREEZE'), tog('fx.echo.reverse', 'REVERSE'),
        vsp(-12, '×½'), vsp(0, '×1'), vsp(12, '×2'), blank, tog('fx.rev.freeze', 'VERB FRZ'), blank, blank, { label: 'ALL OFF', act: () => post({ type: 'allOff' }) }];
    }
    if (S.page === 'modulation') {
      const f = S.L.lfo[S.lfo], shape = f, sync = f + 1, div = f + 3;
      const shapes = S.P[shape].choices.slice(0, 8).map((c, k) => ({ label: up(tr(c)).slice(0, 9), on: plain(shape) === k, act: () => { setPlain(shape, k); touch(shape); } }));
      const want = ['16 mes.', '8 mes.', '4 mes.', '2 mes.', '1 mes.', '1/2', '1/4', '1/8'];
      const ch = S.P[div].choices.map((c) => c.toLowerCase());
      const divs = want.map((w, k) => { let idx = ch.indexOf(w); if (idx < 0) idx = Math.min(k, ch.length - 1);
        return { label: up(tr(S.P[div].choices[idx])), on: plain(sync) > 0.5 && plain(div) === idx, act: () => { setPlain(sync, 1); setPlain(div, idx); touch(div); } }; });
      while (shapes.length < 8) shapes.push(blank);
      return [...shapes, ...divs];
    }
    if (S.page === 'mix') {
      const mutes = range(0, 6).map((t) => { const i = si(t, SEQ.Mute); return { label: 'MUTE ' + (t + 1), on: plain(i) > 0.5, act: () => { setPlain(i, plain(i) > 0.5 ? 0 : 1); touch(i); } }; });
      const bass = range(0, 6).map((t) => (t === S.track ? blank : { label: 'BASS → ' + (t + 1), act: () => { post({ type: 'bass', src: S.track, dst: t }); flash('BASS FROM T' + (S.track + 1) + ' → T' + (t + 1)); } }));
      return [...mutes, ...bass, blank, blank, blank, { label: 'ALL OFF', act: () => post({ type: 'allOff' }) }];
    }
    if (S.page === 'midi') {
      const DEST = ['INT', 'MIDI', 'BOTH'];
      const dests = range(0, 6).map((t) => {
        const i = pid('t' + (t + 1) + '.mix.dest'); if (i < 0) return blank;
        const d = Math.round(plain(i));
        return { label: 'T' + (t + 1) + ' ' + DEST[d], on: d > 0, act: () => { setPlain(i, (d + 1) % 3); touch(i); updateSteps(); midiHint(); } };
      });
      const ck = pid('g.midiclock');
      return [...dests, blank, blank, blank, blank, blank, blank,
        ck < 0 ? blank : { label: 'CLOCK', on: plain(ck) > 0.5, act: () => { setPlain(ck, plain(ck) > 0.5 ? 0 : 1); touch(ck); updateSteps(); } },
        blank, { label: 'OUTPUT', act: () => { const m = curBank().menu; const l = m && m(); if (l) showMenu(l); } },
        { label: 'PANIC', act: () => { post({ type: 'allOff' }); if (window.PNB_MIDI && MO.out) midiPanic(MO.out); flash('ALL NOTES OFF'); } }];
    }
    if (S.page === 'voix') {
      const droning = S.frame ? ((S.frame[60] | 0) >> S.track) & 1 : 0;
      const t = S.track, sc = SCALES[plain(gi(G.Scale))] || SCALES[0], tonic = plain(gi(G.Tonic));
      const base = 12 * (plain(si(t, SEQ.Octave)) + S.bowOct + 1) + tonic;
      const notes = tuningScaleKeys(plain(si(t, SEQ.Octave)) + S.bowOct, 8) || range(0, 8).map((k) => base + 12 * Math.floor(k / sc.length) + sc[k % sc.length]);
      const NAMES = ['C', 'C♯', 'D', 'E♭', 'E', 'F', 'F♯', 'G', 'A♭', 'A', 'B♭', 'B'];
      const notePad = (n) => ({ label: keyLabel(n) || NAMES[((n % 12) + 12) % 12] + (Math.floor(n / 12) - 1), down: () => { post({ type: 'noteOn', t, n, v: 0.75 }); }, up: () => { post({ type: 'noteOff', t, n }); } });
      return [{ label: 'HOLD', on: !!droning, act: () => { post({ type: 'drone', t, on: !droning }); setTimeout(updateSteps, 120); } },
        { label: 'OCT −', act: () => { S.bowOct = Math.max(-3, S.bowOct - 1); updateSteps(); } },
        { label: 'OCT +', act: () => { S.bowOct = Math.min(3, S.bowOct + 1); updateSteps(); } },
        blank, blank, blank, blank, { label: 'ALL OFF', act: () => { post({ type: 'allOff' }); setTimeout(updateSteps, 120); } },
        ...notes.map(notePad)];
    }
    return null;  // pattern view
  }
  function updateSteps() {
    if (!S.steps) return;
    S.stepDefs = stepDefsFor();
    $('#stepsLabel').textContent = S.stepDefs ? { effets: 'TAPE & REVERB FUNCTIONS', modulation: 'LFO ' + (S.lfo + 1) + ' SHAPE & DIVISION', mix: 'MUTES · BASS EXTRACTION', midi: 'EACH TRACK: INTERNAL SOUND, MIDI, OR BOTH · CLOCK · OUTPUT', voix: 'TRY THE SOUND · HOLD = THE CHORD RINGS · OCTAVE · SCALE NOTES' }[S.page] : 'STEPS';
    if (S.stepDefs) {
      S.steps.forEach((s, k) => {
        const d = S.stepDefs[k];
        s.lab.textContent = d.label; s.w.className = 'step' + (d.on ? ' on' : '') + (d.blank ? ' blank' : '');
        s.pad.className = 'pad' + (d.on ? ' on' : ''); s.pad.setAttribute('aria-label', d.label || 'unused');
      });
    } else updatePattern();
  }
  function updatePattern() {
    const f = S.frame, t = S.track;
    const o = 8 + t * 8, step = f ? f[o] : -1, len = f ? Math.max(1, Math.min(64, f[o + 1] | 0)) : 16;
    const lo = f ? f[o + 5] >>> 0 : 0, mid = f ? f[o + 6] >>> 0 : 0, hi = f ? f[o + 7] >>> 0 : 0;
    const bit = (s) => (s < 24 ? (lo >>> s) & 1 : s < 48 ? (mid >>> (s - 24)) & 1 : (hi >>> (s - 48)) & 1);
    const page0 = step >= 0 ? Math.floor(step / 16) * 16 : 0;
    S.steps.forEach((s, k) => {
      const st = page0 + k, inside = st < len, hit = inside && bit(st), cur = inside && st === step;
      setText(s.lab, inside ? String(st + 1) : '');
      setCls(s.w, 'step' + (hit || cur ? ' on' : '') + (inside ? '' : ' blank'));
      setCls(s.pad, 'pad' + (cur ? ' play' : hit ? ' on' : ''));
    });
  }

  // ======================================================================= OLED bodies
  function canvas(parent, x, y, w, h) {
    const c = el('canvas'), r = Math.min(2, Math.max(1, (window.devicePixelRatio || 1) * (S.scale || 1)));
    c.width = Math.round(w * r); c.height = Math.round(h * r); c.style.left = x + 'px'; c.style.top = y + 'px'; c.style.width = w + 'px'; c.style.height = h + 'px';
    const g = c.getContext('2d'); g.scale(r, r); parent.append(c);
    return { c, g, w, h };
  }
  function abs(parent, cls, x, y, w, h) {
    const d = el('div', 'abs' + (cls ? ' ' + cls : '')); d.style.left = x + 'px'; d.style.top = y + 'px';
    if (w != null) d.style.width = w + 'px'; if (h != null) d.style.height = h + 'px'; parent.append(d); return d;
  }
  function buildBody() {
    const body = $('#oBody'); body.innerHTML = '';
    const H = body.clientHeight || 196, W = body.clientWidth || 880, wide = W >= 640;
    const B = (S.body = { page: S.page, H, W });
    const column = (x, w) => { const r = abs(body, '', x, 0, w); r.style.display = 'flex'; r.style.flexDirection = 'column'; r.style.gap = '6px'; if (!wide && x >= W) r.hidden = true; return r; };
    if (S.page === 'voix' && engId(plain(mi(S.track, MIX.Engine))) === 'strings') {
      B.pad = canvas(body, 0, 0, W, H);
      B.pad.c.style.touchAction = 'none'; B.pad.c.style.cursor = 'crosshair';
      B.hint = abs(body, 'lbl', 0, H - 16, W); B.hint.style.textAlign = 'center';
      attachBowPad(B.pad);
    } else if (S.page === 'voix') {
      const ww = wide ? Math.round(W * 0.59) : W;
      B.wf = canvas(body, 0, 0, ww, H);
      const r = column(wide ? ww + 28 : W, wide ? W - ww - 28 : 0);
      B.tLbl = el('div', 'lbl', 'LAST TOUCHED'); B.tBig = el('div', 'big'); B.tBar = el('div', 'bar'); B.tBarI = el('i'); B.tBar.append(B.tBarI);
      B.tMod = el('div', 'lbl'); B.cLbl = el('div', 'lbl'); B.cGrid = el('div', 'ogrid'); B.cGrid.style.gridTemplateColumns = 'repeat(2, minmax(0, 1fr))';
      r.append(B.tLbl, B.tBig, B.tBar, B.tMod, B.cLbl, B.cGrid);
    } else if (S.page === 'sequence') {
      const os = Math.min(H, wide ? 200 : Math.min(160, W * 0.42));
      B.orbit = canvas(body, 0, 0, os, os);
      const l = abs(body, 'olist', os + 22, 0, 150); if (!wide) l.hidden = true;
      l.append(el('div', 'lbl', 'PATTERN (THIS TRACK)'));
      B.algos = (S.P[si(S.track, SEQ.Algo)].choices || []).map((c, k) => {
        const b = el('button', 'oitem', up(tr(c))); b.addEventListener('click', () => { setPlain(si(S.track, SEQ.Algo), k); touch(si(S.track, SEQ.Algo)); }); l.append(b); return b; });
      const rx = wide ? os + 22 + 150 + 24 : os + 16;
      B.rollLbl = abs(body, 'lbl', rx, 0, W - rx); B.rollLbl.style.display = 'flex'; B.rollLbl.style.justifyContent = 'space-between';
      B.roll = canvas(body, rx, 18, W - rx, H - 20);
    } else if (S.page === 'effets') {
      const rw = wide ? Math.round(Math.min(400, W * 0.45)) : Math.round(W * 0.44);
      B.reels = canvas(body, 0, 0, rw, H);
      const r = column(rw + 20, W - rw - 20);
      B.sBig = el('div', 'big'); B.sInfo = el('div', 'lbl'); B.sLbl = el('div', 'lbl', 'TAPE SPEED');
      r.append(B.sBig, B.sInfo, B.sLbl);
      B.speed = canvas(r, 0, 0, W - rw - 20, wide ? 48 : 30); B.speed.c.style.position = 'relative';
      B.vLbl = el('div', 'lbl'); r.append(B.vLbl);
      B.verb = canvas(r, 0, 0, W - rw - 20, wide ? 40 : 26); B.verb.c.style.position = 'relative';
      if (!wide) { B.sInfo.hidden = true; B.sLbl.hidden = true; B.vLbl.hidden = true; }
    } else if (S.page === 'modulation') {
      const lw = wide ? Math.round(W * 0.61) : W;
      B.lHead = abs(body, '', 0, 0, lw); B.lHead.style.display = 'flex'; B.lHead.style.justifyContent = 'space-between';
      B.lfo = canvas(body, 0, 20, lw, H - 44);
      B.lArm = abs(body, '', 0, H - 18, lw); B.lArm.style.fontWeight = '700'; B.lArm.style.letterSpacing = '1.5px';
      B.dests = abs(body, 'olist', lw + 26, 0, Math.max(0, W - lw - 26)); if (!wide) B.dests.hidden = true;
    } else if (S.page === 'midi') {
      B.midi = canvas(body, 0, 0, W, H);
    } else {
      B.mix = canvas(body, 0, 0, W, H);
    }
    updateBodyStatic(); renderBodyForPage();
  }
  // parts of the screen that only change with parameters
  function updateBodyStatic() {
    const B = S.body; if (!B) return;
    if (B.page === 'voix' && B.tBig) {
      const ti = S.touch ? S.touch.i : curBank().items[0];
      if (ti != null && ti >= 0) {
        B.tBig.innerHTML = ''; B.tBig.append(document.createTextNode(pname(ti) + ' '), el('em', null, fmtVal(ti, plain(ti))));
        B.tBarI.style.width = (S.norm[ti] * 100).toFixed(1) + '%';
        const mods = []; S.mods.forEach((m, k) => { if (m.has(ti)) mods.push('LFO ' + (k + 1) + ' ' + (m.get(ti) > 0 ? '+' : '−') + Math.round(Math.abs(m.get(ti)) * 100) + ' %'); });
        const routes = S.L.macros ? S.L.macros.filter(([m]) => m === ti) : [];
        B.tMod.textContent = routes.length ? 'MOVES  ' + routes.map(([, tg, d]) => pname(tg) + ' ' + (d > 0 ? '+' : '−') + Math.round(Math.abs(d) * 100)).join(' · ')
          : mods.length ? '■ ' + mods.join(' · ') : (S.P[ti].mod ? 'NOT MODULATED' : 'NOT MODULATABLE');
      }
      const [f, n] = engineRange(S.track);
      const ci = range(f, n).find((i) => S.P[i].type === 2);
      B.cGrid.innerHTML = '';
      if (ci != null) {
        B.cLbl.textContent = pname(ci);
        S.P[ci].choices.slice(0, 12).forEach((c, k) => {
          const b = el('button', 'oitem' + (plain(ci) === k ? ' on' : ''), up(tr(c)));
          b.style.fontSize = '9.5px'; b.addEventListener('click', () => { setPlain(ci, k); touch(ci); }); B.cGrid.append(b);
        });
      } else B.cLbl.textContent = '';
    } else if (B.page === 'sequence') {
      const a = plain(si(S.track, SEQ.Algo)); B.algos.forEach((b, k) => b.classList.toggle('on', k === a));
    } else if (B.page === 'modulation') {
      const f = S.L.lfo[S.lfo];
      B.lHead.innerHTML = '';
      const h = el('b', null, 'LFO ' + (S.lfo + 1) + '  ' + up(choiceEn(f))); h.style.color = LFOC[S.lfo];
      const sync = plain(f + 1) > 0.5;
      B.lHead.append(h, el('span', 'lbl', (sync ? 'SYNC ' + up(tr(choiceName(f + 3))) : 'FREE ' + fmtVal(f + 2, plain(f + 2))) + '  ·  DEPTH ' + fmtVal(f + 4, plain(f + 4))));
      B.lArm.textContent = S.armed ? '●  ARMED  ·  TURN ANY ENCODER, ON ANY PAGE' : 'CLICK AN LFO PAD TO ARM IT';
      B.lArm.style.color = S.armed ? 'var(--led)' : 'var(--oled-dim)';
      B.dests.innerHTML = '';
      const m = S.mods[S.lfo];
      B.dests.append(el('div', 'lbl', 'DESTINATIONS  ' + m.size + ' / 12'));
      [...m.entries()].slice(0, 6).forEach(([i, a]) => {
        const row = el('div', 'dest'), d = S.P[i];
        const bar = el('div', 'dbar'), fill = el('i');
        fill.style.background = LFOC[S.lfo]; fill.style.left = (a > 0 ? 45 : 45 - Math.abs(a) * 45) + 'px'; fill.style.width = (Math.abs(a) * 45) + 'px'; bar.append(fill);
        const x = el('button', null, '×'); x.setAttribute('aria-label', 'Remove'); x.addEventListener('click', () => setMod(S.lfo, i, 0));
        row.append(el('span', null, d.page + ' · ' + pname(i)), bar, el('span', null, (a > 0 ? '+' : '−') + Math.round(Math.abs(a) * 100) + '%'), x);
        B.dests.append(row);
      });
      if (m.size > 6) B.dests.append(el('div', 'lbl', '+ ' + (m.size - 6) + ' MORE'));
    } else if (B.page === 'effets') {
      const rt = pid('fx.rev.time'), sh = pid('fx.rev.shimmer');
      B.vLbl.textContent = 'CLOUDS REVERB  ·  TIME ' + fmtVal(rt, plain(rt)) + '  ·  SHIMMER ' + fmtVal(sh, plain(sh));
    }
  }

  // ---- per-frame drawing
  const INK = '#d2f3fb', DIM = '#4f8290', GRID = '#17343c', LED = '#ff7a2e';
  function renderBodyForPage() {
    const B = S.body; if (!B) return;
    if (B.page === 'voix') { if (B.pad) drawBow(B); else drawWaterfall(B.wf); }
    else if (B.page === 'sequence') { drawOrbit(B.orbit); drawRoll(B.roll, B.rollLbl); }
    else if (B.page === 'effets') drawTape(B);
    else if (B.page === 'modulation') drawLfo(B.lfo);
    else if (B.page === 'midi') drawMidi(B.midi);
    else drawMix(B.mix);
  }
  function drawWaterfall({ g, w, h }) {
    g.clearRect(0, 0, w, h);
    const rows = S.wf, N = rows.length;
    const peak = rows.length ? rows[rows.length - 1].reduce((m, v) => Math.max(m, Math.abs(v)), 0) : 0;
    const target = peak > 2e-4 ? clamp(0.9 / peak, 1, 60) : S.wfGain;
    S.wfGain += (target - S.wfGain) * (target < S.wfGain ? 0.3 : 0.05);
    const A = 15 * S.wfGain, XW = Math.max(120, w - 90);
    const pt = (r, x, v) => [14 + x * XW + r * 5, h - 30 - r * 9.6 - clamp(v * A, -22, 22)];
    g.lineWidth = 0.6; g.strokeStyle = 'rgba(47,104,120,.55)';
    for (let x = 0; x <= 256; x += 16) {
      g.beginPath();
      for (let j = 0; j < N; j++) { const r = N - 1 - j; const v = rows[j][Math.min(255, x)] || 0; const [px, py] = pt(r, x / 256, v); j ? g.lineTo(px, py) : g.moveTo(px, py); }
      g.stroke();
    }
    for (let j = 0; j < N; j++) {
      const r = N - 1 - j, arr = rows[j];
      g.strokeStyle = r === 0 ? INK : `rgba(143,227,245,${Math.max(0.12, 0.7 - r * 0.045).toFixed(2)})`; g.lineWidth = r === 0 ? 1.5 : 0.8;
      g.beginPath();
      for (let x = 0; x < 256; x += 2) { const [px, py] = pt(r, x / 256, arr[x]); x ? g.lineTo(px, py) : g.moveTo(px, py); }
      g.stroke();
    }
    if (!N) { g.fillStyle = DIM; g.fillText('…', 16, h / 2); }
  }
  function drawOrbit({ g, w, h }) {
    g.clearRect(0, 0, w, h);
    const f = S.frame; if (!f) return;
    const c = w / 2, R = [0.46, 0.39, 0.32, 0.25, 0.18, 0.11].map((k) => k * w);
    for (let t = 0; t < 6; t++) {
      const o = 8 + t * 8, step = f[o], len = Math.max(1, Math.min(64, f[o + 1] | 0));
      const lo = f[o + 5] >>> 0, mid = f[o + 6] >>> 0, hi = f[o + 7] >>> 0;
      const bit = (s) => (s < 24 ? (lo >>> s) & 1 : s < 48 ? (mid >>> (s - 24)) & 1 : (hi >>> (s - 48)) & 1);
      const sel = t === S.track, muted = plain(si(t, SEQ.Mute)) > 0.5;
      for (let s = 0; s < len; s++) {
        const a = 2 * Math.PI * s / len - Math.PI / 2, hit = bit(s), cur = s === step;
        const d = cur ? 7 : hit ? (sel ? 6 : 5) : 2.5;
        g.fillStyle = cur && !muted ? LED : hit ? (muted ? GRID : sel ? INK : DIM) : GRID;
        g.fillRect(c + R[t] * Math.cos(a) - d / 2, c + R[t] * Math.sin(a) - d / 2, d, d);
      }
    }
  }
  const NOTE = ['C', 'C♯', 'D', 'E♭', 'E', 'F', 'F♯', 'G', 'A♭', 'A', 'B♭', 'B'];
  const noteName = (n) => NOTE[((n % 12) + 12) % 12] + (Math.floor(n / 12) - 1);
  function drawRoll({ g, w, h }, lbl) {
    g.clearRect(0, 0, w, h);
    const f = S.frame; if (!f) return;
    const bpb = parseInt(choiceName(gi(G.Bpb)), 10) || 4, span = bpb * 2;
    const notes = [];
    for (let k = 0; k < FR.nNotes; k++) {
      const o = FR.notes + k * 4, st = f[o], en = f[o + 1], n = f[o + 2];
      if (!n || st < -span - 2) continue;
      notes.push([st, Math.min(en, 0.05), n, f[o + 3]]);
    }
    let lo = 127, hi = 0; notes.forEach((x) => { lo = Math.min(lo, x[2]); hi = Math.max(hi, x[2]); });
    if (lo > hi) { lo = 48; hi = 72; }
    lo -= 2; hi += 2; if (hi - lo < 14) { const m = (hi + lo) / 2; lo = m - 7; hi = m + 7; }
    const X = (b) => (1 + b / span) * w, Y = (n) => h - 4 - ((n - lo) / (hi - lo)) * (h - 10);
    const beat = f[2];
    g.strokeStyle = '#0b1a1e'; g.lineWidth = 1;
    for (let b = -Math.ceil(span); b <= 0; b++) {
      const bb = Math.floor(beat) + b - beat, x = X(bb);
      g.strokeStyle = (Math.floor(beat) + b) % bpb === 0 ? GRID : '#0b1a1e';
      g.beginPath(); g.moveTo(x + 0.5, 0); g.lineTo(x + 0.5, h); g.stroke();
    }
    notes.forEach(([st, en, n, v], k) => {
      const x0 = X(Math.max(st, -span)), x1 = Math.max(x0 + 3, X(en));
      g.fillStyle = k === 0 && en > -0.02 ? LED : `rgba(210,243,251,${(0.45 + 0.55 * v).toFixed(2)})`;
      g.fillRect(x0, Y(n) - 3, x1 - x0 - 1, 6);
    });
    g.fillStyle = LED; g.fillRect(w - 2, 0, 2, h);
    const rng = notes.length ? noteName(Math.round(lo + 2)) + ' – ' + noteName(Math.round(hi - 2)) : 'SILENCE';
    if (lbl.__r !== rng || lbl.__t !== S.track) {
      lbl.__r = rng; lbl.__t = S.track; lbl.innerHTML = '';
      lbl.append(el('span', null, 'T' + (S.track + 1) + '  ·  LAST 2 BARS'), el('span', null, rng));
    }
  }
  function drawTape(B) {
    const f = S.frame, R = B.reels; R.g.clearRect(0, 0, R.w, R.h);
    const k = R.w / 400, g = R.g, w = 400, h = R.h / k;
    g.save(); g.scale(k, k);
    const speed = f ? f[56] : 0;
    S.reel[0] += speed * 0.11; S.reel[1] += speed * 0.11 * 1.25;
    const reel = (cx, cy, pack, ang) => {
      g.strokeStyle = '#5b8f9c'; g.lineWidth = 1.2; g.beginPath(); g.arc(cx, cy, 76, 0, 7); g.stroke();
      g.strokeStyle = '#1f4a55'; g.lineWidth = pack; g.beginPath(); g.arc(cx, cy, 22 + pack / 2, 0, 7); g.stroke();
      g.strokeStyle = '#8fe3f5'; g.lineWidth = 1.5; g.beginPath(); g.arc(cx, cy, 11, 0, 7); g.stroke();
      g.lineWidth = 2;
      for (let k = 0; k < 3; k++) { const a = ang + k * 2.0944; g.beginPath(); g.moveTo(cx + 12 * Math.cos(a), cy + 12 * Math.sin(a)); g.lineTo(cx + 22 * Math.cos(a), cy + 22 * Math.sin(a)); g.stroke(); }
    };
    const cy = Math.min(88, h / 2 - 8);
    reel(95, cy, 44, S.reel[0]); reel(305, cy, 22, S.reel[1]);
    g.strokeStyle = '#8fe3f5'; g.lineWidth = 1.5; g.beginPath();
    g.moveTo(26, cy + 26); g.quadraticCurveTo(44, h - 6, 110, h - 8); g.lineTo(290, h - 8); g.quadraticCurveTo(350, h - 8, 362, cy + 36); g.stroke();
    const hs = headsSet(pid('fx.echo.heads'));
    [1, 2, 3].forEach((k) => { g.fillStyle = hs.has(k) ? LED : GRID; g.fillRect(146 + (k - 1) * 42, h - 15, 22, 14); });
    const loop = f && f[57] > 0.5;
    g.fillStyle = loop ? LED : GRID; g.font = '700 10px "JetBrains Mono"'; g.fillText(loop ? '● LOOP' : '○ LOOP', 172, 16);
    g.restore();
    // speed readout + history
    const motor = plain(pid('fx.echo.motor')) > 0.5;
    const last = S.speedHist.length > 8 ? S.speedHist[S.speedHist.length - 8] : speed;
    const st = !motor ? (Math.abs(speed) < 0.01 ? 'STOPPED' : '▼ STOPPING') : speed < last - 0.004 ? '▼ SLOWING' : speed > last + 0.004 ? '▲ SPEEDING UP' : speed < 0 ? 'REVERSE' : 'NOMINAL';
    const big = Math.abs(speed).toFixed(2) + '× |' + st;
    if (B.sBig.__t !== big) { B.sBig.__t = big; B.sBig.innerHTML = ''; B.sBig.append(document.createTextNode(Math.abs(speed).toFixed(2) + '× '), el('em', null, st)); }
    const ti = pid('fx.echo.time'), fb = pid('fx.echo.feedback'), sy = pid('fx.echo.sync'), dv = pid('fx.echo.division');
    setText(B.sInfo, 'TIME ' + (plain(sy) > 0.5 ? choiceName(dv) : fmtVal(ti, plain(ti))) + '  ·  FEEDBACK ' + fmtVal(fb, plain(fb)) + '  ·  HEADS ' + choiceName(pid('fx.echo.heads')));
    const sp = B.speed; sp.g.clearRect(0, 0, sp.w, sp.h);
    sp.g.strokeStyle = GRID; sp.g.beginPath(); sp.g.moveTo(0, 8.5); sp.g.lineTo(sp.w, 8.5); sp.g.stroke();
    sp.g.strokeStyle = INK; sp.g.lineWidth = 1.5; sp.g.beginPath();
    const n = S.speedHist.length;
    S.speedHist.forEach((v, k) => { const x = sp.w - (n - 1 - k) * (sp.w / 220), y = 8 + clamp(1 - Math.abs(v), -0.2, 1) * (sp.h - 12); k ? sp.g.lineTo(x, y) : sp.g.moveTo(x, y); });
    sp.g.stroke();
    // reverb envelope from its Temps
    const vb = B.verb, t = plain(pid('fx.rev.time'));
    const pts = [[0, 1.35], [50, 3.7], [85, 15], [100, 89]];
    let rt = 1.35; for (let k = 1; k < pts.length; k++) if (t <= pts[k][0]) { const [a0, r0] = pts[k - 1], [a1, r1] = pts[k]; rt = r0 * Math.pow(r1 / r0, (t - a0) / (a1 - a0)); break; }
    vb.g.clearRect(0, 0, vb.w, vb.h); vb.g.strokeStyle = '#5b8f9c'; vb.g.lineWidth = 1; vb.g.beginPath();
    const win = Math.max(4, Math.min(30, rt * 1.2));
    for (let x = 2; x < vb.w; x += 3) { const ts = x / vb.w * win, a = Math.exp(-6.9 * ts / rt) * (0.55 + 0.45 * Math.abs(Math.sin(x * 0.9) * Math.sin(x * 0.37))); vb.g.moveTo(x, vb.h / 2 - a * (vb.h / 2 - 1)); vb.g.lineTo(x, vb.h / 2 + a * (vb.h / 2 - 1)); }
    vb.g.stroke();
    vb.g.fillStyle = DIM; vb.g.font = '10px "JetBrains Mono"'; vb.g.fillText('RT60 ≈ ' + rt.toFixed(1) + ' s', vb.w - 110, 11);
  }
  function drawLfo({ g, w, h }) {
    g.clearRect(0, 0, w, h);
    g.strokeStyle = GRID; g.beginPath(); g.moveTo(0, h / 2 + 0.5); g.lineTo(w, h / 2 + 0.5); g.stroke();
    const hist = S.lfoHist[S.lfo], n = hist.length;
    g.strokeStyle = LFOC[S.lfo]; g.lineWidth = 2; g.beginPath();
    hist.forEach((v, k) => { const x = w - (n - 1 - k) * (w / 240), y = h / 2 - v * (h / 2 - 6); k ? g.lineTo(x, y) : g.moveTo(x, y); });
    g.stroke();
    if (n) { g.fillStyle = INK; g.beginPath(); g.arc(w - 3, h / 2 - hist[n - 1] * (h / 2 - 6), 4.5, 0, 7); g.fill(); }
  }
  // MIDI page: one row per track — engine, destination, channel, last note, activity
  const NOTE_NAMES = ['C', 'C♯', 'D', 'E♭', 'E', 'F', 'F♯', 'G', 'A♭', 'A', 'B♭', 'B'];
  function drawMidi({ g, w, h }) {
    g.clearRect(0, 0, w, h);
    const f = S.frame, rh = Math.min(26, (h - 22) / 6), wide = w >= 640;
    const cx = wide ? [8, 60, 250, 370, 450, 560] : [4, 40, 150, 220, 270, 330];
    g.font = '700 9.5px "JetBrains Mono"'; g.fillStyle = DIM;
    ['', 'ENGINE', 'TO', 'CH', 'NOTE', wide ? 'ACTIVITY' : ''].forEach((t, k) => g.fillText(t, cx[k], 11));
    g.font = '700 11.5px "JetBrains Mono"';
    for (let t = 0; t < 6; t++) {
      const y = 22 + t * rh + rh * 0.62, pre = 't' + (t + 1) + '.mix.';
      const di = pid(pre + 'dest'), ci = pid(pre + 'chan');
      const d = di >= 0 ? Math.round(plain(di)) : 0, sel = t === S.track, muted = plain(si(t, SEQ.Mute)) > 0.5;
      if (sel) { g.fillStyle = 'rgba(120,200,220,.06)'; g.fillRect(0, 22 + t * rh, w, rh); }
      g.fillStyle = sel ? LED : INK; g.fillText('T' + (t + 1), cx[0], y);
      g.fillStyle = muted ? DIM : INK; g.fillText(up(engName(choiceName(mi(t, MIX.Engine)))).slice(0, wide ? 20 : 11), cx[1], y);
      g.fillStyle = d ? LED : DIM; g.fillText(['INTERNAL', 'MIDI', 'BOTH'][d] || '', cx[2], y);
      g.fillStyle = d ? INK : DIM; g.fillText(ci >= 0 ? String(Math.round(plain(ci))) : '', cx[3], y);
      const a = f ? f[8 + t * 8 + 2] : 0, pitch = f ? f[8 + t * 8 + 4] : 0;
      if (f && pitch > 0) {
        const n = Math.round(pitch), c = Math.round((pitch - n) * 100);
        g.fillStyle = a > 0.05 ? INK : DIM; g.fillText(NOTE_NAMES[((n % 12) + 12) % 12] + (Math.floor(n / 12) - 1) + (c ? (c > 0 ? '+' : '') + c + '¢' : ''), cx[4], y);
      }
      if (wide) {
        const bw = Math.max(40, w - cx[5] - 16);
        g.fillStyle = GRID; g.fillRect(cx[5], y - 7, bw, 6);
        g.fillStyle = muted ? DIM : d ? LED : INK; g.fillRect(cx[5], y - 7, bw * clamp(a, 0, 1), 6);
      }
    }
  }
  function midiHint() {
    if (isPlugin) return;
    const used = range(0, 6).some((t) => { const i = pid('t' + (t + 1) + '.mix.dest'); return i >= 0 && plain(i) > 0; });
    if (used && !MO.out) flash(window.PNB_MIDI && window.PNB_MIDI.supported() ? 'NOW CHOOSE A MIDI OUTPUT: PRESS OUTPUT' : 'NO WEB MIDI IN THIS BROWSER: USE CHROME OR EDGE, OR THE PLUGIN');
  }
  function drawMix({ g, w, h }) {
    g.clearRect(0, 0, w, h);
    const f = S.frame, cols = 8, cw = w / cols;
    g.font = '700 10.5px "JetBrains Mono"'; g.textAlign = 'center';
    for (let k = 0; k < cols; k++) {
      const x = k * cw + cw / 2, top = 6, bot = h - 34;
      const isTrack = k < 6;
      const lvl = isTrack ? mi(k, MIX.Level) : gi(k === 6 ? G.EchoRet : G.RevRet);
      const meter = isTrack && f ? f[8 + k * 8 + 3] : 0;
      const mdb = meter > 1e-5 ? 20 * Math.log10(meter) : -90, mh = clamp((mdb + 60) / 66, 0, 1);
      g.strokeStyle = GRID; g.strokeRect(x - 11.5, top + 0.5, 23, bot - top);
      if (isTrack) { const gr = g.createLinearGradient(0, bot, 0, top); gr.addColorStop(0, '#3fd6b4'); gr.addColorStop(1, INK); g.fillStyle = gr; g.fillRect(x - 11, bot - mh * (bot - top), 22, mh * (bot - top)); }
      const fy = bot - S.norm[lvl] * (bot - top);
      g.fillStyle = LED; g.fillRect(x - 19, fy - 1, 38, 2);
      const sel = isTrack && k === S.track, muted = isTrack && plain(si(k, SEQ.Mute)) > 0.5;
      g.fillStyle = sel ? LED : muted ? DIM : INK;
      g.fillText(isTrack ? 'T' + (k + 1) : k === 6 ? 'ECHO' : 'VERB', x, h - 19);
      g.fillStyle = DIM; g.fillText(muted ? 'MUTED' : fmtVal(lvl, plain(lvl)), x, h - 4);
    }
    g.textAlign = 'start';
  }

  // ---- BOW page: rub the screen. Horizontal speed = bow speed, height = contact point, pen pressure = force.
  function bowSend(force) {
    const b = S.bow, now = performance.now();
    if (!force && now - b.sent < 16) return;
    b.sent = now;
    post({ type: 'bow', t: S.track, active: b.active, speed: b.speed, pos: b.pos, pressure: b.pressure });
  }
  // the hand on the strings engine (engine id 'strings'): its bow force / pressure parameter when it has one
  const bowParam = (name) => pid('t' + (S.track + 1) + '.' + engId(plain(mi(S.track, MIX.Engine))) + '.' + name);
  function defaultForce() { const i = [bowParam('force'), bowParam('pressure')].find((j) => j >= 0); return i != null ? S.norm[i] : 0.5; }
  function attachBowPad({ c }) {
    const b = S.bow;
    const at = (e) => { const r = c.getBoundingClientRect(); return [(e.clientX - r.left) / r.width, (e.clientY - r.top) / r.height]; };
    c.addEventListener('pointerdown', (e) => {
      e.preventDefault(); c.setPointerCapture(e.pointerId);
      const [x, y] = at(e);
      Object.assign(b, { active: true, x, y, t: performance.now(), speed: 0, pos: clamp(y, 0, 1), trail: [[x, y]] });
      b.pressure = e.pointerType === 'pen' && e.pressure > 0 ? e.pressure : defaultForce();
      bowSend(true); bowLoop();
    });
    c.addEventListener('pointermove', (e) => {
      if (!b.active) return;
      const [x, y] = at(e), now = performance.now(), dt = Math.max(1, now - b.t);
      const v = Math.abs(x - b.x) * c.clientWidth / dt;               // CSS px per ms
      const target = Math.pow(clamp(v / 1.4, 0, 1), 0.6);
      b.speed += (target - b.speed) * 0.45;
      b.x = x; b.y = y; b.t = now; b.pos = clamp(y, 0, 1);
      if (e.pointerType === 'pen' && e.pressure > 0) b.pressure = e.pressure;
      b.trail.push([x, y]); if (b.trail.length > 40) b.trail.shift();
      bowSend(false);
    });
    const end = () => { if (!b.active) return; b.active = false; b.speed = 0; bowSend(true); };
    c.addEventListener('pointerup', end); c.addEventListener('pointercancel', end); c.addEventListener('lostpointercapture', end);
  }
  // while the finger rests, the bow slows down (a held, motionless bow does not sound)
  function bowLoop() {
    const b = S.bow; if (!b.active) return;
    if (performance.now() - b.t > 40) { b.speed *= 0.82; if (b.speed < 0.004) b.speed = 0; bowSend(false); }
    requestAnimationFrame(bowLoop);
  }
  function drawBow(B) {
    const { g, w, h } = B.pad, f = S.frame, b = S.bow;
    g.clearRect(0, 0, w, h);
    // the string: the track's live waveform, drawn as a horizontal string
    const mid = h * 0.5, A = Math.min(26, h * 0.14);
    g.strokeStyle = GRID; g.lineWidth = 1; g.beginPath(); g.moveTo(0, mid + 0.5); g.lineTo(w, mid + 0.5); g.stroke();
    if (f) {
      let pk = 0; for (let k = 0; k < 256; k++) pk = Math.max(pk, Math.abs(f[FR.scope + k]));
      // smoothed display gain, capped: a fading note does not turn into magnified noise
      const target = pk > 2e-4 ? Math.min(0.9 / pk, 60) : 0;
      S.bowGain = (S.bowGain || 0) + (target - (S.bowGain || 0)) * (target < (S.bowGain || 0) ? 0.35 : 0.06);
      const gain = S.bowGain;
      g.strokeStyle = INK; g.lineWidth = 1.4; g.beginPath();
      for (let k = 0; k < 256; k += 2) { const x = k / 255 * w, y = mid - clamp(f[FR.scope + k] * gain, -1, 1) * A; k ? g.lineTo(x, y) : g.moveTo(x, y); }
      g.stroke();
    }
    // bridge and fingerboard ends of the contact range
    g.fillStyle = DIM; g.font = '10px "JetBrains Mono"';
    g.fillText('BRIDGE', 8, 14); g.fillText('FINGERBOARD', 8, h - 24);
    // the bow: a band at the contact height, its brightness from the speed, its thickness from the force
    const y = (b.active ? b.pos : 0.4) * (h - 30) + 4, th = 3 + 10 * (b.active ? b.pressure : 0.4);
    g.fillStyle = b.active ? `rgba(255,122,46,${(0.35 + 0.65 * b.speed).toFixed(2)})` : 'rgba(111,151,161,.25)';
    g.fillRect(0, y - th / 2, w, th);
    if (b.active) {
      g.strokeStyle = 'rgba(255,208,168,.55)'; g.lineWidth = 2; g.beginPath();
      b.trail.forEach(([x, yy], k) => { const px = x * w, py = yy * h; k ? g.lineTo(px, py) : g.moveTo(px, py); }); g.stroke();
    }
    // speed and force readouts
    g.fillStyle = INK; g.font = '700 11px "JetBrains Mono"';
    g.fillText('SPEED ' + Math.round(b.speed * 100) + '%   FORCE ' + Math.round((b.active ? b.pressure : defaultForce()) * 100) + '%', w - 250, 14);
    const droning = f ? ((f[60] | 0) >> S.track) & 1 : 0;
    const exi = bowParam('exciter'), bowed = exi < 0 || Math.round(plain(exi)) === 0;
    const hint = S.mode === 'phone' ? (!bowed ? 'PLAY THE NOTE PADS BELOW' : droning ? 'RUB LEFT ↔ RIGHT · UP = BRIDGE' : 'HOLD A NOTE PAD, RUB THE STRING')
      : !bowed ? 'PLAY THE NOTE PADS BELOW · THE STRING SHOWS THE SOUND'
      : droning ? 'YOUR HAND IS THE BOW · RUB LEFT ↔ RIGHT, HIGHER = NEAR THE BRIDGE'
      : 'HOLD CHORD OR A NOTE PAD, THEN RUB THE STRING WITH YOUR FINGER';
    setText(B.hint, hint);
  }

  // ---- chords strip with degrees
  const ROMAN = ['I', '♭II', 'II', '♭III', 'III', 'IV', '♯IV', 'V', '♭VI', 'VI', '♭VII', 'VII'];
  const PC = { C: 0, D: 2, E: 4, F: 5, G: 7, A: 9, B: 11 };
  function degree(name) {
    const m = /^([A-G])([#b♯♭]?)(.*)$/.exec(name || ''); if (!m) return '';
    let pc = PC[m[1]] + (m[2] === '#' || m[2] === '♯' ? 1 : m[2] === 'b' || m[2] === '♭' ? -1 : 0);
    const iv = (((pc - plain(gi(G.Tonic))) % 12) + 12) % 12, rest = m[3];
    const minor = /^m(?!aj)/.test(rest), dim = /^(o|dim|°)/.test(rest);
    const r = ROMAN[iv];
    return (minor || dim ? r.toLowerCase() : r) + (dim ? '°' : '');
  }
  function buildChords() {
    const box = $('#chords'); box.innerHTML = ''; S.ccells = [];
    for (let k = 0; k < 8; k++) { const c = el('div', 'chord'), s = el('span'), b = el('b'); c.append(s, b); box.append(c); S.ccells.push({ c, s, b }); }
  }
  function chordBeats() {
    const bpb = parseInt(choiceName(gi(G.Bpb)), 10) || 4, bars = choiceName(gi(G.Bars));
    const m = /^(\d+)\/(\d+)$/.exec(bars), b = m ? +m[1] / +m[2] : parseFloat(bars) || 1;
    return Math.max(0.25, b * bpb);
  }
  function updateChords() {
    const f = S.frame, cur = f ? f[0] : -1, count = Math.min(8, S.chords.length);
    S.ccells.forEach((x, k) => {
      const name = S.chords[k];
      setCls(x.c, 'chord' + (k < count ? ' used' : '') + (k === cur ? ' on' : ''));
      setText(x.s, name != null ? degree(name) : '');
      setText(x.b, name != null ? name : '');
    });
    // on a phone only the chords in use get a column each; elsewhere eight fixed columns
    const cols = S.mode === 'phone' ? Math.max(1, count) : 8;
    if (S.ccols !== cols) { S.ccols = cols; $('#chords').style.gridTemplateColumns = `repeat(${cols}, minmax(0, 1fr))`; S.ccells.forEach((x, k) => { x.c.hidden = k >= cols; }); }
    const tl = document.querySelector('.timeline'), arrow = $('#arrow');
    const tw = (Math.max(1, count) / cols * 100) + '%';
    if (tl.style.width !== tw) { tl.style.width = tw; S.tlw = 0; }
    if (f && cur >= 0) {
      if (!S.tlw) S.tlw = tl.clientWidth;
      const frac = ((f[2] / chordBeats()) % 1 + 1) % 1;
      arrow.style.transform = `translateX(${(((cur + frac) / Math.max(1, count)) * S.tlw).toFixed(1)}px)`;
      const op = f[58] > 0.5 ? '1' : '0.45'; if (arrow.style.opacity !== op) arrow.style.opacity = op;
    }
  }

  // ======================================================================= frames from the engine
  function onFrame(m) {
    const f = m.frame; S.frame = f;
    if (m.mods && S.watch.length) {
      if (S.modNorm.size > S.watch.length) S.modNorm.clear();
      S.watch.forEach((i, k) => { const v = m.mods[k]; if (Math.abs(v - S.norm[i]) > 1e-4) S.modNorm.set(i, v); else S.modNorm.delete(i); });
    }
    if (m.chords != null) { try { S.chords = typeof m.chords === 'string' ? JSON.parse(m.chords) : JSON.parse(dec.decode(m.chords)); } catch (e) { /* ignore */ } }
    for (let k = 0; k < 4; k++) { const hh = S.lfoHist[k]; hh.push(f[4 + k]); if (hh.length > 240) hh.shift(); }
    S.speedHist.push(f[56]); if (S.speedHist.length > 220) S.speedHist.shift();
    if (S.page === 'voix') { S.wf.push(Array.prototype.slice.call(f, FR.scope, FR.scope + 256)); if (S.wf.length > 16) S.wf.shift(); }
    if (!S.drawPending) { S.drawPending = true; requestAnimationFrame(draw); }
  }
  function draw(now) {
    S.drawPending = false;
    const f = S.frame; if (!f || !S.L) return;
    if (S.mode !== 'desk' && now - (S.lastDraw || 0) < 30) { S.drawPending = true; requestAnimationFrame(draw); return; }  // ~30 fps on phones and tablets
    S.lastDraw = now;
    updateChords();
    if (!S.stepDefs) updatePattern();
    renderBodyForPage();
    updateLiveDots();
    if (!(S.flashUntil && performance.now() < S.flashUntil)) updateInfo();
    S.trows.forEach((r, t) => {
      const a = f[8 + t * 8 + 2], muted = plain(si(t, SEQ.Mute)) > 0.5;
      const on = !muted && (r.led.__on ? a > 0.05 : a > 0.15);
      if (r.led.__on !== on) { r.led.__on = on; r.led.classList.toggle('on', on); }
    });
    const dbNow = f[3] > 1e-5 ? 20 * Math.log10(f[3]) : -90, dt = Math.min(0.1, (now - (S.vuT || now)) / 1000); S.vuT = now;
    S.vuDb = Math.max(dbNow, S.vuDb - 24 * dt);   // instant rise, 24 dB/s fall
    const db = S.vuDb, lit = Math.round(clamp((db + 42) / 42, 0, 1) * 10);
    if (S.vuLit !== lit) { S.vuLit = lit; S.vu.forEach((i, k) => setCls(i, k < lit ? 'on' + (k >= 9 ? ' clip' : k >= 7 ? ' hot' : '') : '')); }
    const pl = f[58] > 0.5; if (S.playLit !== pl) { S.playLit = pl; $('#bPlay').classList.toggle('on', pl); }
  }

  // ======================================================================= keyboard & MIDI
  const KEYMAP = 'awsedftgyhujkolp';
  function noteOn(n, v = 0.75) { if (S.held.has(n)) return; S.held.set(n, S.track); post({ type: 'noteOn', t: S.track, n, v }); }
  function noteOff(n) { if (!S.held.has(n)) return; post({ type: 'noteOff', t: S.held.get(n), n }); S.held.delete(n); }
  window.addEventListener('keydown', (e) => {
    const pm = $('#sceneMenu');
    if (S.L && !pm.hidden && pm.dataset.kind === 'preset') {
      if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') { e.preventDefault(); stepPreset(e.key === 'ArrowLeft' ? -1 : 1); presetMenu(true); return; }
      if (e.key === 'Escape') { pm.hidden = true; return; }
    }
    if (!S.L || e.repeat || e.metaKey || e.ctrlKey || e.altKey) return;
    if (e.code === 'Space') { e.preventDefault(); const i = gi(G.Play); setPlain(i, plain(i) > 0.5 ? 0 : 1); return; }
    if (e.key === 'Escape' && S.armed) { S.armed = false; updatePages(); updateEncoders(); renderBodyForPage(); updateBodyStatic(); return; }
    if (e.key === 'z' || e.key === 'Z') { S.octave = Math.max(1, S.octave - 1); flash('OCTAVE ' + S.octave); return; }
    if (e.key === 'x' || e.key === 'X') { S.octave = Math.min(7, S.octave + 1); flash('OCTAVE ' + S.octave); return; }
    const k = KEYMAP.indexOf(e.key.toLowerCase()); if (k >= 0) noteOn(12 * (S.octave + 1) + k);
  });
  window.addEventListener('keyup', (e) => { const k = KEYMAP.indexOf(e.key.toLowerCase()); if (k >= 0) noteOff(12 * (S.octave + 1) + k); });
  async function setupMidi() {
    try {
      if (isPlugin || !navigator.requestMIDIAccess) return;
      const pol = document.permissionsPolicy || document.featurePolicy;
      if (pol && pol.allowsFeature && !pol.allowsFeature('midi')) return;  // e.g. inside a sandboxed frame
      const acc = await navigator.requestMIDIAccess();
      // MPE (channel 1 = master, 2..16 = one note each; member bend +-48 st) and poly aftertouch
      const ch = Array.from({ length: 16 }, () => ({ n: -1, p: 0, tm: 0.5, b: 0 }));
      const expr = (c) => { if (c.n >= 0) post({ type: 'expr', t: S.track, n: c.n, p: c.p, tm: c.tm, b: c.b }); };
      const hook = (inp) => { inp.onmidimessage = (ev) => {
        const [st, n, v] = ev.data, ty = st & 0xf0, c = ch[st & 0x0f];
        if (ty === 0x90 && v > 0) { noteOn(n, v / 127); c.n = n; }
        else if (ty === 0x80 || (ty === 0x90 && v === 0)) { noteOff(n); if (c.n === n) { c.n = -1; c.p = 0; } }
        else if (ty === 0xd0) { c.p = n / 127; expr(c); }
        else if (ty === 0xa0) post({ type: 'expr', t: S.track, n, p: v / 127, tm: c.tm, b: c.b });
        else if (ty === 0xe0) { c.b = (((v << 7) | n) - 8192) / 8192 * ((st & 0x0f) === 0 ? 2 : 48); expr(c); }
        else if (ty === 0xb0 && n === 74) { c.tm = v / 127; expr(c); }
      }; };
      acc.inputs.forEach(hook); acc.onstatechange = () => acc.inputs.forEach(hook);
      midiOutAttach(acc);
    } catch (e) { /* MIDI indisponible */ }
  }

  // ======================================================================= TUNING & MIDI OUT (docs/TUNING.md, docs/MIDI.md)
  // Self-contained block. Public hooks for the interface:
  //   window.PNB_TUNING : info() (last `tuning` message), open() (file chooser), importFiles(FileList), clear()
  //                       (drag and drop of .scl / .kbm files on the page works everywhere)
  //   window.PNB_MIDI   : supported(), list() -> [{id, name}], select(id | null), selected(), latency(ms?),
  //                       enableSysex() (needed by the "MTS SysEx" MIDI pitch mode)
  // Call sites elsewhere in this file: onMessage ('tuning', 'midi'), init (tuningRestore), setupMidi (midiOutAttach),
  // start (midiOutContext), banksFor (tuningBanks, midiBanks), updateTop (tuningTag), BOW pads (tuningScaleKeys, keyLabel).
  const TUN = { info: null, pendingImport: false, stored: null, KEY: 'penombre-tuning-v1' };
  const utf8 = new TextEncoder();
  function onTuning(m) {
    const t = parseMaybe(m); if (!t) return;
    TUN.info = t;
    if (TUN.pendingImport) {
      TUN.pendingImport = false;
      if (t.error) flash('SCALA: ' + up(t.error));
      else {
        flash('SCALE LOADED · ' + up(t.imported ? t.imported.name : t.name));
        if (!isPlugin) {  // the plugin selects it itself (PenombreProcessor::importScala)
          const ti = pid('g.tuning'); if (ti >= 0) setPlain(ti, S.P[ti].max);
          const sg = t.imported && t.imported.suggest;
          if (sg) { setPlain(gi(G.Tonic), sg.tonic); const di = pid('g.diapason'); if (di >= 0) setPlain(di, clamp(sg.diapason, 400, 480)); }
        }
      }
    }
    updateTop(); if (S.page === 'voix') updateSteps(); if (S.page === 'sequence') updateBanks();
    window.dispatchEvent(new CustomEvent('pnb-tuning', { detail: t }));
  }
  function tuningImportText(scl, kbm, name, select) {
    TUN.pendingImport = !!select;
    if (isPlugin) { post({ type: 'tuningImport', scl, kbm: kbm || '', name: name || '' }); return; }
    post({ type: 'tuningImport', scl: utf8.encode(scl), kbm: kbm ? utf8.encode(kbm) : null });
    TUN.stored = { scl, kbm: kbm || null, name: name || '' };
    try { localStorage.setItem(TUN.KEY, JSON.stringify(TUN.stored)); } catch (e) { /* stockage indisponible */ }
  }
  async function tuningImportFiles(files) {
    let scl = null, kbm = null, name = '';
    for (const f of Array.from(files || [])) {
      if (f.size > (1 << 20)) continue;  // not a scale
      const txt = await f.text();
      if (/\.kbm$/i.test(f.name)) kbm = txt; else if (/\.(scl|ascl|txt)$/i.test(f.name)) { scl = txt; name = f.name; }
    }
    if (scl == null && kbm != null && TUN.stored) { scl = TUN.stored.scl; name = TUN.stored.name; }  // a new .kbm for the scale
    if (scl == null) { flash('SCALA: NO .SCL FILE'); return; }
    tuningImportText(scl, kbm, name, true);
  }
  function tuningOpen() {
    if (isPlugin) { post({ type: 'tuningOpen' }); return; }  // native file chooser (WebEditor)
    const inp = el('input'); inp.type = 'file'; inp.accept = '.scl,.kbm,.ascl'; inp.multiple = true;
    inp.addEventListener('change', () => tuningImportFiles(inp.files));
    inp.click();
  }
  function tuningClear() {
    post({ type: 'tuningClear' });
    TUN.stored = null;
    if (!isPlugin) {
      try { localStorage.removeItem(TUN.KEY); } catch (e) { /* ignore */ }
      const ti = pid('g.tuning'); if (ti >= 0 && plain(ti) === S.P[ti].max) setPlain(ti, 0);
    }
  }
  function tuningRestore() {  // browser: the imported scale of the last session (its parameters come with load())
    if (isPlugin) return;
    try { TUN.stored = JSON.parse(localStorage.getItem(TUN.KEY) || 'null'); } catch (e) { TUN.stored = null; }
    if (TUN.stored && TUN.stored.scl) post({ type: 'tuningImport', scl: utf8.encode(TUN.stored.scl), kbm: TUN.stored.kbm ? utf8.encode(TUN.stored.kbm) : null });
  }
  window.addEventListener('dragover', (e) => { if (e.dataTransfer && Array.from(e.dataTransfer.types || []).includes('Files')) e.preventDefault(); });
  window.addEventListener('drop', (e) => {
    const files = e.dataTransfer && e.dataTransfer.files;
    if (!files || !Array.from(files).some((f) => /\.(scl|kbm|ascl)$/i.test(f.name))) return;
    e.preventDefault(); tuningImportFiles(files);
  });
  /// Scale keys from the tonic of register `oct` (octave parameter), for the current tuning; null before the first message.
  function tuningScaleKeys(oct, count) {
    const T = TUN.info; if (!T || !T.registers || !T.mode || !T.mode.length) return null;
    const base = T.registers[clamp(oct, 0, 8)], md = T.mode;
    return range(0, count).map((k) => base + T.steps * Math.floor(k / md.length) + md[k % md.length]);
  }
  /// Pad label of a key in a degree tuning: scale degree and period ("3·1"), null for 12-key tunings.
  function keyLabel(n) {
    const T = TUN.info; if (!T || !T.degree) return null;
    const rel = n - T.registers[4], p = Math.floor(rel / T.steps), off = rel - p * T.steps, d = T.mode.indexOf(off);
    return (d >= 0 ? String(d + 1) : '·' + off) + (p ? (p > 0 ? '+' : '−') + Math.abs(p) : '');
  }
  function tuningFixedMode() {
    const T = TUN.info, ti = S.L ? pid('g.tuning') : -1;
    return T && T.fixedMode && ti >= 0 && plain(ti) && !(T.mts === 1) ? up(tr(T.name)) : null;
  }
  function tuningTag() {
    const T = TUN.info, ti = S.L ? pid('g.tuning') : -1;
    if (ti < 0 || (!plain(ti) && !(T && T.mts === 1))) return '';
    if (T && T.mts === 1) return '   MTS-ESP';
    return '   ' + up(tr(T ? T.name : choiceName(ti)));
  }
  function tuningBanks() {
    const items = ['g.tuning', 'g.tunamt', 'g.anchor', 'g.diapason', 'g.mts'].map(pid).filter((i) => i >= 0);
    const imp = () => (TUN.info && TUN.info.imported ? TUN.info.imported : null);
    const path = () => 'TUNING  ▸  ' + (imp() ? up(shortName(imp().name || 'SCALA')) : 'LOAD SCALA') + ' ▾';
    const menu = () => {
      const list = [{ label: 'LOAD SCALA FILES…', desc: 'A .scl scale, with an optional .kbm keyboard mapping. You can also drop the files on the panel.', act: tuningOpen }];
      if (imp()) {
        const ti = pid('g.tuning');
        list.push({ label: 'USE ' + up(shortName(imp().name || 'SCALA')), desc: 'The imported scale', on: ti >= 0 && plain(ti) === S.P[ti].max, act: () => { setPlain(ti, S.P[ti].max); touch(ti); } });
        list.push({ label: 'FORGET IT', desc: 'Remove the imported scale', act: () => { tuningClear(); flash('IMPORTED SCALE REMOVED'); } });
      }
      list.push({ label: 'BACK TO 12-TET', desc: 'Equal temperament, as before', act: () => { const ti = pid('g.tuning'); setPlain(ti, 0); touch(ti); } });
      return list;
    };
    return items.length ? [{ name: 'TUNING', items, path, menu }] : [];
  }
  function midiBanks(t) {
    const p = 't' + (t + 1) + '.mix.';
    const ids = (l) => l.map(pid).filter((i) => i >= 0);
    const items = ids([p + 'dest', p + 'chan', p + 'transp', p + 'lo', p + 'hi']);
    const dests = ids(range(0, 6).map((tt) => 't' + (tt + 1) + '.mix.dest'));
    const chans = ids(range(0, 6).map((tt) => 't' + (tt + 1) + '.mix.chan'));
    const out = ids(['g.midipitch', 'g.bendrange', 'g.midiclock']);
    const path = () => {
      if (isPlugin) return 'MIDI OUT  ▸  HOST';
      if (!window.PNB_MIDI.supported()) return 'MIDI OUT  ▸  NO WEB MIDI ▾';
      return 'MIDI OUT  ▸  ' + up(MO.out ? shortName(MO.out.name) : 'NONE') + ' ▾';
    };
    const menu = () => {
      if (isPlugin) { flash('THE PLUGIN SENDS ITS MIDI TO THE HOST: ROUTE IT IN YOUR DAW'); return null; }
      if (!window.PNB_MIDI.supported()) { flash('NO WEB MIDI HERE: USE CHROME OR EDGE, OR THE PLUGIN'); return null; }
      midiOutMenu(); return null;
    };
    return items.length ? [{ name: 'TRACK ' + (t + 1), items, path, menu }, { name: 'DESTINATIONS', items: dests, path, menu },
      { name: 'CHANNELS', items: chans, path, menu }, { name: 'PITCH · CLOCK', items: out, path, menu }] : [{ name: 'MIDI', items: [] }];
  }
  function shortName(n) { n = String(n).replace(/\.(scl|ascl)$/i, ''); return n.length > 18 ? n.slice(0, 17) + '…' : n; }
  function showMenu(entries) {
    const menu = $('#sceneMenu'); menu.innerHTML = ''; menu.dataset.kind = '';
    entries.forEach((m) => {
      const b = el('button', m.on ? 'on' : null); b.append(document.createTextNode(m.label), el('small', null, m.desc || ''));
      b.addEventListener('click', (e) => { e.stopPropagation(); if (!m.keep) menu.hidden = true; if (m.act) m.act(); updateBanks(); });
      menu.append(b);
    });
    menu.hidden = false;
  }
  window.PNB_TUNING = { info: () => TUN.info, open: tuningOpen, importFiles: tuningImportFiles, importText: (scl, kbm, name) => tuningImportText(scl, kbm, name, true), clear: tuningClear };

  // ---- Web MIDI output: the worklet posts each block's MIDI stamped with its audio frame; it is sent with
  // MIDIOutput.send(data, timestamp) on the performance.now() clock, aligned with what the speakers play.
  const MO = { access: null, out: null, id: null, latency: 0, ctx: null, sysex: false, KEY: 'penombre-midi-out' };
  try { const st = JSON.parse(localStorage.getItem(MO.KEY) || 'null'); if (st) { MO.id = st.id || null; MO.latency = +st.latency || 0; } } catch (e) { /* ignore */ }
  const midiPolicy = () => { const pol = document.permissionsPolicy || document.featurePolicy; return !(pol && pol.allowsFeature && !pol.allowsFeature('midi')); };
  function midiOutSave() { try { localStorage.setItem(MO.KEY, JSON.stringify({ id: MO.id, latency: MO.latency })); } catch (e) { /* ignore */ } }
  function midiPanic(out) {  // all notes off + reset controllers on the 16 channels
    if (!out) return;
    for (let c = 0; c < 16; c++) { try { out.send([0xb0 | c, 123, 0]); out.send([0xb0 | c, 120, 0]); } catch (e) { /* port closed */ } }
  }
  function midiOutAttach(acc) {
    MO.access = acc;
    try { MO.sysex = !!acc.sysexEnabled; } catch (e) { MO.sysex = false; }
    const pick = () => {
      const out = MO.id && acc.outputs ? acc.outputs.get(MO.id) : null;
      if (out !== MO.out) { MO.out = out || null; post({ type: 'midiOut', on: !!MO.out }); }
    };
    pick();
    acc.addEventListener('statechange', () => { pick(); window.dispatchEvent(new CustomEvent('pnb-midi-outputs')); });
  }
  function midiOutContext(ctx) { MO.ctx = ctx; }
  async function midiOutMenu() {
    if (!MO.access) { try { await setupMidi(); } catch (e) { /* refused */ } }
    const list = [{ label: 'NONE', desc: 'Internal sound only', on: !MO.out, act: () => window.PNB_MIDI.select(null) }];
    window.PNB_MIDI.list().forEach((o) => list.push({ label: up(o.name), desc: o.manufacturer || 'MIDI output', on: MO.out && MO.out.id === o.id,
      act: () => { window.PNB_MIDI.select(o.id); flash('MIDI → ' + up(o.name) + ' · SET A TRACK DESTINATION TO MIDI'); } }));
    if (!MO.access) list.push({ label: 'NO ACCESS', desc: 'The browser refused MIDI access' });
    else if (!window.PNB_MIDI.list().length) list.push({ label: 'NO OUTPUT FOUND', desc: 'Connect a device or open a virtual MIDI port, then reopen this menu' });
    const mp = pid('g.midipitch');
    if (mp >= 0 && plain(mp) === 3 && !MO.sysex) list.push({ label: 'ALLOW SYSEX', desc: 'Needed by the MTS SysEx pitch mode', act: () => { window.PNB_MIDI.enableSysex().then(() => updateBanks()); } });
    showMenu(list);
  }
  window.addEventListener('pnb-midi-outputs', () => { if (S.page === 'mix') updateBanks(); });
  function onMidi(m) {
    const out = MO.out, ctx = MO.ctx;
    if (!out || !ctx || !m.chunks) return;
    const now = performance.now();
    let ts = null;
    try { ts = ctx.getOutputTimestamp ? ctx.getOutputTimestamp() : null; } catch (e) { ts = null; }
    const ok = ts && ts.performanceTime > 0 && ts.contextTime > 0;
    for (const c of m.chunks) {
      const b = c.b; let i = 0;
      while (i + 4 <= b.length) {
        const off = b[i] | (b[i + 1] << 8), len = b[i + 2] | (b[i + 3] << 8); i += 4;
        const data = b.subarray(i, i + len); i += len;
        if (data[0] === 0xf0 && !MO.sysex) continue;  // SysEx (MTS) needs the sysex permission: enableSysex()
        const t = (c.f + off) / m.sr;  // seconds on the audio clock
        const at = (ok ? ts.performanceTime + (t - ts.contextTime) * 1000 : now + (t - ctx.currentTime + (ctx.outputLatency || ctx.baseLatency || 0)) * 1000) + MO.latency;
        try { if (at <= now) out.send(data); else out.send(data, at); } catch (e) { /* port closed */ }
      }
    }
  }
  window.addEventListener('pagehide', () => midiPanic(MO.out));
  window.PNB_MIDI = {
    supported: () => !isPlugin && !!navigator.requestMIDIAccess && midiPolicy(),
    list: () => (MO.access ? Array.from(MO.access.outputs.values()).map((o) => ({ id: o.id, name: o.name, manufacturer: o.manufacturer })) : []),
    selected: () => (MO.out ? MO.out.id : null),
    select(id) {
      if (MO.out) midiPanic(MO.out);
      MO.id = id || null; midiOutSave();
      MO.out = MO.id && MO.access ? MO.access.outputs.get(MO.id) || null : null;
      post({ type: 'midiOut', on: !!MO.out });  // the engine re-sends MPE configuration and tunings
      return !!MO.out;
    },
    latency(ms) { if (ms != null) { MO.latency = clamp(+ms || 0, -200, 500); midiOutSave(); } return MO.latency; },
    async enableSysex() {
      if (MO.sysex || !navigator.requestMIDIAccess || !midiPolicy()) return MO.sysex;
      try { midiOutAttach(await navigator.requestMIDIAccess({ sysex: true })); post({ type: 'midiResync' }); } catch (e) { /* refused */ }
      return MO.sysex;
    },
  };

  // ======================================================================= ABOUT & UPDATES
  // Plugin and app: the engine side checks GitHub for a newer release (plugin/src/Updater.cpp) and sends
  // `update` {info}; the menu sends `update` {action: check | install | skip | auto}. Browser: always current.
  const SITE = 'https://distortedimages-code.github.io/Penombre/';
  const RELEASES = 'https://github.com/distortedimages-code/Penombre/releases';
  function onUpdate(u) {
    if (!u) return;
    const prev = S.update; S.update = u;
    if (prev && prev.state === 'checking' && u.manual) {
      if (u.state === 'uptodate') flash('PÉNOMBRE ' + u.current + ' IS UP TO DATE');
      else if (u.state === 'available') flash('VERSION ' + u.latest + ' IS AVAILABLE · CLICK UPDATE');
    }
    if (u.state === 'error' && prev && prev.state !== 'error' && (u.manual || prev.state === 'downloading' || prev.state === 'opening')) flash('UPDATE: ' + up(u.error || 'failed'));
    if (u.state === 'opened' && prev && prev.state !== 'opened') flash(u.canInstall ? 'INSTALLER OPENED · RESTART YOUR DAW OR THE APP AFTERWARDS' : 'RELEASE PAGE OPENED IN YOUR BROWSER');
    updateUpdateChip();
    if (!$('#sceneMenu').hidden && $('#sceneMenu').dataset.kind === 'about') aboutMenu(true);
  }
  function updateUpdateChip() {
    const c = $('#oUpd'), u = S.update; if (!c) return;
    const st = u ? u.state : '';
    const txt = st === 'available' ? 'UPDATE ' + u.latest : st === 'downloading' ? 'DOWNLOADING ' + Math.round((u.progress || 0) * 100) + ' %'
      : st === 'opening' ? 'OPENING INSTALLER…' : '';
    c.hidden = !txt; setText(c, txt);
  }
  function openUrl(url) {
    if (isPlugin) { post({ type: 'openUrl', url }); return; }
    const a = el('a'); a.href = url; a.target = '_blank'; a.rel = 'noopener'; document.body.append(a); a.click(); a.remove();
  }
  function aboutMenu(refresh) {
    const menu = $('#sceneMenu');
    if (!refresh && !menu.hidden && menu.dataset.kind === 'about') { menu.hidden = true; return; }
    const v = (S.L && S.L.version) || '';
    const list = [];
    if (isPlugin) {
      const u = S.update || { state: 'idle', current: v };
      const when = u.lastCheck ? new Date(u.lastCheck).toLocaleDateString() : 'never';
      list.push({ label: 'PÉNOMBRE ' + (u.current || v), desc: 'Installed version · last checked: ' + when });
      if (u.state === 'available' || (u.state === 'error' && u.latest && u.latest !== u.current && u.canInstall)) {
        const mb = u.size ? ' · ' + (u.size / 1048576).toFixed(0) + ' MB' : '';
        list.push({ label: (u.canInstall ? 'INSTALL ' : 'GET ') + u.latest, desc: (u.canInstall ? 'Downloads the installer, checks it and opens it' : 'Opens the download page') + mb,
          act: () => post({ type: 'update', action: 'install' }) });
        if (u.notes) list.push({ label: 'WHAT’S NEW IN ' + u.latest, desc: u.notes.replace(/[#*_`>]/g, '').split(/\n+/).filter(Boolean).slice(0, 3).join(' · ').slice(0, 220), act: () => openUrl(u.page || RELEASES) });
        list.push({ label: 'SKIP ' + u.latest, desc: 'Do not announce this version again', act: () => post({ type: 'update', action: 'skip' }) });
      } else if (u.state === 'downloading') {
        list.push({ label: 'DOWNLOADING ' + u.latest + ' · ' + Math.round((u.progress || 0) * 100) + ' %', desc: 'To your Downloads folder' });
      } else {
        list.push({ label: u.state === 'checking' ? 'CHECKING…' : 'CHECK FOR UPDATES', desc: u.state === 'error' ? up(u.error || '') : u.state === 'uptodate' ? 'Up to date' : 'Asks GitHub for the latest release',
          act: () => post({ type: 'update', action: 'check' }), keep: true });
      }
      list.push({ label: 'CHECK AUTOMATICALLY: ' + (u.auto === false ? 'OFF' : 'ON'), desc: 'Once a day at most. Nothing is sent but the request.', on: u.auto !== false,
        act: () => post({ type: 'update', action: 'auto', on: u.auto === false }), keep: true });
    } else {
      list.push({ label: 'PÉNOMBRE ' + v + ' · BROWSER', desc: 'The web version is always the latest' });
      list.push({ label: 'GET THE MAC APP & PLUG-INS', desc: 'Standalone app, Audio Unit and VST3 · free download', act: () => openUrl(SITE + '#download') });
    }
    list.push({ label: 'WEBSITE', desc: SITE.replace('https://', ''), act: () => openUrl(SITE) });
    list.push({ label: 'SOURCE & RELEASE NOTES', desc: 'github.com/distortedimages-code/Penombre', act: () => openUrl(RELEASES) });
    showMenu(list);
    menu.dataset.kind = 'about';
  }

  // ======================================================================= boot
  function fit() {
    const root = document.documentElement, panel = $('#panel');
    // (not innerWidth: while a phone loads the page it can count the overflowing content, 875 px for a 390 px screen,
    // and come back to the right value without a resize event)
    const vw = root.clientWidth || window.innerWidth, vh = root.clientHeight || window.innerHeight;
    const mode = vw >= 900 && vw / vh >= 1.15 ? 'desk' : vw >= 600 ? 'tall' : 'phone';
    root.classList.remove('mode-desk', 'mode-tall', 'mode-phone'); root.classList.add('mode-' + mode);
    if (mode === 'desk') { S.scale = Math.min(vw / 1360, vh / 860); panel.style.transform = `scale(${S.scale})`; panel.style.zoom = ''; }
    else if (mode === 'tall') { S.scale = Math.min(vw / 820, 1.4); panel.style.transform = 'none'; panel.style.zoom = String(S.scale); }
    else { S.scale = 1; panel.style.transform = 'none'; panel.style.zoom = ''; }
    const changed = mode !== S.mode || Math.abs(vw - (S.vw || 0)) > 40;
    S.mode = mode; S.vw = vw;
    return changed;
  }
  let resizeTimer = 0;
  window.addEventListener('resize', () => { clearTimeout(resizeTimer); resizeTimer = setTimeout(() => { if (fit() && S.L) buildBody(); }, 120); });
  function init(L) {
    S.L = L; S.P = L.params;
    S.P.forEach((d, i) => S.ids.set(d.id, i));
    S.norm = S.P.map((d, i) => toNorm(i, d.def));
    const restored = isPlugin || load();
    buildEncoders(); buildStrip(); buildChords(); buildTracks(); buildPages(); setupTop();
    buildPage(); updateTop(); updateTracks(); setupMidi(); tuningRestore();
    if (!restored) applyScene(0);  // a first visit opens on the first scene, with its presets
    post({ type: 'view', track: S.track });
    loadImpulses();  // Espace / Corps (browser only)
  }
  function onMessage(m) {
    if (!m || !m.type) return;
    if (m.type === 'layout') { if (!S.L) init(parseMaybe(m)); return; }
    if (!S.L) return;
    if (m.type === 'ui') return onFrame(m);
    if (m.type === 'midi') return onMidi(m);
    if (m.type === 'tuning') return onTuning(m);
    if (m.type === 'update') return onUpdate(m.info);
    if (m.type === 'state') {
      m.values.forEach((v, i) => { S.norm[i] = v; });
      if (Array.isArray(m.presets) && m.presets.length === 6) S.presets = m.presets.map((p) => (p && p.e ? p : null));
      S.mods.forEach((mm) => mm.clear());
      (m.mods || []).forEach(([lfo, i, a]) => S.mods[lfo].set(i, a));
      sendWatch(); buildPage(); updateTop(); updateTracks(); return;
    }
    if (m.type === 'params') {
      let rebuild = false;
      m.list.forEach(([i, v]) => {
        if (S.norm[i] === v) return;
        const before = plain(i); S.norm[i] = v;
        if ((i === si(S.track, SEQ.Algo) || i === mi(S.track, MIX.Engine)) && before !== plain(i)) rebuild = true;
      });
      if (rebuild) buildPage(); else { updateEncoders(); updateSteps(); updateBodyStatic(); updatePath(); }
      updateTop(); updateTracks(); return;
    }
    if (m.type === 'bass') {
      const ch = parseMaybe(m) || [];
      S.presetHint = /bass/i;  // the new engine starts from one of its bass presets
      const en = ch.find(([i]) => [0, 1, 2, 3, 4, 5].some((t) => i === mi(t, MIX.Engine)));
      if (en) {  // a track already on that engine, with another kind of sound: a bass preset too
        const t = [0, 1, 2, 3, 4, 5].find((q) => mi(q, MIX.Engine) === en[0]), k = currentPreset(t);
        const p = k >= 0 && presetsOf(en[1])[k];
        if (plain(en[0]) === en[1] && !(p && (S.presetHint.test(p.category || '') || S.presetHint.test(p.name)))) applyPreset(t, en[1], firstPreset(en[1]));
      }
      ch.forEach(([i, v]) => setPlain(i, v));
      S.presetHint = null;
      flash('BASS EXTRACTED');
    }
  }

  // ======================================================================= impulse responses (Espace / Corps)
  // Browser only: the plugin loads them itself. The engine lists the files (layout "impulses", slot = index);
  // they are fetched with relative URLs (ir/<file>), decoded on the main thread (decodeAudioData resamples to
  // the context rate) and transferred to the worklet one by one, the room in use first.
  let irCtx = null, irNode = null, irStarted = false;
  async function loadImpulses() {
    if (irStarted || isPlugin || !irCtx || !irNode || !S.L || !S.L.impulses) return;
    irStarted = true;
    const cur = pid('fx.space.ir'), first = cur >= 0 ? plain(cur) : 0;
    const order = S.L.impulses.map((d, i) => i).sort((a, b) => (a === first ? -1 : b === first ? 1 : a - b));
    for (const slot of order) {
      try {
        // <meta name="pnb-ir-ext" content="wav">: hosts that do not serve .flac get WAV copies of the same files
        const ext = (document.querySelector('meta[name="pnb-ir-ext"]') || {}).content;
        const file = ext ? S.L.impulses[slot].file.replace(/\.flac$/i, '.' + ext) : S.L.impulses[slot].file;
        const resp = await fetch('ir/' + file);
        if (!resp.ok) continue;
        const buf = await irCtx.decodeAudioData(await resp.arrayBuffer());
        const L = buf.getChannelData(0).slice();
        const R = buf.getChannelData(buf.numberOfChannels > 1 ? 1 : 0).slice();
        irNode.port.postMessage({ type: 'impulse', slot, L, R, sr: buf.sampleRate }, [L.buffer, R.buffer]);
      } catch (e) { /* a file that cannot be read only leaves its room or body silent */ }
    }
  }

  fit();
  if (isPlugin) {
    window.__JUCE__.backend.addEventListener('pnb', onMessage);
    post = (m) => window.__JUCE__.backend.emitEvent('pnb', m);
    post({ type: 'hello' });
  } else {
    $('#start').hidden = false;
    $('#startBtn').addEventListener('click', start);
  }
  async function start() {
    const msg = $('#startMsg');
    try {
      msg.textContent = 'Loading the engine…';
      const touchDevice = matchMedia('(pointer: coarse)').matches;
      const ctx = new AudioContext({ latencyHint: touchDevice ? 'balanced' : 'interactive' });
      midiOutContext(ctx);
      const resp = await fetch('penombre.wasm');
      if (!resp.ok) throw new Error('penombre.wasm not found');
      const bytes = await resp.arrayBuffer();
      await ctx.audioWorklet.addModule('worklet.js');
      const node = new AudioWorkletNode(ctx, 'penombre', { numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2], processorOptions: { wasm: bytes } });
      node.port.onmessage = (e) => onMessage(e.data);
      node.onprocessorerror = () => { msg.textContent = 'Audio engine error.'; $('#start').hidden = false; };
      node.connect(ctx.destination);
      irCtx = ctx; irNode = node;  // Espace / Corps: impulse responses are loaded once the layout is known
      await ctx.resume();
      post = (m) => node.port.postMessage(m);
      post({ type: 'hello' });
      $('#start').hidden = true;
    } catch (e) {
      msg.textContent = 'Could not start: ' + e.message;
    }
  }
})();

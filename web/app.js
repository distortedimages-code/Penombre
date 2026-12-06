// Pénombre — web UI. Talks to the WebAssembly engine running in an AudioWorklet.
'use strict';
{
  const $ = (s, r = document) => r.querySelector(s);
  const el = (tag, cls, txt) => { const e = document.createElement(tag); if (cls) e.className = cls; if (txt != null) e.textContent = txt; return e; };
  const LFOCOL = ['#7fb7a6', '#b48ad6', '#d6c36a', '#6aa0d6'];
  const SEQ = { Algo: 0, Mute: 1, Follow: 2, Division: 3, Octave: 4, Steps: 12, GFigure: 28, FOstinato: 34, BSource: 43, Count: 48 };
  const MIX = { Engine: 0, Level: 1, Count: 5 };
  const G = { Tempo: 0, Play: 1, Tonic: 2, Scale: 3, Bpb: 4, Style: 5, Changes: 6, Bars: 7, Variation: 8, Mutation: 9, KeyChord: 10, Quality: 11, EchoRet: 12, RevRet: 13, Echo2Rev: 14 };

  const S = {
    P: [], norm: [], L: null, node: null, ctx: null, track: 0, tab: 'seq', armed: -1,
    mods: [new Map(), new Map(), new Map(), new Map()], modNorm: new Map(),
    ctl: new Map(), ui: null, chords: [], scopes: [[], [], [], []], octave: 4, held: new Map(),
  };

  // ---------------------------------------------------------------- parameters
  const toPlain = (i, n) => {
    const d = S.P[i]; n = Math.min(1, Math.max(0, n));
    if (d.type === 3) return n >= 0.5 ? 1 : 0;
    let v = (d.skew !== 1 && n > 0) ? d.min + (d.max - d.min) * Math.pow(n, 1 / d.skew) : d.min + (d.max - d.min) * n;
    return d.type === 0 ? v : Math.round(v);
  };
  const toNorm = (i, v) => {
    const d = S.P[i]; if (d.max <= d.min) return 0;
    let n = Math.min(1, Math.max(0, (v - d.min) / (d.max - d.min)));
    return (d.skew !== 1 && n > 0) ? Math.pow(n, d.skew) : n;
  };
  const plain = (i) => toPlain(i, S.norm[i]);
  const post = (m) => S.node && S.node.port.postMessage(m);
  function setNorm(i, n, send = true) {
    S.norm[i] = Math.min(1, Math.max(0, n));
    if (send) post({ type: 'param', i, v: S.norm[i] });
    refresh(i);
    onParamChanged(i);
    saveSoon();
  }
  const setPlain = (i, v) => setNorm(i, toNorm(i, v));
  const gi = (g) => S.L.global + g;
  const si = (t, k) => S.L.tracks[t].seq + k;
  const mi = (t, k) => S.L.tracks[t].mix + k;
  const fmt = (d, v) => {
    let s = d.type === 1 ? String(Math.round(v)) : Math.abs(v) >= 100 ? v.toFixed(0) : Math.abs(v) >= 10 ? v.toFixed(1) : v.toFixed(2);
    return d.unit ? s + ' ' + d.unit : s;
  };
  // bindings: param index -> [{f: redraw, e: element}]; detached elements are pruned on page rebuilds
  function bind(i, f, e) { if (!S.ctl.has(i)) S.ctl.set(i, []); S.ctl.get(i).push({ f, e }); }
  function refresh(i) { (S.ctl.get(i) || []).forEach((b) => b.f()); }
  function pruneBindings() {
    S.ctl.forEach((list, i) => { const k = list.filter((b) => b.e.isConnected); if (k.length) S.ctl.set(i, k); else S.ctl.delete(i); });
  }

  function setMod(lfo, i, amt) {
    if (!S.P[i].mod) return;
    amt = Math.max(-1, Math.min(1, amt));
    if (Math.abs(amt) < 1e-3) S.mods[lfo].delete(i); else S.mods[lfo].set(i, amt);
    post({ type: 'mod', lfo, i, amt: Math.abs(amt) < 1e-3 ? 0 : amt });
    sendWatch();
    refresh(i);
    saveSoon();
  }
  function sendWatch() {
    const set = new Set(); S.mods.forEach((m) => m.forEach((_, i) => set.add(i)));
    S.watch = [...set]; post({ type: 'watch', list: S.watch });
  }

  // ---------------------------------------------------------------- persistence
  let saveTimer = 0;
  function saveSoon() { clearTimeout(saveTimer); saveTimer = setTimeout(save, 400); }
  function save() {
    try {
      const st = { v: {}, m: [] };
      S.P.forEach((d, i) => { if (Math.abs(S.norm[i] - toNorm(i, d.def)) > 1e-6 && d.id !== 'g.play') st.v[d.id] = S.norm[i]; });
      S.mods.forEach((m, k) => m.forEach((a, i) => st.m.push([k, S.P[i].id, a])));
      localStorage.setItem('penombre-state-v1', JSON.stringify(st));
    } catch (e) { /* storage unavailable */ }
  }
  function load() {
    try {
      const st = JSON.parse(localStorage.getItem('penombre-state-v1') || 'null');
      if (!st) return;
      const idx = new Map(S.P.map((d, i) => [d.id, i]));
      const list = [];
      for (const [id, n] of Object.entries(st.v)) if (idx.has(id)) { S.norm[idx.get(id)] = n; list.push([idx.get(id), n]); }
      post({ type: 'params', list });
      for (const [k, id, a] of st.m) if (idx.has(id)) { S.mods[k].set(idx.get(id), a); post({ type: 'mod', lfo: k, i: idx.get(id), amt: a }); }
      sendWatch();
    } catch (e) { /* ignore */ }
  }

  // ---------------------------------------------------------------- controls
  function knob(i, small) {
    const d = S.P[i];
    const w = el('div', 'knob');
    const lbl = el('div', 'lbl', d.name); lbl.title = d.section + ' · ' + d.name;
    const NS = 'http://www.w3.org/2000/svg';
    const svg = document.createElementNS(NS, 'svg'); svg.setAttribute('viewBox', '0 0 50 50');
    const val = el('div', 'val');
    w.append(lbl, svg, val);
    if (small) w.style.width = '64px';
    const A0 = Math.PI * 0.75, A1 = Math.PI * 2.25;
    const arc = (r, a, b) => {
      const x0 = 25 + r * Math.cos(a), y0 = 25 + r * Math.sin(a), x1 = 25 + r * Math.cos(b), y1 = 25 + r * Math.sin(b);
      return `M${x0.toFixed(2)} ${y0.toFixed(2)} A${r} ${r} 0 ${b - a > Math.PI ? 1 : 0} 1 ${x1.toFixed(2)} ${y1.toFixed(2)}`;
    };
    const render = () => {
      const n = S.norm[i];
      const bip = d.min < 0 && d.max > 0;
      const from = bip ? (A0 + A1) / 2 : A0, to = A0 + n * (A1 - A0);
      let s = `<path d="${arc(21, A0, A1)}" stroke="#332f38" stroke-width="3" fill="none" stroke-linecap="round"/>`;
      if (Math.abs(to - from) > 0.01) s += `<path d="${arc(21, Math.min(from, to), Math.max(from, to))}" stroke="#dca35c" stroke-width="3" fill="none" stroke-linecap="round"/>`;
      let modded = false;
      S.mods.forEach((m, k) => {
        const a = m.get(i); if (!a) return; modded = true;
        const lo = Math.max(0, n - Math.abs(a)), hi = Math.min(1, n + Math.abs(a));
        if (hi - lo > 0.005) s += `<path d="${arc(24 - k * 0.1, A0 + lo * (A1 - A0), A0 + hi * (A1 - A0))}" stroke="${LFOCOL[k]}" stroke-width="1.6" fill="none"/>`;
      });
      s += `<circle cx="25" cy="25" r="14" fill="#2a2630" stroke="#3a3540"/>`;
      const px = 25 + 11 * Math.cos(to), py = 25 + 11 * Math.sin(to);
      s += `<line x1="25" y1="25" x2="${px.toFixed(2)}" y2="${py.toFixed(2)}" stroke="#ece5d9" stroke-width="2.5" stroke-linecap="round"/>`;
      if (modded && S.modNorm.has(i)) {
        const ma = A0 + S.modNorm.get(i) * (A1 - A0);
        s += `<circle cx="${(25 + 19 * Math.cos(ma)).toFixed(2)}" cy="${(25 + 19 * Math.sin(ma)).toFixed(2)}" r="2.6" fill="#ece5d9"/>`;
      }
      svg.innerHTML = s;
      val.textContent = fmt(d, plain(i));
      w.classList.toggle('armed', S.armed >= 0 && d.mod);
      w.style.setProperty('--armcol', S.armed >= 0 ? LFOCOL[S.armed] : '');
    };
    bind(i, render, w);
    render();
    let y0 = 0, x0 = 0, n0 = 0, a0 = 0, dragging = false;
    svg.addEventListener('pointerdown', (e) => {
      dragging = true; y0 = e.clientY; x0 = e.clientX; n0 = S.norm[i];
      a0 = S.armed >= 0 ? (S.mods[S.armed].get(i) || 0) : 0;
      svg.setPointerCapture(e.pointerId); e.preventDefault();
    });
    svg.addEventListener('pointermove', (e) => {
      if (!dragging) return;
      const dist = ((x0 - e.clientX) * -1 + (y0 - e.clientY)) / (e.shiftKey ? 800 : 180);
      if (S.armed >= 0 && d.mod) setMod(S.armed, i, a0 + dist);
      else setNorm(i, n0 + dist);
    });
    svg.addEventListener('pointerup', () => { dragging = false; });
    svg.addEventListener('dblclick', () => { if (S.armed >= 0) setMod(S.armed, i, 0); else setPlain(i, d.def); });
    svg.addEventListener('wheel', (e) => { e.preventDefault(); setNorm(i, S.norm[i] - Math.sign(e.deltaY) * (d.type === 0 ? 0.01 : 1 / Math.max(1, d.max - d.min))); }, { passive: false });
    return w;
  }
  function choice(i) {
    const d = S.P[i];
    const w = el('label', 'sel-ctl'); w.append(el('span', null, d.name));
    const s = el('select'); d.choices.forEach((c, k) => { const o = el('option', null, c); o.value = k; s.append(o); });
    s.addEventListener('change', () => setPlain(i, +s.value));
    bind(i, () => { s.value = String(plain(i)); }, w);
    s.value = String(plain(i));
    w.append(s); return w;
  }
  function toggle(i, label) {
    const d = S.P[i];
    const b = el('button', 'tog', label || d.name);
    const r = () => b.classList.toggle('on', plain(i) > 0.5);
    b.addEventListener('click', () => setPlain(i, plain(i) > 0.5 ? 0 : 1));
    bind(i, r, b); r(); return b;
  }
  const control = (i) => (S.P[i].type === 2 ? choice(i) : S.P[i].type === 3 ? toggle(i) : knob(i));
  function panel(title, idx) {
    const p = el('div', 'panel'); p.append(el('h3', null, title));
    const c = el('div', 'ctrls');
    idx.filter((i) => S.P[i].type >= 2).forEach((i) => c.append(control(i)));
    const k = el('div', 'ctrls'); idx.filter((i) => S.P[i].type < 2).forEach((i) => k.append(control(i)));
    p.append(c, k); return p;
  }
  const range = (a, n) => Array.from({ length: n }, (_, k) => a + k);
  function groups(first, n) {
    const out = [];
    for (let i = first; i < first + n; i++) {
      const s = S.P[i].section;
      if (!out.length || out[out.length - 1][0] !== s) out.push([s, []]);
      out[out.length - 1][1].push(i);
    }
    return out;
  }

  // ---------------------------------------------------------------- layout
  function buildHeader() {
    const tr = $('#transport'); tr.innerHTML = '';
    const sc = el('label', 'sel-ctl'); sc.append(el('span', null, 'Scènes'));
    const ss = el('select'); ss.append(el('option', null, '—'));
    S.L.scenes.forEach((s, k) => { const o = el('option', null, s.name); o.value = k; o.title = s.desc; ss.append(o); });
    ss.addEventListener('change', () => { if (ss.value !== '—') applyScene(+ss.value); });
    sc.append(ss);
    tr.append(sc, toggle(gi(G.Play), '▶ Lecture'), knob(gi(G.Tempo), true), choice(gi(G.Tonic)), choice(gi(G.Scale)),
      choice(gi(G.Bpb)), choice(gi(G.Quality)), toggle(gi(G.KeyChord)));
    const pr = $('#progression'); pr.innerHTML = '';
    pr.append(choice(gi(G.Style)), choice(gi(G.Bars)), knob(gi(G.Changes), true), knob(gi(G.Variation), true), knob(gi(G.Mutation), true));
  }
  function buildTracks() {
    const box = $('#tracks'); box.innerHTML = '';
    S.rows = [];
    for (let t = 0; t < 6; t++) {
      const r = el('div', 'trk');
      const c = el('canvas'); c.width = 112; c.height = 112;
      const info = el('div');
      const b = el('b'); const sm = el('small'); const bar = el('div', 'bar'); const fill = el('i'); bar.append(fill);
      info.append(b, sm, bar);
      const mute = toggle(si(t, SEQ.Mute), 'M'); mute.title = 'Muet';
      mute.addEventListener('click', (e) => e.stopPropagation());
      r.append(c, info, mute);
      r.addEventListener('click', () => { S.track = t; buildPage(); refreshTracks(); });
      box.append(r);
      S.rows.push({ r, c, b, sm, fill });
    }
    refreshTracks();
  }
  function refreshTracks() {
    S.rows.forEach((row, t) => {
      const eng = S.P[mi(t, MIX.Engine)].choices[plain(mi(t, MIX.Engine))];
      const algo = S.P[si(t, SEQ.Algo)].choices[plain(si(t, SEQ.Algo))];
      row.b.textContent = `T${t + 1}  ${eng}`;
      row.sm.textContent = algo;
      row.r.classList.toggle('sel', t === S.track);
      row.r.classList.toggle('muted', plain(si(t, SEQ.Mute)) > 0.5);
    });
  }
  function drawRing(t) {
    const row = S.rows[t]; const g = row.c.getContext('2d'); const u = S.ui; if (!u) return;
    const o = 8 + t * 8; const step = u[o], len = Math.max(1, Math.min(64, u[o + 1])), act = u[o + 2], meter = u[o + 3];
    const lo = u[o + 5] >>> 0, mid = u[o + 6] >>> 0, hi = u[o + 7] >>> 0;
    const bit = (s) => (s < 24 ? (lo >>> s) & 1 : s < 48 ? (mid >>> (s - 24)) & 1 : (hi >>> (s - 48)) & 1);
    const any = lo || mid || hi;
    g.clearRect(0, 0, 112, 112);
    const cx = 56, cy = 56, R = 42;
    const muted = plain(si(t, SEQ.Mute)) > 0.5;
    if (any) {
      for (let s = 0; s < len; s++) {
        const a = (Math.PI * 2 * s) / len - Math.PI / 2; const h = bit(s);
        g.fillStyle = s === step ? '#ece5d9' : h ? (muted ? 'rgba(220,163,92,.3)' : '#dca35c') : '#3d3843';
        g.beginPath(); g.arc(cx + Math.cos(a) * R, cy + Math.sin(a) * R, h ? 5 : 3, 0, Math.PI * 2); g.fill();
      }
    } else {
      g.strokeStyle = '#332f38'; g.lineWidth = 2; g.beginPath(); g.arc(cx, cy, R, 0, Math.PI * 2); g.stroke();
      g.strokeStyle = muted ? 'rgba(220,163,92,.3)' : '#dca35c'; g.lineWidth = 4;
      g.beginPath(); g.arc(cx, cy, R, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * ((step % len) / len)); g.stroke();
    }
    g.fillStyle = `rgba(220,163,92,${Math.min(1, act)})`; g.beginPath(); g.arc(cx, cy, 12, 0, Math.PI * 2); g.fill();
    row.fill.style.width = Math.min(100, meter * 160) + '%';
  }

  function buildTabs() {
    const tabs = [['seq', 'Séquence'], ['voice', 'Voix'], ['mix', 'Mixage'], ['fx', 'Effets'], ['mod', 'Modulation']];
    const nav = $('#tabs'); nav.innerHTML = '';
    tabs.forEach(([k, n]) => { const b = el('button', k === S.tab ? 'on' : '', n); b.addEventListener('click', () => { S.tab = k; buildTabs(); buildPage(); }); nav.append(b); });
  }
  function engineRange(t) {
    const e = plain(mi(t, MIX.Engine)); const L = S.L.tracks[t];
    const f = L.eng[e]; let n;
    if (e + 1 < L.eng.length) n = L.eng[e + 1] - f; else { n = 0; while (f + n < S.P.length && S.P[f + n].page === S.P[f].page) n++; }
    return [f, n];
  }
  function buildPage() {
    const pg = $('#page'); pg.innerHTML = '';
    pruneBindings();
    const t = S.track; const tn = `T${t + 1} · `;
    S.pageAlgo = plain(si(t, SEQ.Algo)); S.pageEngine = plain(mi(t, MIX.Engine));
    if (S.tab === 'seq') {
      pg.append(panel(tn + 'Séquence', range(si(t, 0), SEQ.Steps)));
      const first = [SEQ.Steps, SEQ.GFigure, SEQ.FOstinato, SEQ.BSource], last = [SEQ.GFigure, SEQ.FOstinato, SEQ.BSource, SEQ.Count];
      const names = ['Euclide (T1)', 'Glass — processus', 'Frahm — ostinato', 'Basse suiveuse'];
      const a = S.pageAlgo;
      pg.append(panel(tn + names[a], range(si(t, first[a]), last[a] - first[a])));
    } else if (S.tab === 'voice') {
      pg.append(panel(tn + 'Moteur', [mi(t, MIX.Engine)]));
      const [f, n] = engineRange(t);
      groups(f, n).forEach(([s, idx]) => pg.append(panel(tn + s, idx)));
    } else if (S.tab === 'mix') {
      pg.append(panel(tn + 'Mixage', range(mi(t, 1), MIX.Count - 1)));
      const p = el('div', 'panel'); p.append(el('h3', null, 'Basse algorithmique'));
      const row = el('div', 'extract');
      row.append(el('span', null, `Extraire une basse qui suit T${t + 1} vers la piste`));
      const sel = el('select'); for (let k = 0; k < 6; k++) if (k !== t) { const o = el('option', null, 'T' + (k + 1)); o.value = k; sel.append(o); }
      sel.value = String(t === 3 ? 4 : 3);
      const b = el('button', 'btn', 'Extraire la basse');
      b.addEventListener('click', () => post({ type: 'bass', src: t, dst: +sel.value }));
      row.append(sel, b); p.append(row); pg.append(p);
      pg.append(panel('Retours d’effets', [gi(G.EchoRet), gi(G.RevRet), gi(G.Echo2Rev)]));
    } else if (S.tab === 'fx') {
      const idx = S.P.map((d, i) => (d.page === 'FX' ? i : -1)).filter((i) => i >= 0);
      if (idx.length) groups(idx[0], idx.length).forEach(([s, ii]) => pg.append(panel(s, ii)));
    } else {
      const grid = el('div', 'lfos');
      for (let k = 0; k < 4; k++) {
        const col = el('div', 'panel lfo');
        const arm = el('button', 'btn arm' + (S.armed === k ? ' on' : ''), `Assigner LFO ${k + 1}`);
        arm.title = 'Armez, puis tournez n’importe quel bouton : le geste règle la profondeur (double-clic = retirer).';
        arm.style.borderColor = LFOCOL[k];
        arm.addEventListener('click', () => { S.armed = S.armed === k ? -1 : k; buildPage(); });
        const cv = el('canvas'); cv.width = 300; cv.height = 56; S.scopeCanvas = S.scopeCanvas || []; S.scopeCanvas[k] = cv;
        const pp = panel(`LFO ${k + 1}`, range(S.L.lfo[k], 7));
        const dl = el('div', 'dests');
        const items = [...S.mods[k].entries()];
        if (!items.length) dl.textContent = 'Aucune destination.';
        items.forEach(([i, a]) => {
          const r = el('div'); const d = S.P[i];
          r.append(el('span', null, `${d.page} ${d.section} · ${d.name}`), el('span', null, (a > 0 ? '+' : '') + Math.round(a * 100) + '%'));
          const x = el('button', null, '×'); x.title = 'Retirer'; x.addEventListener('click', () => { setMod(k, i, 0); buildPage(); });
          r.append(x); dl.append(r);
        });
        col.append(arm, cv, pp, dl); grid.append(col);
      }
      pg.append(grid);
    }
    refreshTracks();
  }

  function onParamChanged(i) {
    if (!S.L) return;
    const t = S.track;
    if ((S.tab === 'seq' && i === si(t, SEQ.Algo) && plain(i) !== S.pageAlgo) ||
        (S.tab === 'voice' && i === mi(t, MIX.Engine) && plain(i) !== S.pageEngine)) setTimeout(buildPage, 0);
    for (let k = 0; k < 6; k++) if (i === si(k, SEQ.Algo) || i === mi(k, MIX.Engine) || i === si(k, SEQ.Mute)) { refreshTracks(); break; }
  }

  function applyScene(k) {
    const sc = S.L.scenes[k];
    const list = [];
    S.P.forEach((d, i) => { if (d.id !== 'g.play') { S.norm[i] = toNorm(i, d.def); list.push([i, S.norm[i]]); } });
    sc.values.forEach(([i, v]) => { S.norm[i] = toNorm(i, v); list.push([i, S.norm[i]]); });
    post({ type: 'params', list });
    post({ type: 'clearMods' });
    S.mods.forEach((m) => m.clear());
    sc.mods.forEach(([lfo, i, a]) => { S.mods[lfo].set(i, a); post({ type: 'mod', lfo, i, amt: a }); });
    sendWatch();
    S.ctl.forEach((list) => list.forEach((b) => b.f()));
    buildPage(); save();
  }

  // ---------------------------------------------------------------- UI updates from the worklet
  const dec = new TextDecoder();
  function onMessage(m) {
    if (m.type === 'layout') return init(JSON.parse(dec.decode(m.bytes)));
    if (m.type === 'bass') {
      const ch = JSON.parse(dec.decode(m.bytes));
      ch.forEach(([i, v]) => setPlain(i, v));
      return;
    }
    if (m.type === 'ui') {
      S.ui = m.ui;
      if (S.watch) S.watch.forEach((i, k) => S.modNorm.set(i, m.mods[k]));
      if (m.chords) S.chords = JSON.parse(dec.decode(m.chords));
      frame();
    }
  }
  let lastChordHtml = '';
  function frame() {
    const u = S.ui;
    for (let t = 0; t < 6; t++) drawRing(t);
    const cur = u[0];
    const html = S.chords.map((c, k) => `<div class="chord${k === cur ? ' on' : ''}">${c.replace(/[<>&]/g, '')}</div>`).join('');
    if (html !== lastChordHtml) { $('#chords').innerHTML = html; lastChordHtml = html; }
    $('#masterMeter').style.height = Math.min(100, u[3] * 100) + '%';
    for (let k = 0; k < 4; k++) {
      S.scopes[k].push(u[4 + k]); if (S.scopes[k].length > 150) S.scopes[k].shift();
      const cv = S.scopeCanvas && S.scopeCanvas[k];
      if (cv && cv.isConnected) {
        const g = cv.getContext('2d'); g.clearRect(0, 0, 300, 56);
        g.strokeStyle = '#332f38'; g.beginPath(); g.moveTo(0, 28); g.lineTo(300, 28); g.stroke();
        g.strokeStyle = LFOCOL[k]; g.lineWidth = 2; g.beginPath();
        S.scopes[k].forEach((v, x) => { const X = (x / 149) * 300, Y = 28 - v * 24; x ? g.lineTo(X, Y) : g.moveTo(X, Y); });
        g.stroke();
      }
    }
    if (S.watch) S.watch.forEach(refresh);
  }

  // ---------------------------------------------------------------- keyboard
  const KEYMAP = 'awsedftgyhujkolp';
  function noteOn(n) { if (S.held.has(n)) return; S.held.set(n, S.track); post({ type: 'noteOn', t: S.track, n, v: 0.75 }); keyVis(n, true); }
  function noteOff(n) { if (!S.held.has(n)) return; post({ type: 'noteOff', t: S.held.get(n), n }); S.held.delete(n); keyVis(n, false); }
  function keyVis(n, on) { const k = document.querySelector(`[data-n="${n}"]`); if (k) k.classList.toggle('down', on); }
  function buildKeys() {
    const box = $('#keys'); box.innerHTML = '';
    const lo = 36, hi = 96; const whites = [];
    for (let n = lo; n <= hi; n++) if (![1, 3, 6, 8, 10].includes(n % 12)) whites.push(n);
    const ww = 100 / whites.length;
    whites.forEach((n) => { const k = el('div', 'w'); k.dataset.n = n; box.append(k); });
    for (let n = lo; n <= hi; n++) if ([1, 3, 6, 8, 10].includes(n % 12)) {
      const idx = whites.indexOf(n - 1); const k = el('div', 'b'); k.dataset.n = n;
      k.style.left = `calc(${(idx + 1) * ww}% - ${ww * 0.3}%)`; k.style.width = ww * 0.6 + '%'; box.append(k);
    }
    box.addEventListener('pointerdown', (e) => { const n = +e.target.dataset.n; if (n) { noteOn(n); e.target.setPointerCapture(e.pointerId); } });
    box.addEventListener('pointerup', (e) => { const n = +e.target.dataset.n; if (n) noteOff(n); });
    box.addEventListener('pointercancel', (e) => { const n = +e.target.dataset.n; if (n) noteOff(n); });
  }
  window.addEventListener('keydown', (e) => {
    if (e.target.tagName === 'SELECT' || e.repeat || e.metaKey || e.ctrlKey) return;
    if (e.code === 'Space') { e.preventDefault(); const i = gi(G.Play); setPlain(i, plain(i) > 0.5 ? 0 : 1); return; }
    if (e.key === 'z') { S.octave = Math.max(1, S.octave - 1); $('#octLabel').textContent = 'C' + S.octave; return; }
    if (e.key === 'x') { S.octave = Math.min(7, S.octave + 1); $('#octLabel').textContent = 'C' + S.octave; return; }
    const k = KEYMAP.indexOf(e.key.toLowerCase()); if (k >= 0) noteOn(12 * (S.octave + 1) + k);
  });
  window.addEventListener('keyup', (e) => { const k = KEYMAP.indexOf(e.key.toLowerCase()); if (k >= 0) noteOff(12 * (S.octave + 1) + k); });

  async function setupMidi() {
    try {
      if (!navigator.requestMIDIAccess) return;
      const acc = await navigator.requestMIDIAccess();
      const hook = (inp) => { inp.onmidimessage = (ev) => {
        const [st, n, v] = ev.data; const ty = st & 0xf0;
        if (ty === 0x90 && v > 0) { S.held.set(n, S.track); post({ type: 'noteOn', t: S.track, n, v: v / 127 }); keyVis(n, true); }
        else if (ty === 0x80 || (ty === 0x90 && v === 0)) noteOff(n);
      }; };
      acc.inputs.forEach(hook);
      acc.onstatechange = () => acc.inputs.forEach(hook);
    } catch (e) { /* MIDI not available here */ }
  }

  // ---------------------------------------------------------------- boot
  function init(L) {
    S.L = L; S.P = L.params;
    S.norm = S.P.map((d, i) => toNorm(i, d.def));
    load();
    buildHeader(); buildTracks(); buildTabs(); buildPage(); buildKeys(); setupMidi();
    $('#start').hidden = true; $('#app').hidden = false;
  }
  async function start() {
    const msg = $('#startMsg');
    try {
      msg.textContent = 'Chargement du moteur…';
      const ctx = new AudioContext({ latencyHint: 'playback' });
      const resp = await fetch('penombre.wasm');
      if (!resp.ok) throw new Error('penombre.wasm introuvable');
      const total = +resp.headers.get('Content-Length') || 0;
      const reader = resp.body.getReader(); const chunks = []; let got = 0;
      for (;;) { const { done, value } = await reader.read(); if (done) break; chunks.push(value); got += value.length; msg.textContent = `Chargement du moteur… ${(got / 1048576).toFixed(1)} Mo${total ? ' / ' + (total / 1048576).toFixed(1) + ' Mo' : ''}`; }
      const bytes = new Uint8Array(got); let o = 0; chunks.forEach((c) => { bytes.set(c, o); o += c.length; });
      await ctx.audioWorklet.addModule('worklet.js');
      const node = new AudioWorkletNode(ctx, 'penombre', { numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2], processorOptions: { wasm: bytes.buffer } });
      node.port.onmessage = (e) => onMessage(e.data);
      node.onprocessorerror = () => { msg.textContent = 'Erreur du moteur audio.'; $('#start').hidden = false; };
      node.connect(ctx.destination);
      await ctx.resume();
      S.ctx = ctx; S.node = node;
      msg.textContent = 'Initialisation…';
    } catch (e) {
      msg.textContent = 'Impossible de démarrer : ' + e.message;
    }
  }
  $('#startBtn').addEventListener('click', start);
}

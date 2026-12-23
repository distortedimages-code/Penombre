// Pénombre — AudioWorklet : fait tourner le moteur WebAssembly sur le fil audio.
// Messages : voir docs/UI_BRIDGE.md (même protocole que le plugin).
class PenombreProcessor extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const module = new WebAssembly.Module(options.processorOptions.wasm);
    const imports = {};
    for (const imp of WebAssembly.Module.imports(module)) {
      if (!imports[imp.module]) imports[imp.module] = {};
      if (imp.kind === 'function') imports[imp.module][imp.name] = () => 0;
    }
    this.ex = new WebAssembly.Instance(module, imports).exports;
    if (this.ex._initialize) this.ex._initialize();
    this.block = 128;
    this.ex.pnb_create(sampleRate, this.block);
    this.frameSize = this.ex.pnb_ui_frame_size();
    this.watch = [];
    this.view = 1;
    this.tick = 0;
    this.lastChords = '';
    this.lastTuning = -1;
    this.lastPreview = 0;
    this.midiOn = false;  // a Web MIDI output is selected: MIDI events go to the main thread
    this.alive = true;
    this.port.onmessage = (e) => this.onMessage(e.data);
  }

  cstr(ptr) {
    const mem = new Uint8Array(this.ex.memory.buffer);
    let end = ptr;
    while (mem[end] !== 0) end++;
    return mem.slice(ptr, end);
  }

  // bytes (Uint8Array) copied into the wasm heap; returns [ptr, length] (ptr 0 when empty)
  heapBytes(bytes) {
    if (!bytes || !bytes.length) return [0, 0];
    const ptr = this.ex.pnb_malloc(bytes.length);
    new Uint8Array(this.ex.memory.buffer, ptr, bytes.length).set(bytes);
    return [ptr, bytes.length];
  }

  postTuning() {
    this.lastTuning = this.ex.pnb_tuning_version();
    this.port.postMessage({ type: 'tuning', bytes: this.cstr(this.ex.pnb_tuning_json()) });
  }

  onMessage(m) {
    const ex = this.ex;
    switch (m.type) {
      case 'hello': this.port.postMessage({ type: 'layout', bytes: this.cstr(ex.pnb_layout_json()) }); this.lastChords = ''; this.postTuning(); break;
      case 'tuningImport': {  // m.scl, m.kbm: UTF-8 bytes (docs/TUNING.md)
        const [sp, sl] = this.heapBytes(m.scl), [kp, kl] = this.heapBytes(m.kbm);
        ex.pnb_tuning_import(sp, sl, kp, kl);
        if (sp) ex.pnb_free(sp);
        if (kp) ex.pnb_free(kp);
        this.postTuning();
        break;
      }
      case 'tuningClear': ex.pnb_tuning_clear(); this.postTuning(); break;
      case 'midiOut': this.midiOn = !!m.on; if (m.on) ex.pnb_midi_resync(); break;
      case 'midiResync': ex.pnb_midi_resync(); break;
      case 'param': ex.pnb_set_param(m.i, m.v); break;
      case 'params': for (const [i, v] of m.list) ex.pnb_set_param(i, v); break;
      case 'noteOn': ex.pnb_note_on(m.t, m.n, m.v); break;
      case 'noteOff': ex.pnb_note_off(m.t, m.n); break;
      case 'allOff': ex.pnb_all_off(); break;
      case 'expr': ex.pnb_live_expr(m.t, m.n, m.p, m.tm ?? 0.5, m.b ?? 0); break;
      case 'bow': ex.pnb_live_gesture(m.t, m.active ? 1 : 0, m.speed, m.pos, m.pressure); break;
      case 'drone': ex.pnb_set_drone(m.t, m.on ? 1 : 0); break;
      case 'mod': ex.pnb_set_mod(m.lfo, m.i, m.amt); break;
      case 'clearMods': ex.pnb_clear_mods(); break;
      case 'watch': this.watch = m.list; break;
      case 'view': this.view = m.track; break;
      case 'preview': ex.pnb_preview_track(m.track); break;
      case 'bass': this.port.postMessage({ type: 'bass', bytes: this.cstr(ex.pnb_bass_json(m.src, m.dst)) }); break;
      case 'impulse': this.setImpulse(m); break;
      case 'stop': this.alive = false; break;
      default: break;  // 'gesture' : sans objet dans le navigateur
    }
  }

  // Impulse response (Espace room / Corps body) decoded by the page: { slot, L, R, sr }. Copied into the wasm
  // heap and handed to the engine (between two audio blocks, once per file); the convolution kernels are then
  // built in small slices inside pnb_process, so no block takes long.
  setImpulse(m) {
    const ex = this.ex, n = m.L.length;
    if (!n) return;
    const p = ex.pnb_malloc(n * 8);
    if (!p) return;
    const heap = new Float32Array(ex.memory.buffer, p, n * 2);  // fresh view: the memory may have grown
    heap.set(m.L, 0);
    heap.set(m.R || m.L, n);
    ex.pnb_set_impulse(m.slot, p, p + n * 4, n, m.sr);
    ex.pnb_free(p);
  }

  process(inputs, outputs) {
    const out = outputs[0];
    const n = out[0].length;
    const ex = this.ex;
    let midi = null;
    for (let pos = 0; pos < n; pos += this.block) {
      const k = Math.min(this.block, n - pos);
      ex.pnb_process(k);
      if (this.midiOn) {  // MIDI of this block, stamped with its frame on the audio clock (docs/MIDI.md)
        const len = ex.pnb_midi_pack();
        if (len > 0) {
          (midi || (midi = [])).push({ f: currentFrame + pos, b: new Uint8Array(ex.memory.buffer, ex.pnb_midi_buf(), len).slice() });
        }
      }
      // views are made once and only remade if the wasm memory grew: no allocation per audio block
      if (this.buf !== ex.memory.buffer) {
        this.buf = ex.memory.buffer;
        this.outL = new Float32Array(this.buf, ex.pnb_out_l(), this.block);
        this.outR = new Float32Array(this.buf, ex.pnb_out_r(), this.block);
      }
      if (k === this.block) { out[0].set(this.outL, pos); if (out[1]) out[1].set(this.outR, pos); }
      else { out[0].set(this.outL.subarray(0, k), pos); if (out[1]) out[1].set(this.outR.subarray(0, k), pos); }
    }
    if (midi) this.port.postMessage({ type: 'midi', sr: sampleRate, chunks: midi });
    if (++this.tick % 8 === 0) {
      if (ex.pnb_tuning_version() !== this.lastTuning) this.postTuning();
      const frame = new Float32Array(ex.memory.buffer, ex.pnb_ui_frame(this.view), this.frameSize).slice();
      const msg = { type: 'ui', frame, mods: this.watch.map((i) => ex.pnb_get_mod_norm(i)) };
      const key = frame[1] + ':' + Math.floor(frame[2] / 4);
      if (key !== this.lastChords) {
        this.lastChords = key;
        msg.chords = this.cstr(ex.pnb_chords_json());
      }
      const serial = ex.pnb_preview_serial();
      if (serial !== this.lastPreview) {
        this.lastPreview = serial;
        msg.preview = new Float32Array(ex.memory.buffer, ex.pnb_preview(), ex.pnb_preview_floats()).slice();
      }
      this.port.postMessage(msg, [frame.buffer]);
    }
    return this.alive;
  }
}

registerProcessor('penombre', PenombreProcessor);

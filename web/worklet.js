// Penombre — AudioWorklet: runs the WebAssembly engine on the audio thread.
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
    this.watch = [];
    this.tick = 0;
    this.lastChordKey = '';
    this.alive = true;
    this.port.onmessage = (e) => this.onMessage(e.data);
    this.port.postMessage({ type: 'layout', bytes: this.cstr(this.ex.pnb_layout_json()) });
  }

  cstr(ptr) {
    const mem = new Uint8Array(this.ex.memory.buffer);
    let end = ptr;
    while (mem[end] !== 0) end++;
    return mem.slice(ptr, end);
  }

  onMessage(m) {
    const ex = this.ex;
    switch (m.type) {
      case 'param': ex.pnb_set_param(m.i, m.v); break;
      case 'params': for (const [i, v] of m.list) ex.pnb_set_param(i, v); break;
      case 'noteOn': ex.pnb_note_on(m.t, m.n, m.v); break;
      case 'noteOff': ex.pnb_note_off(m.t, m.n); break;
      case 'allOff': ex.pnb_all_off(); break;
      case 'mod': ex.pnb_set_mod(m.lfo, m.i, m.amt); break;
      case 'clearMods': ex.pnb_clear_mods(); break;
      case 'watch': this.watch = m.list; break;
      case 'bass': this.port.postMessage({ type: 'bass', bytes: this.cstr(ex.pnb_bass_json(m.src, m.dst)) }); break;
      case 'stop': this.alive = false; break;
    }
  }

  process(inputs, outputs) {
    const out = outputs[0];
    const n = out[0].length;
    const ex = this.ex;
    for (let pos = 0; pos < n; pos += this.block) {
      const k = Math.min(this.block, n - pos);
      ex.pnb_process(k);
      const buf = ex.memory.buffer;
      const L = new Float32Array(buf, ex.pnb_out_l(), k);
      const R = new Float32Array(buf, ex.pnb_out_r(), k);
      out[0].set(L, pos);
      if (out[1]) out[1].set(R, pos);
    }
    if (++this.tick % 8 === 0) {
      const ui = new Float32Array(ex.memory.buffer, ex.pnb_ui(), 56).slice();
      const mods = this.watch.map((i) => ex.pnb_get_mod_norm(i));
      const msg = { type: 'ui', ui, mods };
      const key = ui[1] + ':' + Math.floor(ui[2] / 16);
      if (key !== this.lastChordKey || this.tick % 240 === 0) {
        this.lastChordKey = key;
        msg.chords = this.cstr(ex.pnb_chords_json());
      }
      this.port.postMessage(msg);
    }
    return this.alive;
  }
}

registerProcessor('penombre', PenombreProcessor);

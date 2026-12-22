// Dying notes in the browser build: every preset of one engine plays a chord for 1.5 s, then is left to ring out
// for 9 s. WebAssembly has no flush-to-zero mode: a state that decays into denormal numbers makes a track several
// times dearer once it is silent. "!!" marks a preset whose release costs clearly more than its playing.
//   node web/bench_tails.mjs <engine index 0..7> ["Preset A,Preset B"]     (% of one core)
import { readFileSync } from 'node:fs';
import { performance } from 'node:perf_hooks';

const SR = 48000, N = 128, E = +process.argv[2], only = process.argv[3]?.split(',');
const mod = new WebAssembly.Module(readFileSync(new URL('./dist/penombre.wasm', import.meta.url))), imports = {};
for (const i of WebAssembly.Module.imports(mod)) if (i.kind === 'function') (imports[i.module] ??= {})[i.name] = () => 0;
const ex = new WebAssembly.Instance(mod, imports).exports;
ex._initialize?.();
ex.pnb_create(SR, N);
const p = ex.pnb_layout_json(), mem = new Uint8Array(ex.memory.buffer);
let end = p;
while (mem[end]) end++;
const L = JSON.parse(new TextDecoder().decode(mem.slice(p, end))), eng = L.engines[E];
const id = new Map(L.params.map((d, i) => [d.id, i])), set = (i, v) => ex.pnb_set_param(i, ex.pnb_to_norm(i, v));
const cost = (s) => { const t = performance.now(); for (let b = 0; b < SR / N * s; b++) ex.pnb_process(N); return (performance.now() - t) / 10 / s; };
const chord = [48, 55, 60, 64, 67];
let bad = 0;
for (const pr of eng.presets) {
  if (only && !only.includes(pr.name)) continue;
  ex.pnb_all_off();
  L.params.forEach((d, i) => { if (d.id.startsWith('t1.')) set(i, d.def); });
  set(id.get('t1.mix.engine'), E);
  set(id.get('t1.mute'), 1);
  for (const [n, v] of pr.values) { const i = id.get(/^(vfx|mix)\./.test(n) ? 't1.' + n : `t1.${eng.id}.${n}`); if (i !== undefined) set(i, v); }
  cost(0.3);
  for (const n of chord) ex.pnb_note_on(0, n, 0.7);
  const play = cost(1.5);
  for (const n of chord) ex.pnb_note_off(0, n);
  const tail = Array.from({ length: 6 }, () => cost(1.5)), slow = Math.max(...tail) > play * 1.5 + 4;
  if (slow) bad++;
  console.log(`${slow ? '!!' : '  '} ${pr.name.padEnd(26)} playing ${play.toFixed(1).padStart(5)}   ringing out ${tail.map((x) => x.toFixed(0)).join(' ')}`);
}
process.exit(bad ? 1 : 0);

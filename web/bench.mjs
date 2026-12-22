// Cost of each factory scene in the browser build (web/dist/penombre.wasm), in 128-frame blocks like the AudioWorklet.
//   node web/bench.mjs [seconds=12] [scene|all] [quality 0 Eco,1 High,2 Ultra] [solo]
// "mean": share of one core. "p99" / "max": the 99th percentile and the slowest block, in % of the time one block
// lasts (above 100 % the browser drops audio). "solo": the scene again with each track alone.
// Impulse responses are not loaded (Space and Body convolutions are not counted).
import { readFileSync } from 'node:fs';
import { performance } from 'node:perf_hooks';

const SR = 48000, N = 128, secs = +(process.argv[2] || 12), which = process.argv[3] || 'all';
const quality = process.argv[4] === undefined ? null : +process.argv[4], solo = process.argv[5] === 'solo';
const mod = new WebAssembly.Module(readFileSync(new URL('./dist/penombre.wasm', import.meta.url)));
const imports = {};
for (const i of WebAssembly.Module.imports(mod)) if (i.kind === 'function') (imports[i.module] ??= {})[i.name] = () => 0;

function make() {
  const ex = new WebAssembly.Instance(mod, imports).exports;
  ex._initialize?.();
  ex.pnb_create(SR, N);
  const p = ex.pnb_layout_json(), mem = new Uint8Array(ex.memory.buffer);  // (view made after the call: the memory may grow)
  let e = p; while (mem[e]) e++;
  return { ex, L: JSON.parse(new TextDecoder().decode(mem.slice(p, e))) };
}
function run(k, soloTrack = -1) {
  const { ex, L } = make(), sc = L.scenes[k];
  const id = new Map(L.params.map((d, i) => [d.id, i])), set = (i, v) => ex.pnb_set_param(i, ex.pnb_to_norm(i, v));
  sc.values.forEach(([i, v]) => set(i, v));
  sc.mods.forEach(([l, i, a]) => ex.pnb_set_mod(l, i, a));
  if (quality !== null) set(id.get('g.quality'), quality);
  if (soloTrack >= 0) for (let t = 0; t < 6; t++) if (t !== soloTrack) set(id.get(`t${t + 1}.mute`), 1);
  set(id.get('g.play'), 1);
  const warm = Math.round(2 * SR / N), n = Math.round(secs * SR / N), dt = new Float64Array(n);
  for (let b = 0; b < warm; b++) ex.pnb_process(N);
  for (let b = 0; b < n; b++) { const t0 = performance.now(); ex.pnb_process(N); dt[b] = performance.now() - t0; }
  const ms = N / SR * 1000, mean = dt.reduce((a, x) => a + x, 0) / n;
  dt.sort();
  return { name: sc.name, mean: 100 * mean / ms, p99: 100 * dt[Math.floor(n * 0.99)] / ms, max: 100 * dt[n - 1] / ms };
}
const f = (x) => x.toFixed(1).padStart(7);
const { L } = make();
const list = which === 'all' ? L.scenes.map((_, k) => k) : which.split(',').map((x) => +x - 1);
console.log('scene                        mean%   p99%    max%');
for (const k of list) {
  const r = run(k);
  console.log(`${String(k + 1).padStart(2)} ${r.name.padEnd(22)} ${f(r.mean)} ${f(r.p99)} ${f(r.max)}`);
  if (solo) for (let t = 0; t < 6; t++) { const s = run(k, t); console.log(`     only T${t + 1}             ${f(s.mean)} ${f(s.p99)} ${f(s.max)}`); }
}

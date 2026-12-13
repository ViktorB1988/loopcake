// Node benchmark: loads the same wasm the browser uses and times render() for a 4-track demo (real-time budget per block shown).
const fs = require('fs');
const mod = new WebAssembly.Module(fs.readFileSync(__dirname + '/engine.wasm'));
console.log('imports:', WebAssembly.Module.imports(mod).map(i => i.module + '.' + i.name).join(', ') || '(none)');
const imports = {};
for (const i of WebAssembly.Module.imports(mod)) {
  imports[i.module] ??= {};
  imports[i.module][i.name] = i.name === 'proc_exit' ? (c) => { throw new Error('exit ' + c); } : () => 0;
}
const inst = new WebAssembly.Instance(mod, imports);
const e = inst.exports;
if (e._initialize) e._initialize();
const SR = 48000, BLOCK = 128;
e.spike_init(SR);
e.spike_demo();
e.spike_play(1);
const budgetMs = BLOCK / SR * 1000;
const blocks = 20000;
let peak = 0, max = 0, sum = 0;
const l = () => new Float32Array(e.memory.buffer, e.spike_left(), BLOCK);
for (let b = 0; b < blocks; ++b) {
  const t0 = process.hrtime.bigint();
  e.spike_render(BLOCK);
  const dt = Number(process.hrtime.bigint() - t0) / 1e6;
  sum += dt; if (dt > max) max = dt;
  if (b > 100) for (const x of l()) peak = Math.max(peak, Math.abs(x));
}
console.log(`peak ${peak.toFixed(3)}  blocks ${blocks}  avg ${(sum / blocks * 1000).toFixed(1)} us  max ${(max * 1000).toFixed(0)} us  budget ${(budgetMs * 1000).toFixed(0)} us  -> avg load ${(sum / blocks / budgetMs * 100).toFixed(1)} %`);

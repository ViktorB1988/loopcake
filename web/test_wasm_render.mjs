// Compares engine::Core rendered natively (MSVC, build_tests/Release/CoreRender.exe) with the same scenarios rendered by the wasm build
// (web/spike/render.wasm, build with web/build_render.sh). Differences come from libm / compiler float behaviour; they must stay tiny.
// Usage: node web/test_wasm_render.mjs        Thresholds: max |diff| <= MAX_ABS and RMS(diff) / RMS(signal) <= MAX_REL
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const MAX_ABS = 2e-3, MAX_REL = 1e-3;
const exe = path.join(root, 'build_tests/Release/CoreRender.exe');
const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'corerender_'));
execFileSync(exe, [dir], { stdio: 'pipe' });
const names = fs.readFileSync(path.join(dir, 'names.txt'), 'utf8').trim().split(/\r?\n/);

const mod = new WebAssembly.Module(fs.readFileSync(path.join(root, 'web/spike/render.wasm')));
const e = new WebAssembly.Instance(mod, { env: { emscripten_notify_memory_growth() {} }, wasi_snapshot_preview1: { clock_time_get: () => 0 } }).exports;
e._initialize?.();
const count = e.cr_count();
const cstr = (p) => { const m = new Uint8Array(e.memory.buffer); let s = ''; while (m[p]) s += String.fromCharCode(m[p++]); return s; };

let failures = 0, worstAbs = 0, worstRel = 0;
if (count !== names.length) { console.log(`FAIL scenario count: wasm ${count} vs native ${names.length}`); process.exit(1); }
for (let i = 0; i < count; ++i) {
  const name = cstr(e.cr_name(i));
  const n = e.cr_render(i);
  const wasm = new Float32Array(e.memory.buffer, e.cr_data(), n).slice();
  const buf = fs.readFileSync(path.join(dir, `scn_${i}.f32`));
  const native = new Float32Array(buf.buffer, buf.byteOffset, buf.byteLength / 4);
  let maxAbs = 0, se = 0, ss = 0, peak = 0;
  if (native.length !== wasm.length || name !== names[i]) { console.log(`FAIL ${name}: length/name differs`); failures++; continue; }
  for (let k = 0; k < n; ++k) {
    const d = wasm[k] - native[k];
    if (!Number.isFinite(wasm[k])) maxAbs = Infinity;
    maxAbs = Math.max(maxAbs, Math.abs(d)); se += d * d; ss += native[k] * native[k]; peak = Math.max(peak, Math.abs(native[k]));
  }
  const rel = Math.sqrt(se / Math.max(ss, 1e-30));
  const silent = peak < 1e-4;
  const ok = maxAbs <= MAX_ABS && (rel <= MAX_REL || ss === 0) && !silent;
  worstAbs = Math.max(worstAbs, maxAbs); worstRel = Math.max(worstRel, ss ? rel : 0);
  if (!ok) { failures++; console.log(`FAIL ${name}: max |diff| ${maxAbs.toExponential(2)}, relative RMS ${rel.toExponential(2)}, peak ${peak.toFixed(3)}${silent ? ' (SILENT)' : ''}`); }
}
console.log(`${count} scenarios, worst max |diff| ${worstAbs.toExponential(2)}, worst relative RMS ${worstRel.toExponential(2)} (limits ${MAX_ABS}, ${MAX_REL})`);
console.log(failures === 0 ? 'WASM RENDER MATCHES NATIVE' : failures + ' FAILURES');
process.exit(failures ? 1 : 0);

// Checks the three sides of the snapshot against each other:
//   desktop loader (SnapshotDump, C++ ProjectFile)  ==  TypeScript loader (web/snapshot.mjs)  ==  wasm reader/writer round trip.
// Usage: node web/test_snapshot.mjs [extra.dawproj ...]      (needs build/SnapshotDump_artefacts/Release/SnapshotDump.exe and web/spike/engine.wasm)
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { parseProject } from './model.mjs';
import { writeSnapshot } from './snapshot.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const dumpExe = path.join(root, 'build/SnapshotDump_artefacts/Release/SnapshotDump.exe');
const wasmFile = path.join(root, 'web/spike/engine.wasm');
const files = [path.join(root, 'tests/fixtures/all_features.dawproj'), path.join(root, 'tests/fixtures/model_features.dawproj'), ...process.argv.slice(2)];

const mod = new WebAssembly.Module(fs.readFileSync(wasmFile));
const e = new WebAssembly.Instance(mod, { env: { emscripten_notify_memory_growth() {} }, wasi_snapshot_preview1: { clock_time_get: () => 0 } }).exports;
e._initialize?.();
e.spike_init(48000);

let failures = 0;
const check = (ok, msg) => { if (!ok) { failures++; console.log('  FAIL', msg); } };
const same = (a, b) => a.length === b.length && a.every((v, i) => Object.is(v, b[i]) || v === b[i]);   // (-0 == 0 is fine)

for (const file of files) {
  console.log(path.basename(file));
  const text = fs.readFileSync(file, 'utf8');
  const tmp = path.join(os.tmpdir(), 'snapshot_dump.bin');
  execFileSync(dumpExe, ['dump', file, tmp], { stdio: 'pipe' });
  const buf = fs.readFileSync(tmp);
  const desktop = new Float64Array(buf.buffer, buf.byteOffset, buf.byteLength / 8);

  const song = parseProject(JSON.parse(text));
  const web = writeSnapshot(song);
  check(web.length === desktop.length, `length: web ${web.length} vs desktop ${desktop.length}`);
  let firstDiff = -1;
  for (let i = 0; i < Math.min(web.length, desktop.length); ++i) if (!(web[i] === desktop[i])) { firstDiff = i; break; }
  check(firstDiff < 0, `first difference at index ${firstDiff}: web ${web[firstDiff]} vs desktop ${desktop[firstDiff]}`);

  // wasm: read the web snapshot and write it back out; must be identical
  const inPtr = e.malloc(web.byteLength), outPtr = e.malloc(web.byteLength + 8192);
  new Float64Array(e.memory.buffer, inPtr, web.length).set(web);
  const n = e.spike_snapshot_roundtrip(inPtr, web.length, outPtr, web.length + 1024);
  const back = new Float64Array(e.memory.buffer, outPtr, Math.max(0, n)).slice();
  check(n === web.length && same(Array.from(back), Array.from(web)), `wasm round trip (${n} vs ${web.length})`);

  // wasm: load into the engine and render something
  const tracks = e.spike_load_snapshot(inPtr, web.length);
  check(tracks === song.tracks.length, `wasm track count ${tracks}`);
  e.spike_play(1);
  let peak = 0;
  for (let b = 0; b < 600; ++b) { e.spike_render(128); for (const x of new Float32Array(e.memory.buffer, e.spike_left(), 128)) peak = Math.max(peak, Math.abs(x)); }
  console.log(`  ${song.tracks.length} tracks, ${web.length} doubles, wasm peak ${peak.toFixed(3)}`);
  check(peak > 0.0001, 'engine is silent after loading the snapshot');
  e.spike_play(0);
  e.free(inPtr); e.free(outPtr);

  // truncated data must be rejected, not crash
  const cut = e.malloc(8 * 64);
  new Float64Array(e.memory.buffer, cut, 64).set(web.subarray(0, 64));
  check(e.spike_load_snapshot(cut, 64) === -1, 'truncated snapshot was accepted');
  e.free(cut);
}
console.log(failures === 0 ? 'ALL SNAPSHOT CHECKS PASSED' : failures + ' FAILURES');
process.exit(failures === 0 ? 0 : 1);

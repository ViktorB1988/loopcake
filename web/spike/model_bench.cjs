// How expensive is it to hand a whole song to the wasm engine? (Runs on the audio thread in the worklet, so it must stay far below one block, 2.7 ms.)
const fs = require('fs');
const mod = new WebAssembly.Module(fs.readFileSync(__dirname + '/engine.wasm'));
const imports = { env: { emscripten_notify_memory_growth: () => {} }, wasi_snapshot_preview1: { clock_time_get: () => 0 } };
const e = new WebAssembly.Instance(mod, imports).exports;
if (e._initialize) e._initialize();
e.spike_init(48000);

function makeSong(tracks, clips, notes) {
  const song = { version: 2, bpm: 120, tracks: [] };
  for (let t = 0; t < tracks; ++t) {
    const tr = { name: 'Track ' + t, instrument: ['synth', 'drums', 'piano'][t % 3], volume: 0.8, clips: [] };
    for (let c = 0; c < clips; ++c) {
      const cl = { start: c * 4, length: 4, notes: [] };
      for (let n = 0; n < notes; ++n) cl.notes.push([n * 0.125, 0.25, 36 + (n * 7) % 48, 0.5 + (n % 5) / 10]);
      tr.clips.push(cl);
    }
    song.tracks.push(tr);
  }
  return song;
}
function flat(song) {
  const a = [song.bpm, song.tracks.length];
  for (const t of song.tracks) { a.push(['synth', 'drums', 'piano'].indexOf(t.instrument) === 1 ? 1 : t.instrument === 'piano' ? 2 : 0, t.volume, t.clips.length);
    for (const c of t.clips) { a.push(c.start, c.length, 0, c.notes.length); for (const n of c.notes) a.push(...n); } }
  return Float64Array.from(a);
}
const time = (f, reps) => { f(); const t0 = process.hrtime.bigint(); for (let i = 0; i < reps; ++i) f(); return Number(process.hrtime.bigint() - t0) / 1e6 / reps; };
const enc = new TextEncoder();

console.log('block budget at 48 kHz / 128 samples = 2.67 ms\n');
console.log('scenario                      notes   json KB | JS stringify  JS parse | wasm: json->Song  flat->Song  (+copy in)');
for (const [name, T, C, N] of [['small song', 8, 8, 16], ['typical', 8, 24, 32], ['large', 8, 60, 64], ['extreme', 8, 150, 128]]) {
  const song = makeSong(T, C, N), notes = T * C * N;
  const text = JSON.stringify(song), bytes = enc.encode(text), fl = flat(song);
  const reps = notes > 20000 ? 5 : 30;
  const tStr = time(() => JSON.stringify(song), reps);
  const tPar = time(() => JSON.parse(text), reps);
  const tJson = time(() => { const p = e.malloc(bytes.length + 1); new Uint8Array(e.memory.buffer, p, bytes.length).set(bytes); e.spike_load_json(p, bytes.length); e.free(p); }, reps);
  const tFlat = time(() => { const p = e.malloc(fl.byteLength); new Float64Array(e.memory.buffer, p, fl.length).set(fl); e.spike_load_flat(p); e.free(p); }, reps);
  console.log(`${name.padEnd(28)} ${String(notes).padStart(6)} ${(bytes.length / 1024).toFixed(0).padStart(8)} | ${tStr.toFixed(2).padStart(9)} ms ${tPar.toFixed(2).padStart(7)} ms | ${tJson.toFixed(2).padStart(10)} ms ${tFlat.toFixed(2).padStart(10)} ms`);
}

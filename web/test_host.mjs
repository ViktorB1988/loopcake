// Runs web/host/worklet.js (the real AudioWorklet code) in Node with fake audio globals and checks the message protocol:
// snapshot loading, transport, position, live MIDI timing, recording, solo, bad data.
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';
import { parseProject } from './model.mjs';
import { writeSnapshot } from './snapshot.mjs';

const dir = path.dirname(fileURLToPath(import.meta.url));
const SR = 48000;
let failures = 0;
const check = (ok, msg) => { if (!ok) { failures++; console.log('  FAIL', msg); } };

// --- fake AudioWorkletGlobalScope
let Processor, posted = [];
const sandbox = {
  sampleRate: SR, currentTime: 0, console, BigInt, DataView, Float32Array, Float64Array, WebAssembly, Math,
  AudioWorkletProcessor: class { constructor() { this.port = { postMessage: (m) => posted.push(m), onmessage: null }; } },
  registerProcessor: (name, cls) => { Processor = cls; },
};
vm.createContext(sandbox);
vm.runInContext(fs.readFileSync(path.join(dir, 'host/worklet.js'), 'utf8'), sandbox);
const module = new WebAssembly.Module(fs.readFileSync(path.join(dir, 'host/engine.wasm')));
const proc = new Processor({ processorOptions: { module } });
const send = (m) => proc.port.onmessage({ data: m });
const out = [new Float32Array(128), new Float32Array(128)];
let globalSample = 0;
const run = (blocks, onBlock) => {
  for (let b = 0; b < blocks; ++b) {
    sandbox.currentTime = globalSample / SR;
    proc.process([], [out]);
    onBlock?.(out[0], globalSample);
    globalSample += 128;
  }
};
const last = (type) => posted.filter((m) => m.type === type).at(-1);

check(posted.some((m) => m.type === 'ready'), 'worklet announces ready');

// --- snapshot
const fixture = JSON.parse(fs.readFileSync(path.join(dir, '../tests/fixtures/all_features.dawproj'), 'utf8'));
const snap = writeSnapshot(parseProject(fixture));
send({ type: 'snapshot', id: 7, data: snap });
check(last('snapshotLoaded')?.id === 7 && last('snapshotLoaded')?.tracks === 8, 'fixture snapshot accepted with 8 tracks');
send({ type: 'snapshot', id: 8, data: snap.subarray(0, 50).slice() });
check(last('snapshotLoaded')?.id === 8 && last('snapshotLoaded')?.tracks === -1, 'truncated snapshot rejected');

// --- transport: play, position advances, meters show signal
send({ type: 'set', playing: true, metronome: false });
let peak = 0;
run(1000, (l) => { for (const x of l) peak = Math.max(peak, Math.abs(x)); });
const st = last('status');
const expectedBeats = (1000 * 128) / SR * (parseProject(fixture).bpm / 60);
check(peak > 0.01, 'playing produces sound');
check(st && Math.abs(st.beats - expectedBeats) < 0.2, `position ${st?.beats?.toFixed(2)} ~ ${expectedBeats.toFixed(2)} beats`);
check(st && st.peaks.length === 17 && st.peaks.some((p) => p > 0), 'status carries meter peaks');
send({ type: 'position', beats: 1 });
run(2);
check(Math.abs(last('status').beats - 1) < 0.1, 'position can be set');
send({ type: 'set', playing: false });
run(40);
send({ type: 'solo', clips: [[0, 0]] }); send({ type: 'set', soloTrack: 2 }); send({ type: 'solo', clips: [] }); send({ type: 'set', soloTrack: -1 }); send({ type: 'panic' });
run(5);

// --- live MIDI timing: an empty drum track, a kick at audio time 0.5 s (+ the queue latency)
const lone = parseProject({ tracks: [{ instrument: 'drums', clips: [] }] });
send({ type: 'snapshot', id: 9, data: writeSnapshot(lone) });
send({ type: 'set', armed: 0, midiLatency: 0.010, playing: false });
let pre = 0; const per = []; run(10, (l) => { let m = 0; for (const x of l) m = Math.max(m, Math.abs(x)); per.push(m.toFixed(3)); pre = Math.max(pre, m); });
const t0 = globalSample / SR;
const at = Math.ceil((t0 + 0.2) * 1000) / 1000;            // some time in the future of the next blocks
send({ type: 'midi', at, status: 0x90, d1: 36, d2: 120 });
let onset = -1;
run(Math.ceil(0.5 * SR / 128), (l, base) => { if (onset < 0) for (let i = 0; i < 128; ++i) if (Math.abs(l[i]) > 1e-5) { onset = base + i; break; } });
const expected = Math.round((at + 0.010) * SR);
check(onset >= 0 && Math.abs(onset - expected) <= 1, `live note onset at sample ${onset}, expected ${expected}`);

// --- recording: arm, record, play a note; the recorded event carries the transport sample position
send({ type: 'snapshot', id: 10, data: writeSnapshot(lone) });
send({ type: 'set', armed: 0, metronome: false, recording: true });
send({ type: 'position', beats: 0 });
send({ type: 'set', playing: true });
run(10);
posted.length = 0;
const at2 = globalSample / SR + 0.1;
send({ type: 'midi', at: at2, status: 0x90, d1: 40, d2: 100 });
run(Math.ceil(0.3 * SR / 128) + 40);
const rec = posted.filter((m) => m.type === 'recorded').flatMap((m) => Array.from(m.events));
check(rec.length === 4 && rec[1] === 0x90 && rec[2] === 40 && rec[3] === 100, 'recorded note arrives');
check(rec.length === 4 && Math.abs(rec[0] - (0.1 + 0.010) * SR - 10 * 128) < 4, `recorded position ${rec[0]} (the 10 blocks before + 0.110 s)`);

// --- the arpeggiator reports which held notes it plays, also an octave up
const arped = parseProject({ bpm: 120, tracks: [{ instrument: 'synth', arp: { on: true, rate: 2, octaves: 2, gate: 0.5 }, clips: [{ start: 0, length: 4, notes: [[0, 4, 60, 1]] }] }] });
send({ type: 'set', recording: false, playing: false });
send({ type: 'snapshot', id: 11, data: writeSnapshot(arped) });
send({ type: 'position', beats: 0 });
send({ type: 'set', playing: true, arpDelay: 0 });
posted.length = 0;
run(Math.ceil(SR / 128));
const arps = posted.filter((m) => m.type === 'status').map((m) => m.arp);
check(arps.some((a) => a.some(([k, level]) => k === 60 && level === 1)), 'the held note lights when the arpeggiator plays it');
check(arps.every((a) => a.every(([k]) => k === 60)), 'only the held note, whatever octave sounds');
check(arps.some((a) => a.length === 0), 'and it goes out between the steps');

console.log(failures === 0 ? 'ALL HOST CHECKS PASSED' : failures + ' FAILURES');
process.exit(failures === 0 ? 0 : 1);

// Tests of the "Melodies for inspiration": the merge (as tests/CloudClientTest.cpp), the edits, the copy in the browser,
// the sync against a real cloud service and the take of the recorder.  Run: node web/test_melodies.mjs
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import * as M from './model.mjs';
import { document as doc, merge, same, idOf, run, syncStore } from './app/melody-sync.mjs';
import * as Mel from './app/melodies.mjs';
import { Take, recorderSound, clampBpm, noteLabels } from './app/melody-take.mjs';
import { CloudApi } from './app/cloud-api.mjs';
import { KeyHold } from './app/key-hold.mjs';
import { writeSnapshot } from './snapshot.mjs';
import { Store } from '../server/store.mjs';
import { createServer } from '../server/cloud.mjs';

// ---- merge (the cases of the Windows test)
const entry = (id, name, changed) => ({ id, name, changed });
const names = (d) => d.entries.map((e) => e.name).join(' ');
assert.equal(names(merge(doc([entry('n', 'new', 5), entry('a', 'a', 1)]), doc([entry('a', 'a', 1), entry('b', 'b', 1)]))), 'new a b', 'both sides are kept');
assert.equal(names(merge(doc([entry('a', 'old', 1)]), doc([entry('a', 'renamed', 2)]))), 'renamed', 'the later change counts');
assert.equal(names(merge(doc([entry('a', 'renamed', 3)]), doc([entry('a', 'old', 1)]))), 'renamed', 'also when it is mine');
assert.equal(names(merge(doc([], { a: 9 }), doc([entry('a', 'a', 1), entry('b', 'b', 1)]))), 'b', 'removed stays removed');
assert.equal(names(merge(doc([entry('b', 'b', 1), entry('a', 'a', 1)], {}, 7), doc([entry('a', 'a', 1), entry('b', 'b', 1)]))), 'b a', 'my new order');
assert.equal(names(merge(doc([entry('b', 'b', 1), entry('a', 'a', 1)]), doc([entry('a', 'a', 1), entry('b', 'b', 1)], {}, 7))), 'a b', 'their new order');
const once = merge(doc([entry('a', 'a', 1)], { z: 4 }), {});
assert.ok(same(merge(once, once), once), 'merging again changes nothing');
assert.equal(names(merge(doc([entry('a', 'back', 12)]), doc([], { a: 9 }))), 'back', 'changed after it was removed: it stays');
assert.ok(same({ a: 1, b: [2] }, { b: [2], a: 1 }) && !same({ a: [1, 2] }, { a: [2, 1] }));
assert.equal(idOf({ name: 'x', melody: {} }), idOf({ name: 'x', melody: {} }));

// ---- entries and edits
const track = { ...M.newTrack('Keys'), instrument: 2, volumeAuto: [{ beat: 0, value: 1 }], autoSlot: 3 };
const clip = M.newClip(8, 8); clip.lane = 1; clip.name = 'Hook'; clip.notes = [M.newNote(0, 1, 60), M.newNote(1, 0.5, 64)];
track.clips = [M.newClip(0, 4), clip];
const sound = Mel.melodySound(track, 1);
assert.equal(sound.clips.length, 1);
assert.deepEqual([sound.clips[0].start, sound.clips[0].lane, sound.volumeAuto.length, sound.autoSlot], [0, 0, 0, -1]);
assert.equal(clip.start, 8, 'the song is not touched');
let d = Mel.addMelodies(doc(), [sound], 100);
d = Mel.addMelodies(d, [{ ...sound, clips: [{ ...sound.clips[0], name: '' }] }], 101);
assert.deepEqual(d.entries.map((e) => e.name), ['Piano 2', 'Hook'], 'the newest first');
assert.ok(d.entries[0].id && d.entries[0].id !== d.entries[1].id && !d.entries[0].id.includes('-'));
assert.deepEqual(Object.keys(d.entries[1].melody).includes('tracks'), true);
const [first, hook] = d.entries.map((e) => e.id);
const read = Mel.readEntry(d.entries[1]);
assert.deepEqual([read.name, read.category, read.clip.length, read.clip.notes.length, read.sound.instrument], ['Hook', '', 8, 2, 2]);
assert.equal(Mel.readEntry({ id: 'q', name: 'from the future', melody: { nothing: 1 } }), null);
assert.equal(Mel.renameMelody(d, first, 'Piano 2', 200), null, 'no change');
assert.equal(Mel.renameMelody(d, first, '', 200), null);
let e = Mel.renameMelody(d, first, 'Riff', 200);
assert.deepEqual([e.entries[0].name, e.entries[0].changed, e.entries[1].changed, e.ordered], ['Riff', 200, 100, 0]);
e = Mel.setCategory(e, hook, 'Intros', 300);
assert.equal(e.entries[1].category, 'Intros');
assert.equal('category' in Mel.setCategory(e, hook, '', 301).entries[1], false);
const moved = Mel.moveMelody(e, first, hook, 400);
assert.deepEqual([moved.entries.map((x) => x.id), moved.entries[1].category, moved.ordered, moved.entries[1].changed], [[hook, first], 'Intros', 400, 400]);
const gone = Mel.removeMelody(moved, hook, 500);
assert.deepEqual([gone.entries.length, gone.deleted[hook]], [1, 500]);
assert.equal(merge(gone, e).entries.length, 1, 'removed here: it does not come back');
// entries that cannot be read are kept by every edit
const foreign = { id: 'f', name: 'later', changed: 1, melody: { v: 9 }, more: true };
const withForeign = Mel.addMelodies(doc([foreign]), [sound], 1);
assert.deepEqual(Mel.removeMelody(withForeign, withForeign.entries[0].id, 2).entries, [foreign]);
assert.equal(Mel.readAll(withForeign).length, 1);
// categories
const list = [{ category: 'b10' }, { category: '' }, { category: 'b2' }, { category: 'b2' }];
assert.deepEqual(Mel.grouped(list).map((g) => [g.category, g.items.length]), [['', 1], ['b2', 2], ['b10', 1]]);
assert.equal(Mel.grouped([{ category: '' }])[0].headed, false);

// ---- the copy in the browser
const memory = () => {
  const kept = new Map();
  return { kept, backend: { async transaction(fn) { const next = fn(kept.get('doc'), (k, v) => kept.set(k, v)); if (next !== null) kept.set('doc', next); } } };
};
const m = memory(), store = new Mel.MelodyStore(m.backend);
assert.deepEqual(await store.load(), doc());
assert.equal(m.kept.size, 0, 'reading writes nothing');
await store.update((x) => Mel.addMelodies(x, [sound], 1));
assert.equal((await store.load()).entries.length, 1);
m.kept.set('doc', '{ broken');
assert.equal((await store.load()).entries.length, 0);
await store.update((x) => Mel.addMelodies(x, [sound], 1));
assert.ok([...m.kept.entries()].some(([k, v]) => k.startsWith('broken-') && v === '{ broken'), 'what cannot be read is put aside');
const failing = new Mel.MelodyStore({ async transaction() { throw new Error('full'); } });
await assert.rejects(failing.update((x) => x), /full/);

// ---- against the cloud service
const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'loopcake-melodies-'));
const cloud = new Store(dir);
const server = createServer({ store: cloud }).listen(0, '127.0.0.1');
await new Promise((ok) => server.on('listening', ok));
const base = `http://127.0.0.1:${server.address().port}/api/`;
const computer = () => new CloudApi({ base, storage: { getItem: () => null, setItem() {}, removeItem() {} } });
const api = computer(), password = 'test-password-1';
await api.accept(cloud.invite('tess'), password);
assert.equal(names(await run(api, doc())), '');
assert.equal((await api.melodies()).rev, 0, 'nothing goes up of nothing');
await run(api, doc([entry('a', 'a', 1)]));
assert.equal(names(await run(api, doc([entry('b', 'b', 1)]))), 'b a', 'a second computer gets both');
assert.equal(names(await run(api, doc([entry('a', 'a', 1)], { b: 2 }))), 'a', 'a removal is passed on');
assert.equal(names(await run(api, doc([entry('b', 'b', 1)]))), 'a', 'and it does not come back');
const rev = (await api.melodies()).rev;
await run(api, doc([entry('a', 'a', 1)]));
assert.equal((await api.melodies()).rev, rev, 'nothing new: nothing is written');
// another computer is quicker between reading and writing
let raced = false;
const racing = { melodies: () => api.melodies(), async putMelodies(data, b) { if (!raced) { raced = true; await run(computer_, doc([entry('r', 'r', 1)])); } return api.putMelodies(data, b); } };
const computer_ = computer();
await computer_.signIn('tess', password);
assert.equal(names(await run(racing, doc([entry('s', 's', 1)]))), 's r a');
// the sync of a store keeps what is edited while it runs
const two = new Mel.MelodyStore(memory().backend);
await two.update((x) => Mel.addMelodies(x, [sound], 5));
const slow = { async melodies() { const got = await api.melodies(); await two.update((x) => Mel.addMelodies(x, [sound], 6)); return got; }, putMelodies: (a, b) => api.putMelodies(a, b) };
const first_ = await syncStore(slow, two);
assert.deepEqual(first_, { changed: true, again: true });
assert.equal((await two.load()).entries.length, 5);
assert.deepEqual(await syncStore(api, two), { changed: false, again: false });
assert.equal(JSON.parse((await api.melodies()).data).entries.length, 5);
// failures leave the store as it was
const before = await two.load();
await assert.rejects(syncStore({ async melodies() { return { rev: 1, data: 'not json' }; } }, two));
await assert.rejects(syncStore({ async melodies() { throw Object.assign(new Error('gone'), { status: 401 }); } }, two));
assert.deepEqual(await two.load(), before);
server.close(); server.closeAllConnections();
fs.rmSync(dir, { recursive: true, force: true });

// ---- the take of the recorder
assert.deepEqual([clampBpm('90', 120), clampBpm(39, 120), clampBpm(999, 120), clampBpm(92.6, 120), clampBpm('', 93.5), clampBpm('abc', 93.5)], [90, 40, 240, 93, 93.5, 93.5]);
const sr = 1000, bpm = 60, options = { bpm, sampleRate: sr, offsetSeconds: 0 };   // (one beat = 1000 samples)
const on = (beat, pitch) => [beat * sr, 0x90, pitch, 100], off = (beat, pitch) => [beat * sr, 0x80, pitch, 0];
const take = new Take(4);
assert.equal(take.start(false, options), 0);
take.events.push(...on(-2, 50), ...off(-1, 50), ...on(-0.5, 60), ...off(1.1, 60), ...on(2.1, 62));
assert.deepEqual(take.all(3).map((n) => [n.pitch, +n.start.toFixed(2), +n.length.toFixed(2)]), [[60, 0, 1.1], [62, 2.1, 0.9]]);
take.stop(5, 0.5);
assert.deepEqual(take.notes.map((n) => [n.start, n.length]), [[0, 1], [2, 3]]);
assert.equal(take.length(), 8);
assert.equal(take.start(true, options), 8, 'more of it starts behind the last bar');
take.events.push(...on(9.1, 65), ...off(10, 65));
take.stop(10);
assert.deepEqual(take.notes.map((n) => n.pitch), [60, 62, 65]);
assert.equal(take.notes[2].start, 9.1, 'not quantized without a grid');
const withClip = take.withClip(recorderSound(track));
assert.deepEqual([withClip.clips.length, withClip.clips[0].length, withClip.volumeAuto.length, withClip.mute], [1, 12, 0, false]);
take.start(false, options);
assert.equal(take.has, false, 'a new take starts empty');
assert.equal(recorderSound({ ...track, instrument: M.INSTRUMENT_VST, vstId: 'x' }).instrument, 0);

// the names left of the recorder's track: each note once, a second column where they would overlap
const labels = noteLabels([62, 60, 60, 61, 72].map((pitch) => ({ pitch })), (p) => (100 - p) * 5);
assert.deepEqual(labels.map((l) => [l.name, l.column]), [['C4', 0], ['C#4', 1], ['C5', 0]]);
assert.deepEqual(noteLabels([{ pitch: 60 }, { pitch: 63 }], (p) => (100 - p) * 5).map((l) => l.column), [0, 0]);
assert.deepEqual(noteLabels([], () => 0), []);

// dragging a clip: to a quarter beat, never over another one, the whole drag one step to undo
{
  const t = new Take(4), three = () => [0, 4, 8].map((start) => M.newClip(start, 4));
  t.clips = three();
  assert.equal(t.move(0, 0.1), false, 'still where it was');
  assert.ok(t.move(0, 13.13) && t.move(0, 14.4));
  assert.deepEqual([t.clips[0].start, t.canUndo], [14.5, false]);
  assert.equal(t.endMove(0), 2, 'in order again');
  assert.deepEqual(t.clips.map((c) => c.start), [4, 8, 14.5]);
  assert.ok(t.undo() && !t.canUndo);
  assert.deepEqual(t.clips.map((c) => c.start), [0, 4, 8]);
  assert.ok(!t.move(1, 5), 'between its neighbours there is no other place');
  assert.ok(!t.move(2, 2) && t.clips[2].start === 8, 'never over another one');
  assert.equal(t.endMove(2), null);
  t.clips = three(); t.undos = [];
  assert.ok(t.move(2, 20) && t.move(2, 8));
  assert.equal(t.endMove(2), null, 'dragged away and back');
  assert.ok(!t.canUndo);
}
// a take that a note started has that note at 0, however late the engine stamped it; a short tap is kept
{
  const t = new Take(4);
  t.start(false, { ...options, offsetSeconds: 0.3, fromNote: true });
  t.events.push(...on(0.05, 60), ...off(0.15, 60), ...on(1.05, 62), ...off(2.05, 62));
  t.stop(3);
  assert.deepEqual(t.notes.map((n) => [n.pitch, +n.start.toFixed(3), +n.length.toFixed(3)]), [[60, 0, 0.1], [62, 1, 1]]);
}

// M: short on release, long after half a second, nothing when the window loses the keyboard
{
  const did = [], hold = new KeyHold(() => did.push('long'), 20), short = () => did.push('short'), wait = () => new Promise((ok) => setTimeout(ok, 40));
  hold.down(short); assert.equal(did.length, 0, 'not on the way down'); hold.up();
  hold.down(short); await wait(); hold.down(short); hold.up();
  hold.down(short); hold.drop(); hold.up(); await wait();
  assert.deepEqual(did, ['short', 'long']);
}

// the keys of the recorder, and the first note starting it
{
  globalThis.window ??= { addEventListener() {} };   // (the popups listen on it)
  const { MelodyUi } = await import('./app/melody-ui.mjs');
  const calls = [];
  const ui = Object.assign(Object.create(MelodyUi.prototype), {
    clickOn: false, h: { sampleRate: () => sr, offset: () => 0 }, renderRecorder() {},
    recorderPanel: { commitTempo() {} }, recorderPlay() { calls.push('play'); },
    side: { setMetronome() {}, startRecording: (from, countIn) => calls.push(['record', from, countIn]), midi: (status, pitch) => calls.push(['midi', pitch]) },
  });
  const fresh = (more) => (ui.recorder = { bpm, take: new Take(4), entry: null, playing: false, finishing: false, ...more });
  fresh(); ui.space();
  assert.deepEqual(calls, [], 'Space with no take does nothing');
  ui.midi(0x80, 60, 0, 0); ui.midi(0x90, 60, 0, 0); ui.midi(0xb0, 64, 127, 0);
  assert.ok(!ui.recorder.take.recording, 'only a note-on starts it');
  calls.length = 0; ui.midi(0x90, 60, 100, 0); ui.midi(0x90, 64, 100, 0);
  assert.deepEqual(calls, [['record', 0, 0], ['midi', 60], ['midi', 64]], 'started once, before the note, without a count-in');
  calls.length = 0; ui.space();
  assert.deepEqual(calls, ['play'], 'Space stops a recording');
  for (const more of [{ entry: {} }, { playing: true }, { finishing: true }]) { fresh(more); ui.midi(0x90, 60, 100, 0); assert.ok(!ui.recorder.take.recording); }
  fresh().take.clips = [M.newClip(0, 4)]; ui.midi(0x90, 60, 100, 0);
  assert.ok(!ui.recorder.take.recording, 'not when there is a clip already');
}

// with the real engine (when it is built): the note that starts the recording is heard and recorded
if (fs.existsSync(new URL('./host/engine.wasm', import.meta.url))) {
  const wasm = new WebAssembly.Module(fs.readFileSync(new URL('./host/engine.wasm', import.meta.url)));
  const e = new WebAssembly.Instance(wasm, { env: { emscripten_notify_memory_growth() {} }, wasi_snapshot_preview1: { clock_time_get: () => 0 } }).exports;
  e._initialize?.();
  const rate = 48000;
  e.host_init(rate);
  const data = writeSnapshot({ ...M.newSong(), bpm: 120, tracks: [recorderSound(M.newTrack())] }), at = e.malloc(data.byteLength);
  new Float64Array(e.memory.buffer, at, data.length).set(data);
  assert.equal(e.host_load_snapshot(at, data.length, 1), 1);
  e.host_set_armed(0); e.host_set_midi_latency(0.008);
  // as EngineClient.startRecording(0, 0), with the note right behind it
  e.host_set_song_silent(0); e.host_set_playing(0); e.host_set_recording(1); e.host_set_position(0); e.host_set_count_in_end(-1e9); e.host_set_playing(1);
  e.host_midi(0.02, 0x90, 60, 100, 0); e.host_midi(0.1, 0x80, 60, 0, 0);
  let peak = 0;
  for (let k = 0; k < 100; ++k) {
    e.host_render(128, k * 128 / rate);
    for (const v of new Float32Array(e.memory.buffer, e.host_left(), 128)) peak = Math.max(peak, Math.abs(v));
  }
  const rec = e.malloc(8 * 4 * 16), count = e.host_take_recorded(rec, 16);
  assert.ok(peak > 0.001, 'heard');
  const t = new Take(4);
  t.start(false, { bpm: 120, sampleRate: rate, offsetSeconds: 0.05, fromNote: true });
  t.events.push(...new Float64Array(e.memory.buffer, rec, count * 4));
  t.stop(e.host_position());
  assert.deepEqual(t.notes.map((n) => [n.pitch, +n.start.toFixed(3), +n.length.toFixed(2)]), [[60, 0, 0.16]]);
}

console.log('melodies: ok');

import assert from 'node:assert/strict';
import { notesFromEvents, addRecordedClip } from './app/record.mjs';
import { noteForKey } from './app/keymap.mjs';
import { newSong, newClip } from './model.mjs';
const SR = 48000, bpm = 120, spb = 60 / bpm * SR;   // 24000 samples per beat
const ev = (beat, status, pitch, vel) => [beat * spb, status, pitch, vel];
const flat = (...e) => e.flat();
const opt = { bpm, sampleRate: SR, startBeat: 0, endBeat: 8 };
// plain note
let n = notesFromEvents(flat(ev(1, 0x90, 60, 127), ev(2, 0x80, 60, 0)), opt);
assert.deepEqual(n, [{ start: 1, length: 1, pitch: 60, velocity: 1 }]);
// latency offset moves notes earlier: 0.1 s at 120 bpm = 0.2 beats
n = notesFromEvents(flat(ev(1, 0x90, 60, 127), ev(2, 0x90, 60, 0)), { ...opt, offsetSeconds: 0.1 });
assert.ok(Math.abs(n[0].start - 0.8) < 1e-9 && Math.abs(n[0].length - 1) < 1e-9);
// count-in: released key dropped, held key starts at the take start
n = notesFromEvents(flat(ev(-2, 0x90, 50, 100), ev(-1, 0x80, 50, 0), ev(-0.5, 0x90, 52, 100), ev(1, 0x80, 52, 0)), opt);
assert.deepEqual(n.map((x) => [x.pitch, x.start, x.length]), [[52, 0, 1]]);
// still held at the end is closed at endBeat; unmatched note-off ignored
n = notesFromEvents(flat(ev(6, 0x90, 64, 64), ev(1, 0x80, 99, 0)), opt);
assert.deepEqual(n.map((x) => [x.pitch, x.start, x.length]), [[64, 6, 2]]);
// a broken offset (NaN) must not produce broken notes
assert.ok(notesFromEvents(flat(ev(1, 0x90, 60, 127), ev(2, 0x80, 60, 0)), { ...opt, offsetSeconds: NaN })[0].start === 1);
// clip: starts at the take start, length covers the take; first take on lane 0, second on a new lane
const song = newSong();
let r = addRecordedClip(song, 0, notesFromEvents(flat(ev(1, 0x90, 60, 100), ev(1.5, 0x80, 60, 0)), opt), { startBeat: 0, endBeat: 4 });
let c = r.song.tracks[0].clips[0];
assert.equal(c.start, 0); assert.equal(c.length, 4); assert.equal(c.lane, 0); assert.equal(c.notes[0].start, 1);
r = addRecordedClip(r.song, 0, [{ start: 2, length: 1, pitch: 62, velocity: 0.5 }], { startBeat: 0, endBeat: 4, quantize: 0.25 });
assert.equal(r.song.tracks[0].clips[1].lane, 1);
// start covered by an existing clip: the new clip starts at the first note
const s2 = newSong(); s2.tracks[0].clips.push(newClip(0, 8));
r = addRecordedClip(s2, 0, [{ start: 3, length: 1, pitch: 60, velocity: 1 }], { startBeat: 0, endBeat: 4 });
assert.equal(r.song.tracks[0].clips[1].start, 3);
assert.equal(addRecordedClip(song, 0, [], { startBeat: 0, endBeat: 4 }), null);
assert.equal(noteForKey('a', 4), 60); assert.equal(noteForKey('K', 4), 72); assert.equal(noteForKey('q', 4), -1); assert.equal(noteForKey('a', 9), 120);
console.log('ALL RECORD CHECKS PASSED');

// loop range and loop takes
{
  const { loopRange, splitIntoPasses, addLoopTakes } = await import('./app/record.mjs');
  const M = await import('./model.mjs');
  const check = (ok, what) => { if (!ok) { console.error('FAIL', what); process.exit(1); } };
  const song = M.newSong();
  check(loopRange(song, []).join() === '0,16', 'empty song: 4 bars');
  song.tracks[0].clips.push(M.newClip(4, 3));
  check(loopRange(song, []).join() === '0,8' && loopRange(song, [[0, 0]]).join() === '4,7', 'song / clip range');
  const passes = splitIntoPasses([{ start: 7, length: 2, pitch: 60, velocity: 1 }], 4, 4, 1);
  check(passes[0][0].start === 7 && passes[0][0].length === 1 && passes[1][0].start === 4 && passes[1][0].length === 1, 'note across the loop end');
  const res = addLoopTakes(song, 0, [{ start: 4, length: 1, pitch: 60, velocity: 1 }, { start: 9, length: 1, pitch: 62, velocity: 1 }], { lo: 4, length: 4, passes: 1, endBeat: 6 });
  const [, a, b] = res.song.tracks[0].clips;
  check(res.takes === 2 && a.lane !== b.lane && a.length === 4 && b.length === 2 && b.notes[0].start === 1, 'one take per pass');
  console.log('loop takes ok');
  // a section's clips highlighted: the loop is the section (also where it is longer than its clips); part of them: just those clips
  const s = M.newSong();
  s.tracks[0].clips.push(M.newClip(8, 2), M.newClip(12, 1), M.newClip(20, 4));
  s.sections.push({ name: 'A', start: 8, end: 16, firstTrack: 0, lastTrack: 0, collapsed: false });
  check(M.sectionOfClips(s, [[0, 1], [0, 0]]) === 0 && M.sectionOfClips(s, [[0, 0]]) === -1 && M.sectionOfClips(s, []) === -1
    && M.sectionOfClips(s, [[0, 0], [0, 1], [0, 2]]) === -1, 'section of clips');
  check(loopRange(s, [[0, 1], [0, 0]]).join() === '8,16' && loopRange(s, [[0, 0]]).join() === '8,10', 'section loop range');
  console.log('section loop ok');
}

// the take while it is being played (drawn by the timeline)
{
  const { liveTakes } = await import('./app/record.mjs');
  const M = await import('./model.mjs');
  const { View } = await import('./app/timeline-geometry.mjs');
  const tr = M.newSong().tracks[0], rec = { events: flat(ev(1, 0x90, 60, 127)), bpm, startBeat: 0, loop: null };
  const at = (beat, more) => liveTakes(more?.rec ?? rec, more?.tr ?? tr, { beat, sampleRate: SR, ...more });
  assert.deepEqual(at(2)[0].notes.map((x) => [x.start, x.length]), [[1, 1]]);   // held: it grows
  assert.deepEqual(at(3).map((k) => [k.lane, k.from, k.to, k.notes[0].length]), [[0, 0, 3, 2]]);
  assert.deepEqual(at(-2), []);                                                  // count-in
  assert.equal(at(2, { tr: { ...tr, clips: [M.newClip(0, 4)] } })[0].lane, 1);    // goes to a new take lane
  // over a loop: the finished pass stays above the running one
  const loop = { events: flat(ev(1, 0x90, 60, 127), ev(2, 0x80, 60, 0), ev(5, 0x90, 62, 127)), bpm, startBeat: 0, loop: [0, 4] };
  assert.deepEqual(at(2, { rec: loop, passes: 1 }).map((k) => [k.lane, k.from, k.to, k.notes.map((x) => [x.pitch, x.start, x.length])]),
    [[0, 0, 4, [[60, 1, 1]]], [1, 0, 2, [[62, 1, 1]]]]);
  const v = new View(); v.song = M.newSong(); v.live = { t: 0, lanes: 2 };
  assert.equal(v.laneCount(0), 2);                                               // a row for the new lane
  console.log('live take ok');
}

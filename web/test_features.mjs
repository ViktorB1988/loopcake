// Rules of the envelope, volume lines, step recording, key lock and MIDI learn. Run: node web/test_features.mjs
import assert from 'node:assert';
import * as M from './model.mjs';
import * as E from './app/env-model.mjs';
import * as A from './app/auto-lines.mjs';
import { StepRecord } from './app/step-record.mjs';
import { MidiLearn } from './app/midi-learn.mjs';
import { Chords, scaleMask, nearestInMask } from './app/chords.mjs';

// a dragged clip lines up with another clip's start or end, also off the grid
{
  const s = { tracks: [{ clips: [{ start: 4.5, length: 4 }] }, { clips: [{ start: 20, length: 2 }] }] };
  assert.strictEqual(M.edgeSnap(s, [[1, 0]], 4.4, 2, 0.2), 4.5);
  assert.strictEqual(M.edgeSnap(s, [[1, 0]], 8.6, 2, 0.2), 8.5);
  assert.strictEqual(M.edgeSnap(s, [[1, 0]], 6.6, 2, 0.2), 6.5);
  assert.strictEqual(M.edgeSnap(s, [[1, 0]], 12, 2, 0.2), null);
  assert.strictEqual(M.edgeSnap(s, [[1, 0]], 20.1, 2, 0.2), null);
}

// envelope: every built-in tone instrument has its own default, the slider scale is reversible, mid sits in the middle
for (let i = 0; i < M.INSTRUMENTS.length; ++i) if (E.hasEnvelope(i)) assert.ok(E.defaultEnv(i, 0.5).attack > 0, M.INSTRUMENTS[i]);
assert.ok(!E.hasEnvelope(M.INSTRUMENTS.indexOf('drums')) && E.hasEnvelope(0));
assert.ok(Math.abs(E.fromSlider('attack', 0.5) - 0.2) < 1e-9);
assert.ok(Math.abs(E.toSlider('release', E.fromSlider('release', 0.3)) - 0.3) < 1e-9);
{
  const env = E.defaultEnv(0, 0), c = E.curve(env, 260, 110);
  assert.ok(Math.abs(E.drag(env, 1, c[1][0], 0, 260, 110).attack - env.attack) < 1e-6);
  assert.ok(Math.abs(E.drag(env, 2, c[2][0], c[2][1], 260, 110).decay - env.decay) < 1e-6);
  assert.ok(Math.abs(E.drag(env, 4, c[4][0], 0, 260, 110).release - env.release) < 1e-6);
}

// volume lines: points stay in order, empty lane lines are dropped
{
  let { pts } = A.addPoint([], 4, 0.5);
  ({ pts } = A.addPoint(pts, 0, 1));
  assert.deepStrictEqual(pts.map((p) => p.beat), [0, 4]);
  assert.strictEqual(A.movePoint(pts, 0, 9, 0.2)[0].beat, 4);
  let song = A.setPoints(M.newSong(), 0, 1, pts).song;
  assert.strictEqual(song.tracks[0].laneAuto.length, 2);
  song = A.setPoints(song, 0, 1, []).song;
  assert.strictEqual(song.tracks[0].laneAuto.length, 0);
}

// step recording
{
  let song = M.newSong(), pos = 0, target = { t: 0, i: -1 };
  const rec = new StepRecord({ song: () => song, commit: (s) => { song = s; }, position: () => pos, seek: (b) => { pos = b; }, target: () => target,
    setTarget: (t, i) => { target = { t, i }; }, grid: () => 0.25 });
  assert.ok(rec.start());
  rec.noteOn(60, 0.8); rec.noteOn(64, 0.8); rec.noteOff(60);
  assert.strictEqual(pos, 0, 'moves only when all keys are up');
  rec.noteOff(64);
  assert.strictEqual(pos, 0.25);
  assert.strictEqual(song.tracks[0].clips[0].notes.length, 2);
  rec.advance(1); rec.noteOn(62, 0.8); rec.noteOff(62);
  assert.strictEqual(pos, 0.75);
  rec.back();
  assert.strictEqual(pos, 0.5);
  assert.strictEqual(song.tracks[0].clips[0].notes.length, 2);
  pos = 3.75; rec.noteOn(60, 1); rec.noteOff(60);
  assert.strictEqual(song.tracks[0].clips[0].length, 8, 'a full clip grows by a bar');
  rec.stop(); rec.start();   // the used clip stays: a copy on a new lane
  assert.strictEqual(song.tracks[0].clips.length, 2);
  assert.strictEqual(song.tracks[0].clips[1].lane, 1);
  assert.strictEqual(song.tracks[0].clips[1].notes.length, 0);
}

// key lock: played notes move into the key, the key-up ends the same note; chords are built from the moved note
{
  const cMajor = scaleMask(0), out = [];
  assert.strictEqual(nearestInMask(cMajor, 61), 60);
  let lock = cMajor;
  const chords = new Chords((s, p) => out.push([s, p]), () => cMajor, () => lock);
  chords.midi(0x90, 66, 100); lock = 0; chords.midi(0x80, 66, 0);
  assert.deepStrictEqual(out, [[0x90, 65], [0x80, 65]]);
}

// MIDI learn
{
  const ran = [], store = { getItem: () => null, setItem: () => {} };
  const learn = new MidiLearn((a, v) => ran.push([a, v]), store);
  learn.learn('cutoff');
  assert.ok(learn.handle('pad', 0x90, 40, 100), 'a key cannot be a knob: still waiting');
  assert.strictEqual(learn.learning, 'cutoff');
  assert.ok(learn.handle('pad', 0xb0, 21, 10));
  learn.handle('pad', 0xb0, 21, 127);
  assert.ok(!learn.handle('other', 0xb0, 21, 127));
  learn.learn('playStop'); learn.handle('pad', 0x90, 40, 100);
  assert.ok(learn.handle('pad', 0x90, 40, 100) && learn.handle('pad', 0x80, 40, 0));
  assert.ok(!learn.handle('pad', 0x90, 41, 100));
  assert.deepStrictEqual(ran, [['cutoff', 1], ['playStop', undefined]]);
}
console.log('features ok');

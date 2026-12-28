// Rules of the envelope, volume lines, step recording, key lock and MIDI learn. Run: node web/test_features.mjs
import assert from 'node:assert';
import * as M from './model.mjs';
import * as E from './app/env-model.mjs';
import * as A from './app/auto-lines.mjs';
import { StepRecord } from './app/step-record.mjs';
import { MidiLearn } from './app/midi-learn.mjs';
import { Chords, scaleMask, nearestInMask } from './app/chords.mjs';
import * as L from './app/loop-follow.mjs';
import * as N from './app/note-ops.mjs';
import { copyClips } from './app/clipboard.mjs';
import { writeSnapshot } from './snapshot.mjs';
import { loadSettings } from './app/settings.mjs';
import { splitColumn, dockIcon, SIDE_LEAST } from './app/column.mjs';
import { nothingSelected } from './app/highlight.mjs';
globalThis.window ??= { addEventListener() {} };   // (the timeline's popups listen on it)
const { Timeline } = await import('./app/timeline.mjs');

// a dragged clip lines up with another clip's start or end, also off the grid
{
  const s = { tracks: [{ clips: [{ start: 4.5, length: 4 }] }, { clips: [{ start: 20, length: 2 }] }] };
  assert.strictEqual(M.edgeSnap(s, [[1, 0]], 4.4, 2, 0.2), 4.5);
  assert.strictEqual(M.edgeSnap(s, [[1, 0]], 8.6, 2, 0.2), 8.5);
  assert.strictEqual(M.edgeSnap(s, [[1, 0]], 6.6, 2, 0.2), 6.5);
  assert.strictEqual(M.edgeSnap(s, [[1, 0]], 12, 2, 0.2), null);
  assert.strictEqual(M.edgeSnap(s, [[1, 0]], 20.1, 2, 0.2), null);
}

// Notes view of a track: which clip is shown, and what a click into the empty grid makes
{
  const clips = [M.newClip(8, 4), M.newClip(0, 4), M.newClip(16, 4)];
  assert.deepStrictEqual([1, 5, 9, 30].map((at) => M.defaultClip(clips, at)), [1, 0, 0, 2]);   // under the line, the next, the last
  assert.strictEqual(M.defaultClip([], 0), -1);
  const song = M.newSong(), r = M.startClipWithNote(song, 0, 9.5, 1.3, 0.25, 64), c = r.song.tracks[0].clips[r.clip];
  assert.deepStrictEqual([c.start, c.length, c.notes.length], [8, 4, 1]);
  assert.deepStrictEqual([c.notes[0].start, c.notes[0].length, c.notes[0].pitch], [1.25, 0.25, 64]);
  assert.strictEqual(song.tracks[0].clips.length, 0);
  assert.ok(M.startClipWithNote(song, 0, 0, 4, 0.25, 60) === null && M.startClipWithNote(song, 9, 0, 0, 0.25, 60) === null);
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
// loop range of the beat-number menu: the end includes the clicked beat, a crossing end drops the other one
{
  let m = L.markLoop(L.noMarks(), 4, 'from');
  assert.deepStrictEqual(m, { from: 4, to: -1 });
  m = L.markLoop(m, 7, 'to');
  assert.deepStrictEqual(m, { from: 4, to: 8 });
  assert.deepStrictEqual(L.markLoop(m, 8, 'from'), { from: 8, to: -1 });
  assert.deepStrictEqual(L.markLoop(m, 2, 'to'), { from: -1, to: 3 });
  assert.deepStrictEqual(L.markLoop(m, 4, 'to'), { from: 4, to: 5 });
  assert.deepStrictEqual(L.markLoop(m, 0, 'clear'), L.noMarks());
}
// looped notes: only they play, the song and the saved file stay as they are, copies are not looped
{
  const song = M.newSong();
  const clip = M.newClip(4, 4);
  clip.muted = true;
  clip.notes = [M.newNote(0, 1, 60), M.newNote(1, 0.5, 62), M.newNote(2, 1, 64)];
  song.tracks[0].clips = [clip, { ...M.newClip(12, 4), notes: [M.newNote(0, 1, 67)] }];
  const saved = M.serializeProject(song), snapshot = [...writeSnapshot(song)];
  assert.strictEqual(L.noteRange(song), null);
  clip.notes[1].looped = clip.notes[2].looped = true;
  assert.deepStrictEqual(L.noteRange(song), [5, 7]);
  assert.strictEqual(M.serializeProject(song), saved, 'the mark is never saved');
  assert.deepStrictEqual([...writeSnapshot(song)], snapshot, 'an export has everything');
  const heard = L.onlyLooped(song);
  assert.deepStrictEqual(heard.tracks[0].clips.map((c) => c.notes.map((n) => n.muted)), [[true, false, false], [true]]);
  assert.strictEqual(heard.tracks[0].clips[0].muted, false);
  assert.ok(clip.muted && !clip.notes[0].muted, 'the song itself is unchanged');
  // edits keep the mark (and the range follows); copies drop it
  assert.deepStrictEqual(L.noteRange(M.moveClipsBy(song, [[0, 0]], 4).song), [9, 11]);
  assert.deepStrictEqual(L.noteRange(M.duplicateClip(song, 0, 0).song), [5, 7]);
  assert.deepStrictEqual(L.noteRange(M.pasteClip(song, clip, 0, 20).song), [5, 7]);
  assert.ok(!copyClips(song, [[0, 0]])[0][1].notes.some((n) => n.looped));
  assert.ok(!N.copy(clip, [1, 2], '0:0').notes.some((n) => n.looped));
  const chord = structuredClone(clip);
  N.addChord(chord, [1], [7]);
  assert.strictEqual(chord.notes.filter((n) => n.looped).length, 2, 'added chord notes do not join the loop');
  assert.strictEqual(L.noteRange(M.deleteClips(song, [[0, 0]]).song), null);
  // the range Loop repeats: looped notes, else the range set by hand, else the highlighted clips
  assert.deepStrictEqual(L.chosenRange(song, [[0, 1]], true, { from: 0, to: 2 }), [5, 7]);
  assert.deepStrictEqual(L.chosenRange(song, [[0, 1]], false, { from: 0, to: 2 }), [0, 2]);
  assert.deepStrictEqual(L.chosenRange(song, [[0, 1]], false, { from: 0, to: -1 }), [12, 16]);
  L.clearLooped(song);
  assert.strictEqual(L.noteRange(song), null);
}
// "Follow clip": the clip under the line; overlapping takes stay on the followed / shown one, else the lowest lane; gaps: none
{
  const song = M.newSong(), take = (start, length, lane) => ({ ...M.newClip(start, length), lane });
  song.tracks[0].clips = [take(0, 8, 1), take(0, 4, 0), take(12, 4, 0)];
  assert.strictEqual(L.playingClip(song, 0, 1, -1, -1), 1);
  assert.strictEqual(L.playingClip(song, 0, 1, -1, 0), 0);
  assert.strictEqual(L.playingClip(song, 0, 1, 1, 0), 1);
  assert.strictEqual(L.playingClip(song, 0, 5, 1, 1), 0);
  assert.strictEqual(L.playingClip(song, 0, 9, 0, 0), -1);
  song.tracks[0].clips[1].muted = true;
  assert.strictEqual(L.playingClip(song, 0, 1, -1, -1), 0);
}
// the follow toggles are off until chosen
{
  const store = (text) => ({ getItem: () => text });
  assert.ok(!loadSettings(store(null)).followLine && !loadSettings(store(null)).followClip);
  assert.ok(loadSettings(store('{"followLine":true}')).followLine);
  assert.equal(loadSettings(store(null)).dockWidth, 310);
  assert.equal(loadSettings(store('{"dockWidth":420}')).dockWidth, 420);
  assert.equal(loadSettings(store('{"dockWidth":5000}')).dockWidth, 310);
}
// a closed dock or Sound view stays closed, and stays docked
{
  const store = (text) => ({ getItem: () => text });
  const fresh = loadSettings(store(null)), kept = loadSettings(store('{"instrumentDock":true,"instrumentDockClosed":true,"soundPinned":true,"soundOpen":false}'));
  assert.ok(fresh.soundOpen && !fresh.instrumentDockClosed);
  assert.ok(kept.instrumentDock && kept.instrumentDockClosed && kept.soundPinned && !kept.soundOpen);
}
console.log('features ok');

// Docked at the right: the Sound view below the instrument list, or either one alone
{
  assert.deepStrictEqual(splitColumn(900, 300, 0, true, true), { list: 600, sound: 301 });        // as high as it needs
  assert.deepStrictEqual(splitColumn(900, 800, 0, true, true), { list: 360, sound: 541 });        // up to three fifths
  assert.deepStrictEqual(splitColumn(900, 800, 700, true, true), { list: 200, sound: 701 });      // the height dragged to
  assert.deepStrictEqual(splitColumn(900, 300, 5000, true, true), { list: SIDE_LEAST, sound: 751 });
  assert.deepStrictEqual(splitColumn(900, 300, 1, true, true), { list: 750, sound: SIDE_LEAST + 1 });
  assert.deepStrictEqual(splitColumn(900, 300, 400, false, true), { list: 0, sound: 900 });
  assert.deepStrictEqual(splitColumn(900, 300, 400, true, false), { list: 900, sound: 0 });
  for (const kind of ['right', 'bottom', 'undock']) assert.ok(dockIcon(kind).startsWith('<svg') && !dockIcon(kind).includes('undefined'));
  // remembered
  const read = (v) => loadSettings({ getItem: () => JSON.stringify(v) });
  assert.deepStrictEqual([read({}).soundRight, read({}).sideSoundHeight], [false, 0]);
  assert.deepStrictEqual([read({ soundRight: true, sideSoundHeight: 420 }).soundRight, read({ sideSoundHeight: 420 }).sideSoundHeight], [true, 420]);
  assert.deepStrictEqual([read({ soundRight: 1, sideSoundHeight: -3 }).soundRight, read({ sideSoundHeight: -3 }).sideSoundHeight], [false, 0]);
}

// Neither a track nor a clip highlighted: nothing to show in Notes and Steps
{
  const song = M.newSong();
  song.tracks[0].clips.push(M.newClip(0, 4));
  assert.strictEqual(nothingSelected(song, -1, []), true);
  assert.strictEqual(nothingSelected(song, -1, [[0, 7]]), true);   // (a clip that is gone)
  assert.strictEqual(nothingSelected(song, -1, [[0, 0]]), false);
  assert.strictEqual(nothingSelected(song, 0, []), false);
}

// A press outside of the tracks keeps the highlighted clips; a frame dragged from there still selects
{
  const run = (t, moveTo) => {
    let changed = 0;
    const view = { headerW: 100, hitMarker: () => -1, hitSection: () => null, hitClip: () => null, trackAt: () => t, isCollapsed: () => false, laneCount: () => 1, laneAt: () => 0, clipsIn: () => [[1, 0]] };
    const tl = Object.assign(Object.create(Timeline.prototype), { view, sel: [[0, 0]], autoModes: [], redraw() {}, setSong() {},
      pos: (e) => e, canvas: { setPointerCapture() {}, focus() {} }, app: { history: { current: M.newSong() }, selectionChanged: () => ++changed } });
    tl.down({ x: 300, y: 500, button: 0, pointerId: 1 });
    if (moveTo) tl.move(moveTo);
    tl.up();
    return [tl.sel, changed];
  };
  assert.deepStrictEqual(run(-1), [[[0, 0]], 0]);
  assert.deepStrictEqual(run(-2, { x: 301, y: 501 }), [[[0, 0]], 0]);
  assert.deepStrictEqual(run(-1, { x: 400, y: 200 }), [[[1, 0]], 1]);
  assert.deepStrictEqual(run(0), [[], 1]);   // an empty lane of a track still does
}

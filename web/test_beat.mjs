// Tests of the Beat builder's loop and drum kit, and of what came with them: the track EQ's figures, Loop on a track or
// lane, pasting into a clip, resize snapping, "Beats for inspiration" and the recorder's clips.  Run: node web/test_beat.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import { DrumLibrary, plainSound, packTone, applyTone, DRUM_PADS } from './app/drum-kit.mjs';
import { BeatMaker, barsOf, putBack } from './app/beat-maker.mjs';
import { biquad, response, totalAt, dragPoint, pointOf } from './app/eq-model.mjs';
import { LoopClips } from './app/loop-follow.mjs';
import { resizedEnd } from './app/roll-geometry.mjs';
import * as Mel from './app/melodies.mjs';
import { document as doc } from './app/melody-sync.mjs';
import { Take } from './app/melody-take.mjs';

// ---- the kit
const kept = new Map(), storage = { getItem: (k) => kept.get(k) ?? null, setItem: (k, v) => kept.set(k, v) };
const kit = new DrumLibrary(storage);
let applied = 0; kit.onApply = (sounds) => { assert.equal(sounds.length, DRUM_PADS); ++applied; };
assert.deepEqual(kit.sound(3), plainSound(3));
kit.assign(3, 'b16'); assert.deepEqual([kit.sound(3).base, kit.name(3)], [16, 'Punchy Kick']);
kit.assign(3, 'b3'); assert.equal(kit.slot[3], '');
kit.store(0, 'Deep', { ...plainSound(0), tune: -5 });
assert.deepEqual([kit.name(0), kit.sound(0).tune, kit.drums.length], ['Deep', -5, 1]);
kit.move(8, 0); assert.equal(kit.drumAt(0), 0);
const again = new DrumLibrary(storage);
assert.deepEqual([again.name(0), again.order], ['Deep', kit.order]);
kit.remove(kit.drums[0].id); assert.deepEqual([kit.name(0), kit.drums.length], ['Kick', 0]);
assert.ok(applied >= 4);
assert.equal(new DrumLibrary({ getItem: () => '{ broken', setItem() {} }).drums.length, 0);
const own = { base: 2, tune: 7, length: 2.5, bright: 0.4, click: 0.9, level: 1.5 }, back = applyTone(packTone(own), plainSound(2));
for (const key of Object.keys(own)) assert.ok(Math.abs(back[key] - own[key]) < 1e-6, key);
assert.equal(applyTone(0, own), own);

// ---- the loop
const drums = { ...M.newTrack('Drums'), instrument: M.INSTRUMENTS.indexOf('drums') };
const beat = new BeatMaker(drums, { bpm: 60 });   // (one beat = one second)
beat.toggle(0, 0); beat.toggle(1, 4);
assert.deepEqual(beat.clip().notes.map((n) => [n.pitch, n.start]), [[36, 0], [37, 1]]);
beat.toggle(1, 4); assert.ok(!beat.has(1, 4));
beat.undo(); assert.ok(beat.has(1, 4));
beat.move(1, 4, 2, 6); assert.deepEqual([beat.has(1, 4), beat.has(2, 6)], [false, true]);
beat.setBars(2); assert.deepEqual([beat.steps, beat.has(0, 16), beat.has(2, 22)], [32, true, true]);
beat.setBars(1); assert.equal(beat.hits.length, 2);
beat.starter(2); assert.ok(beat.has(0, 12) && beat.has(3, 4) && !beat.has(2, 6));
beat.erase(0); assert.ok(!beat.hasDrum(0) && beat.hasDrum(3));
// swing moves the off-beats; a live hit joins the loop once the line has passed it
beat.starter(0); beat.toggle(4, 1); beat.setFeel(0, 1);
assert.equal(beat.clip().notes[0].start, 0.375);
beat.setFeel(0, 0);
assert.ok(beat.record([2000, 0x90, 36 + 5, 127, 2100, 0x9f, 36, 127], { sampleRate: 1000 }));
assert.deepEqual([beat.has(5, 8), beat.clip(true).notes.length, beat.clip().notes.length, beat.hasDrum(0)], [true, 1, 2, false]);
assert.ok(beat.due(2.1)); assert.equal(beat.clip(true).notes.length, 2);
beat.setTone(5, 8, 123); assert.equal(beat.tone(5, 8), 123);
assert.equal(beat.song().tracks[0].clips[0].notes.at(-1).tone, 123);
// back into the clip it came from
const song = { ...M.newSong(), tracks: [{ ...drums, clips: [M.newClip(0, 4), M.newClip(4, 4)] }] };
assert.equal(barsOf(song.tracks[0].clips[0], 4), 1);
const two = new BeatMaker(drums); two.load(song.tracks[0].clips[0], 1); two.toggle(0, 0);
assert.equal(putBack(song, 0, 0, two).song.tracks[0].clips[0].notes.length, 1);
two.setBars(2); assert.ok(putBack(song, 0, 0, two).error);
assert.equal(putBack(song, 0, 1, two).song.tracks[0].clips[1].length, 8);

// ---- the equalizer
assert.ok(Math.abs(response(biquad(1, 1000, 6), 1000) - 6) < 0.01);
assert.ok(Math.abs(response(biquad(0, 200, 6), 30) - 6) < 0.1);
const eq = M.newEq(), r = { x: 0, y: 0, w: 300, h: 100 };
assert.ok(M.eqFlat(eq));
dragPoint(eq, 1, r, 150, 20);
assert.ok(eq.gain[1] > 0 && Math.abs(pointOf(r, eq, 1)[1] - 20) < 0.5 && totalAt(eq, eq.freq[1]) > 0);
const withEq = { ...M.newSong() }; withEq.tracks[0].eq = eq; withEq.tracks[0].clips = [M.newClip(0, 4)];
withEq.tracks[0].clips[0].notes = [{ ...M.newNote(0, 1, 36), tone: 99, muted: true }];
const read = M.parseProject(M.projectToObject(withEq));
assert.deepEqual([read.tracks[0].eq, read.tracks[0].clips[0].notes[0].tone, read.tracks[0].clips[0].notes[0].muted], [eq, 99, true]);

// ---- Loop on a whole track
const looped = { ...M.newSong(), tracks: [{ ...M.newTrack(), clips: [M.newClip(0, 4), M.newClip(8, 4)] }] };
const loop = new LoopClips(), tab = {};
assert.equal(loop.toggleScope(looped, 0, -1, [looped]), 'on');
loop.follow(looped, tab, []);
assert.deepEqual(loop.clips, [[0, 0], [0, 1]]);
looped.tracks[0].clips.push(M.newClip(16, 4)); loop.follow(looped, tab, [[0, 0]]);
assert.equal(loop.clips.length, 3);
assert.equal(loop.toggleScope(looped, 0, -1, [looped]), 'off');
// the Loop button: highlighted clips, kept when the highlight changes
assert.equal(loop.press(looped, { sel: [[0, 1]], armed: -1 }, false), null);
loop.follow(looped, tab, [[0, 0]]);
assert.deepEqual([loop.on, loop.clips], [true, [[0, 1]]]);
assert.ok(!loop.lit(looped, { sel: [[0, 0]], armed: -1 }, true));

// ---- pasting notes into a clip, resizing
const source = M.newClip(0, 8); source.notes = [M.newNote(0, 1, 60), M.newNote(6, 1, 62)];
const target = { ...M.newSong(), tracks: [{ ...M.newTrack(), clips: [M.newClip(0, 4)] }] };
target.tracks[0].clips[0].notes = [M.newNote(0, 1, 60)];
const pasted = M.pasteNotesInto(target, source, 0, 0);
assert.deepEqual([pasted.song.tracks[0].clips[0].length, pasted.song.tracks[0].clips[0].notes.length, pasted.all], [8, 2, true]);
assert.ok(M.sameNotes(source, structuredClone(source)) && !M.sameNotes(source, target.tracks[0].clips[0]));
assert.equal(resizedEnd({ wanted: 1.1, start: 0, clipStart: 0, step: 0.25, near: 0.1, ends: [] }), 1);
assert.equal(resizedEnd({ wanted: 1.1, start: 0, clipStart: 0, step: 0.25, near: 0.1, ends: [1.15] }), 1.15);

// ---- beats beside the melodies
const sound = { ...drums, clips: [M.newClip(0, 4)] };
let d = Mel.addMelodies(doc(), [sound], 1);
d = Mel.addMelodies(d, [sound], 2, true);
assert.deepEqual(Mel.readAll(d).map((m) => [m.beat, m.name.startsWith('Beat 1')]), [[true, true], [false, false]]);
const id = d.entries[0].id;
d = Mel.replaceSound(d, id, { ...sound, clips: [M.newClip(0, 8)] }, 3);
assert.deepEqual([Mel.readAll(d)[0].clip.length, Mel.readAll(d)[0].beat, d.entries[0].changed], [8, true, 3]);
assert.equal(Mel.replaceSound(d, 'gone', sound), null);

// ---- the recorder's clips
const take = new Take(4);
const clip = M.newClip(8, 8); clip.notes = [M.newNote(0, 1, 60), M.newNote(5, 1, 64)];
take.load(clip);
assert.deepEqual([take.length(), take.changed(), take.changed(true)], [8, false, true]);
assert.ok(take.cut(4) && take.changed());
assert.deepEqual(take.clips.map((c) => [c.start, c.length, c.notes.length]), [[0, 4, 1], [4, 4, 1]]);
assert.ok(take.remove(0));
assert.deepEqual([take.withClip(sound).clips[0].length, take.withClip(sound).clips[0].notes[0].start], [4, 1]);
assert.ok(take.undo() && take.undo() && !take.undo() && take.redo());
assert.equal(take.clips.length, 2);

console.log('beat: ok');

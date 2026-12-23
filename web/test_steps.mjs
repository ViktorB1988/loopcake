// Tests of the step sequencer rules (web/app/steps-model.mjs).  Run: node web/test_steps.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import * as S from './app/steps-model.mjs';

const song = M.newSong();
song.keyLock = -1;
const drums = M.newTrack('Drums'); drums.instrument = M.INSTRUMENTS.indexOf('drums');
const synth = M.newTrack('Synth');

// rows
let rows = S.buildRows(song, drums, null);
assert.equal(rows.length, 16); assert.equal(rows[15].label, 'Kick'); assert.equal(rows[0].label, 'Shaker');
assert.equal(S.buildRows(song, synth, null).length, 61);
song.keyLock = 0;   // C major: only the white keys, but a used black key stays visible
const black = M.newClip(0, 4); black.notes.push(M.newNote(0, 1, 61));
assert.equal(S.buildRows(song, synth, null).some((r) => r.pitch === 61), false);
assert.equal(S.buildRows(song, synth, black).some((r) => r.pitch === 61), true);
assert.equal(S.keyMask(21) & (1 << 9), 1 << 9);   // A minor contains A
assert.equal(S.keyMask(21) & (1 << 8), 0);        // ... but not G#
song.keyLock = -1;

// add, find, move
const clip = M.newClip(0, 4), kick = rows[15], snare = rows[14];
assert.equal(S.stepCount(song, clip, 0.25), 16);
assert.equal(S.addNote(song, clip, kick, 0, 0.25), true);
assert.equal(S.addNote(song, clip, kick, 0, 0.25), false);    // already there
assert.equal(S.addNote(song, clip, kick, 16, 0.25), false);   // past the end
assert.equal(S.findNote(clip, kick, 0, 0.25), 0); assert.equal(S.findNote(clip, snare, 0, 0.25), -1);
assert.equal(S.addNote(song, clip, snare, 4, 0.25), true);
assert.equal(S.moveNote(song, clip, 1, kick, 0, 0.25), false);   // occupied
assert.equal(S.moveNote(song, clip, 1, snare, 8, 0.25), true); assert.equal(clip.notes[1].start, 2);

// neighbouring cells stay free (painting fills every column); a longer note still blocks the cells it covers
const row = M.newClip(0, 4);
for (let st = 0; st < 4; ++st) assert.equal(S.addNote(song, row, kick, st, 0.25), true);
assert.equal(S.findNote(row, kick, 4, 0.25), -1);
row.notes = [M.newNote(0, 1, 36)];
assert.equal(S.findNote(row, kick, 3, 0.25), 0); assert.equal(S.findNote(row, kick, 4, 0.25), -1);

// loudness and split
assert.equal(S.nextVelocity(S.VELOCITY.soft), S.VELOCITY.normal);
assert.equal(S.nextVelocity(S.VELOCITY.normal), 1);
assert.equal(S.nextVelocity(1), S.VELOCITY.soft);
assert.equal(S.splitNote(clip, 0, 2), true); assert.equal(clip.notes.length, 3); assert.equal(clip.notes[0].length, 0.125);
assert.equal(S.splitNote(clip, 0, 2), false);   // too short

// quantize: both kick halves land on the same column, one survives
S.quantize(song, clip, 0.25);
assert.equal(clip.notes.filter((n) => n.pitch === 36).length, 2);
assert.deepEqual(clip.notes.filter((n) => n.pitch === 36).map((n) => n.start), [0, 0.25]);

// bars
const clips = [M.newClip(0, 4), M.newClip(8, 4)];
assert.equal(S.changeBars(song, clips, 0, 1), true); assert.equal(clips[0].length, 8);
assert.equal(S.changeBars(song, clips, 0, 1), false);    // the next clip is in the way
assert.equal(S.changeBars(song, clips, 1, -1), false);   // not below one bar

// pad order
assert.equal(S.movePad(drums, 15, 0), true);
rows = S.buildRows(song, drums, null);
assert.equal(rows[0].label, 'Kick'); assert.equal(rows[15].label, 'Snare');
assert.equal(S.movePad(drums, 0, 15), true); assert.deepEqual(drums.drumOrder, []);

// default clip
assert.equal(S.defaultClip([], 0), -1);
assert.equal(S.defaultClip(clips, 9), 1);
assert.equal(S.defaultClip(clips, 100), 1);
assert.equal(S.defaultClip([M.newClip(8, 4), M.newClip(16, 4)], 0), 0);
console.log('steps ok');

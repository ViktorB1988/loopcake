// Tests of the note tools (web/app/note-ops.mjs).  Run: node web/test_noteops.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import * as N from './app/note-ops.mjs';

const clip = (...notes) => { const c = M.newClip(0, 4); c.notes = notes.map(([start, length, pitch]) => M.newNote(start, length, pitch)); return c; };
const flat = (c) => c.notes.map((n) => [n.start, n.length, n.pitch]);

let c = clip([0, 1, 60], [1, 1, 127]);
N.transpose(c, [], 12); assert.deepEqual(c.notes.map((n) => n.pitch), [60, 127]);   // never past the range
N.transpose(c, [0], 12); assert.equal(c.notes[0].pitch, 72);

c = clip([0, 1, 60], [2, 1, 60]);
N.ramp(c, [], true); assert.deepEqual(c.notes.map((n) => n.velocity), [0.25, 1]);
N.ramp(c, [], false); assert.deepEqual(c.notes.map((n) => n.velocity), [1, 0.25]);

c = clip([0, 1, 60], [2, 1, 62]);
assert.deepEqual(N.split(c, [0], 2, 0.25), [1, 2]); assert.deepEqual(flat(c), [[2, 1, 62], [0, 0.5, 60], [0.5, 0.5, 60]]);
c = clip([0, 1, 60]); N.split(c, [0], 0, 0.25); assert.equal(c.notes.length, 4);

c = clip([0, 1, 64], [0, 1, 60], [2, 1, 70]);
N.arpeggiate(c, [], 0, 0.25); assert.deepEqual(c.notes.map((n) => n.pitch), [70, 60, 64, 60, 64]);
assert.equal(N.arpeggiate(clip([0, 1, 60]), [], 0, 0.25), null);   // no chord

c = clip([0, 1, 60]); N.addChord(c, [0], N.CHORDS[1][1]); assert.deepEqual(c.notes.map((n) => n.pitch), [60, 63, 67]);
N.addChord(c, [0], N.CHORDS[1][1]); assert.equal(c.notes.length, 3);   // no doubles
c = clip([0, 4, 60], [0, 4, 65], [1, 1, 62]); N.suitableChord(c, [2]); assert.deepEqual(c.notes.slice(3).map((n) => n.pitch), [65, 68]);   // (C minor is detected)

c = clip([0, 1, 60], [1, 1, 62], [2, 1, 64]);
N.equalLength(c, [], 0.5, true); assert.deepEqual(flat(c).map(([s]) => s), [0, 0.5, 1]);
c = clip([0, 1, 60], [2, 1, 62], [2, 1, 65], [3.5, 0.5, 64]);
N.evenGaps(c, [], 0.5); assert.deepEqual(flat(c).map(([s]) => s), [0, 1.5, 1.5, 3]);

c = clip([0, 1, 60], [2, 1, 62], [3, 1, 64]);
N.remove(c, [0], true); assert.deepEqual(flat(c).map(([s]) => s), [0, 1]);
c = clip([0, 1, 60], [2, 1, 62]);
N.remove(c, [0], false); assert.deepEqual(flat(c), [[2, 1, 62]]);

c = clip([0.5, 1, 60], [1.2, 0.5, 62], [3, 1, 64]);
N.removeBeat(c, 1); assert.deepEqual(flat(c), [[0.5, 0.5, 60], [2, 1, 64]]); assert.equal(c.length, 3);

// paste: behind the copied notes, then behind the paste; another clip: same song position; the clip grows in whole bars
const a = clip([3, 1, 60]), b = M.newClip(8, 4), clips = [a, b];
const board = N.copy(a, [0], 'a');
N.paste(clips, 0, board, 'a', 4); assert.equal(a.notes[1].start, 4); assert.equal(a.length, 8);
N.paste(clips, 0, board, 'a', 4); assert.equal(a.notes[2].start, 5);
N.paste(clips, 1, board, 'b', 4); assert.equal(b.notes[0].start, 0);
N.growClip(clips, 0, 20, 4); assert.equal(a.length, 8);   // the next clip is in the way

// a clip ending inside a bar (a cut take) only grows when something ends past it, then in whole bars
const cut = M.newClip(0, 6), take = [cut, M.newClip(8, 4)];
cut.notes = [M.newNote(0, 1, 60)];
N.growClip(take, 0, 3, 4); assert.equal(cut.length, 6);
N.growClip(take, 0, 6, 4); assert.equal(cut.length, 6);
N.paste(take, 0, N.copy(cut, [0], 'c'), 'c', 4); assert.equal(cut.notes.length, 2); assert.equal(cut.length, 6);
N.growClip(take, 0, 7, 4); assert.equal(cut.length, 8);

console.log('note ops ok');

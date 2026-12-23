// Tests of editing several clips together (web/app/roll-group.mjs).  Run: node web/test_rollgroup.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import * as G from './app/roll-group.mjs';

const clip = (start, length, ...notes) => { const c = M.newClip(start, length); c.notes = notes.map(([s, l, p]) => M.newNote(s, l, p)); return c; };
const flat = (c) => c.notes.map((n) => [n.start, n.length, n.pitch]);
const song = { tracks: [{ clips: [clip(4, 4, [0, 1, 60]), clip(12, 4, [1, 1, 62], [5, 1, 99])] }, { clips: [clip(8, 4, [0, 1, 40])] }] };
const two = [[0, 0], [0, 1]];

const g = G.buildGroup(song, two);
assert.equal(g.start, 4); assert.equal(g.length, 12);
assert.deepEqual(flat(g), [[0, 1, 60], [9, 1, 62]]);   // the cut-off note is not shown
assert.deepEqual(G.gaps(g), [[4, 8]]);
assert.equal(G.inGap(g, 5), true); assert.equal(G.inGap(g, 8), false);

// unchanged: everything goes back where it was, hidden notes included
let s = structuredClone(song);
G.writeGroup(s, two, structuredClone(g), 4);
assert.deepEqual(s.tracks[0].clips, song.tracks[0].clips);

// a note moved into the other clip changes its owner; a long one grows its clip in whole bars
s = structuredClone(song);
let m = structuredClone(g);
m.notes[0].start = 8; m.notes[1].length = 6;
G.writeGroup(s, two, m, 4);
assert.deepEqual(flat(s.tracks[0].clips[0]), []);
assert.deepEqual(flat(s.tracks[0].clips[1]), [[0, 1, 60], [1, 6, 62], [5, 1, 99]]);
assert.equal(s.tracks[0].clips[1].length, 8); assert.equal(m.length, 16); assert.equal(m.notes[0].src, 1);
assert.equal('src' in s.tracks[0].clips[1].notes[0], false);

// clips of different tracks; a new note goes to the first clip that covers it
const mixed = [[0, 0], [1, 0]];
s = structuredClone(song); m = G.buildGroup(s, mixed);
m.notes.push(M.newNote(5, 1, 70));
G.writeGroup(s, mixed, m, 4);
assert.deepEqual(flat(s.tracks[1].clips[0]), [[0, 1, 40], [1, 1, 70]]);

// a note pushed outside its clip is not doubled by the next edit, and can still be deleted
s = structuredClone(song); m = G.buildGroup(s, mixed);
m.notes[1].start = 20;
G.writeGroup(s, mixed, m, 4);
G.writeGroup(s, mixed, m, 4);
assert.equal(s.tracks[0].clips[0].notes.length + s.tracks[1].clips[0].notes.length, 2);
m.notes.splice(1, 1);
G.writeGroup(s, mixed, m, 4);
assert.equal(s.tracks[0].clips[0].notes.length + s.tracks[1].clips[0].notes.length, 1);

console.log('roll group ok');

// Tests of copy / paste (web/app/clipboard.mjs).  Run: node web/test_clipboard.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import { copyClips, copyTracks, pasteCopied, pasteForeign, pastedText, otherTakes } from './app/clipboard.mjs';

const song = M.newSong(); song.tracks.push(M.newTrack('B'));
song.tracks[0].clips.push(M.newClip(0, 4));
song.tracks[1].clips.push(M.newClip(4, 4));
assert.equal(copyClips(song, []), null);

let r = pasteCopied(song, copyClips(song, [[0, 0]]));
assert.deepEqual(r.placed, [[0, 1]]); assert.equal(r.song.tracks[0].clips[1].start, 4);

r = pasteCopied(song, copyClips(song, [[0, 0], [1, 0]]));   // the group keeps its spacing, behind its last end
assert.deepEqual(r.placed.map(([t, i]) => [t, r.song.tracks[t].clips[i].start]), [[0, 8], [1, 12]]);

r = pasteCopied(song, copyClips(song, [[0, 0]]), { track: 1, beat: 12, lane: 0 });
assert.deepEqual(r.placed, [[1, 1]]); assert.equal(r.song.tracks[1].clips[1].start, 12);

const one = M.newSong();
assert.equal(pasteCopied(one, copyClips(song, [[1, 0]])).placed[0][0], 0);   // a tab with fewer tracks

const merged = pasteCopied(one, copyClips(song, [[0, 0], [1, 0]]), null);
assert.equal(merged.placed.length, 2);
const twin = structuredClone(song); twin.tracks[1].clips[0].start = 0;
const m = pasteCopied(one, copyClips(twin, [[0, 0], [1, 0]])).song.tracks[0].clips;
assert.notEqual(m[0].lane, m[1].lane);   // two tracks pasted into one never overlap on a lane
const takes = M.newSong(), tr = takes.tracks[0];
tr.clips.push(M.newClip(0, 4), { ...M.newClip(0, 4), lane: 1 }, M.newClip(8, 4));
assert.deepEqual(otherTakes(takes, 0, 0), [[0, 1]]);

// Clips pasted from another project keep their place; missing tracks come with them.
const there = M.newSong(); there.tracks.push(M.newTrack('Lead'), M.newTrack('Bass'));
Object.assign(there.tracks[2], { instrument: M.INSTRUMENTS.indexOf('bass'), volume: Math.fround(0.25), cutoff: Math.fround(0.4), autoSlot: 3,
  volumeAuto: [{ beat: 0, value: 0.5 }], laneAuto: [[{ beat: 0, value: 0.5 }]] });
there.tracks[0].clips.push(M.newClip(8, 4)); there.tracks[2].clips.push(M.newClip(12, 4));
const picked = copyClips(there, [[0, 0], [2, 0]]), sources = copyTracks(there);
assert.ok(sources.every((tr) => !tr.clips.length));

const here = M.newSong(), p = pasteForeign(here, picked, sources, -1);
assert.equal(here.tracks.length, 1);   // the song passed in stays as it was (undo)
assert.deepEqual(p.placed, [[0, 0], [2, 0]]); assert.equal(p.song.tracks.length, 3);   // the gap is kept
assert.equal(p.song.tracks[1].clips.length, 0);
const again = pasteForeign(p.song, picked, sources, -1);   // a second paste adds no further track
assert.deepEqual(again.placed.map(([t]) => t), [0, 2]); assert.equal(again.song.tracks.length, 3);
const bass = p.song.tracks[2];
assert.deepEqual([bass.name, bass.instrument, bass.volume, bass.cutoff], ['Bass', there.tracks[2].instrument, there.tracks[2].volume, there.tracks[2].cutoff]);
assert.deepEqual([bass.volumeAuto, bass.laneAuto, bass.autoSlot], [[], [], -1]);
assert.deepEqual([p.song.tracks[0].clips[0].start, bass.clips[0].start], [8, 12]);
assert.equal(pastedText(p.song, p.placed), '2 clips pasted at bar 3');
assert.deepEqual(M.loadProject(M.serializeProject(p.song)), p.song);   // the added track survives save / load

const wide = M.newSong(); wide.tracks.push(M.newTrack('B'), M.newTrack('C'));
const onThird = pasteForeign(wide, copyClips(there, [[0, 0]]), sources, 2);   // the highlighted track
assert.deepEqual(onThird.placed, [[2, 0]]); assert.equal(onThird.song.tracks.length, 3);
assert.equal(pastedText(onThird.song, onThird.placed), 'Clip pasted at bar 3');
const below = pasteForeign(wide, picked, sources, 1);   // the others keep their distance below the topmost
assert.deepEqual(below.placed.map(([t]) => t), [1, 3]); assert.equal(below.song.tracks.length, 4); assert.equal(below.song.tracks[3].name, 'Bass');

const busy = M.newSong(); busy.tracks[0].clips.push(M.newClip(8, 4));   // a clip in the way pushes the group behind it
const pushed = pasteForeign(busy, picked, sources, 0);
assert.deepEqual(pushed.placed.map(([t, i]) => pushed.song.tracks[t].clips[i].start), [12, 16]);

const twice = M.newSong(); twice.tracks[0].name = 'Bass';   // a name in use: the new track gets a numbered one
assert.equal(pasteForeign(twice, picked, sources, -1).song.tracks[2].name, 'Track 3');

const full = M.newSong(); while (full.tracks.length < M.MAX_TRACKS) full.tracks.push(M.newTrack('T' + full.tracks.length));
const squeezed = pasteForeign(full, copyClips(twin, [[0, 0], [1, 0]]), copyTracks(twin), M.MAX_TRACKS - 1);
assert.equal(squeezed.song.tracks.length, M.MAX_TRACKS);
const lanes = squeezed.song.tracks[M.MAX_TRACKS - 1].clips;
assert.notEqual(lanes[0].lane, lanes[1].lane);
assert.equal(pasteForeign(full, null, sources, 0), null);
console.log('clipboard ok');

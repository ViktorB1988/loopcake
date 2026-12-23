// Tests of copy / paste (web/app/clipboard.mjs).  Run: node web/test_clipboard.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import { copyClips, pasteCopied, otherTakes } from './app/clipboard.mjs';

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
console.log('clipboard ok');

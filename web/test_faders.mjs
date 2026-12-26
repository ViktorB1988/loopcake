// Track and lane faders up to +12 dB, as in the desktop app. Run: node web/test_faders.mjs
import assert from 'node:assert';
import * as M from './model.mjs';
import { writeSnapshot } from './snapshot.mjs';
import { dbText } from './app/mixer.mjs';
import * as K from './app/sound-knobs.mjs';
import { View } from './app/timeline-geometry.mjs';

const near = (a, b, eps = 1e-6) => assert.ok(Math.abs(a - b) < eps, `${a} != ${b}`);

// along a fader: the gain up to 0 dB at three quarters, decibels above
assert.equal(M.faderToGain(0), 0);
assert.equal(M.faderToGain(M.UNITY_FADER), 1);
near(M.faderToGain(1), M.MAX_VOLUME);
near(20 * Math.log10(M.faderToGain(0.875)), 6);
assert.equal(M.faderToGain(2), M.faderToGain(1));
for (const g of [0, 0.2, 0.8, 1, 1.5, 2.5, M.MAX_VOLUME]) near(M.faderToGain(M.gainToFader(g)), g);
assert.equal(M.snapUnity(0.76), 0.75);
assert.equal(M.snapUnity(0.8), 0.8);
assert.deepEqual([dbText(1), dbText(2), dbText(0.5), dbText(0)], ['0.0 dB', '+6.0 dB', '-6.0 dB', '-inf dB']);

// a boosted project (as the desktop app writes it) loads, plays and saves unchanged
let s = M.changeTrack(M.newSong(), 0, (tr) => { tr.volume = M.MAX_VOLUME; }).song;
s = M.setLaneVolume(s, 0, 1, Math.fround(2.5)).song;
s.master = 1;
const text = M.serializeProject(s), back = M.loadProject(text);
assert.equal(back.tracks[0].volume, M.MAX_VOLUME);
assert.equal(back.tracks[0].laneSet[1].volume, 2.5);
assert.equal(M.serializeProject(back), text);
assert.ok(writeSnapshot(back).includes(M.MAX_VOLUME) && writeSnapshot(back).includes(2.5));
// ... and no further than +12 dB
const data = JSON.parse(text);
data.tracks[0].volume = 9; data.tracks[0].laneSet[1].volume = 9; data.master = 3;
const capped = M.loadProject(JSON.stringify(data));
assert.deepEqual([capped.tracks[0].volume, capped.tracks[0].laneSet[1].volume, capped.master], [M.MAX_VOLUME, M.MAX_VOLUME, 1]);
assert.equal(M.setLaneVolume(s, 0, 1, 9).song.tracks[0].laneSet[1].volume, M.MAX_VOLUME);

// the sound view's knob
const knob = K.GROUPS.flatMap((g) => g.knobs).find((k) => k.id === 'volume'), tr = M.newTrack();
knob.set(tr, 1);
assert.equal(tr.volume, M.MAX_VOLUME);
near(knob.get(tr), 1);
assert.deepEqual([knob.text(1, tr), knob.text(M.UNITY_FADER, tr)], ['+12.0 dB', '0.0 dB']);
near(knob.standard(tr), 0.6);

// a folded track: a clip dragged along it stays on its lane, a group keeps its lanes
s = M.changeTrack(M.newSong(), 0, (t) => { t.collapsed = true; }).song;
s = M.addTrack(s).song;
s = M.changeTrack(s, 1, (t) => { t.collapsed = true; }).song;
const v = new View(); v.song = s; v.width = 1000; v.height = 500;
assert.equal(v.dropLanes(0, v.trackTop(0) + 3, 1, 0, false), 0);    // along its own folded track
assert.equal(v.dropLanes(1, v.trackTop(1) + 3, 1, 1, false), -1);   // onto another folded track: its first lane
assert.equal(v.dropLanes(1, v.trackTop(1) + 3, 1, 1, true), 0);     // a group
console.log('faders: all tests passed');

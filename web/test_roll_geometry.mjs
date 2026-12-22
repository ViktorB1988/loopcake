import assert from 'node:assert/strict';
import { RollView, KEY_W, RULER_H, pitchName, isBlack } from './app/roll-geometry.mjs';
const v = new RollView(); v.width = 900; v.height = 400; v.clipStart = 8; v.ppb = 60; v.topPitch = 72;
assert.equal(v.beatToX(0), KEY_W); assert.equal(v.xToBeat(v.beatToX(2.5)), 2.5);
assert.equal(v.yToPitch(RULER_H + 1), 72); assert.equal(v.yToPitch(RULER_H + 14 + 1), 71); assert.equal(v.pitchToY(71), RULER_H + 14);
assert.equal(v.snap(1.13), 1.25); assert.equal(v.snap(1.13, true), 1.13);
v.clipStart = 0.1; assert.ok(Math.abs(v.snap(1.13) - 1.15) < 1e-9);   // grid counted from the song start, not the clip start
v.clipStart = 0;
const notes = [{ start: 1, length: 1, pitch: 60, velocity: 0.5 }, { start: 3, length: 0.5, pitch: 64, velocity: 1 }];
const r = v.noteRect(notes[0]);
assert.equal(v.hitNote(notes, r.x + r.w / 2, r.y + 3), 0); assert.equal(v.hitNote(notes, r.x + r.w / 2, r.y + 30), -1);
assert.equal(v.edgeOf(notes[0], r.x + r.w - 1), 'r'); assert.equal(v.edgeOf(notes[0], r.x + 2), 'l'); assert.equal(v.edgeOf(notes[0], r.x + r.w / 2), '');
assert.deepEqual(v.notesIn(notes, { x0: 0, y0: 0, x1: 2000, y1: 2000 }), [0, 1]);
const b = v.velBar(notes[0]); assert.equal(v.hitVel(notes, b.x + 3, b.top + 5), 0);
assert.ok(Math.abs(v.velAt(b.y) - 0.5) < 1e-6);
v.ensureVisible([{ pitch: 20 }]); assert.ok(v.topPitch - v.visibleRows() + 1 <= 20 && v.topPitch >= 20);
assert.equal(pitchName(60), 'C4'); assert.ok(isBlack(61) && !isBlack(60));
console.log('ALL ROLL GEOMETRY CHECKS PASSED');

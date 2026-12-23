// Tests of chord mode (web/app/chords.mjs).  Run: node web/test_chords.mjs
import assert from 'node:assert/strict';
import * as C from './app/chords.mjs';

assert.deepEqual(C.chordPitches(C.scaleMask(0), 60), [60, 64, 67, 71]);    // C major: Cmaj7
assert.deepEqual(C.chordPitches(C.scaleMask(0), 62), [62, 65, 69, 72]);    // Dm7
assert.deepEqual(C.chordPitches(C.scaleMask(21), 69), [69, 72, 76, 79]);   // A minor: Am7
assert.equal(C.keyName(21), 'A minor');
assert.equal(C.detectTrackKey({ clips: [] }), null);
assert.equal(C.detectTrackKey({ clips: [{ notes: [57, 60, 64].map((pitch) => ({ pitch, length: pitch === 57 ? 4 : 1 })) }] }), 21);

const sent = [];
const chords = new C.Chords((s, p) => sent.push([s, p]), () => C.scaleMask(0));
chords.on = true;
chords.midi(0x90, 60, 100);
chords.on = false;
chords.midi(0x80, 60, 0);   // the chord still ends after chord mode was switched off
assert.equal(sent.filter(([s]) => s === 0x90).length, 4);
assert.deepEqual(sent.filter(([s]) => s === 0x80).map(([, p]) => p), [60, 64, 67, 71]);
console.log('chords ok');

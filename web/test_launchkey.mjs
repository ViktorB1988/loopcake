// The Launchkey controls against a fake app and keyboard. Run: node web/test_launchkey.mjs
import assert from 'node:assert';
import * as M from './model.mjs';
import * as L from './app/launchkey.mjs';

assert.ok(L.isDawPort('MIDIIN2 (Launchkey Mini MK4 37') && L.isDawPort('MIDIOUT2 (Launchkey Mini MK4 37') && L.isDawPort('Launchkey Mini MK4 37 DAW In'));
assert.ok(!L.isDawPort('Launchkey Mini MK4 37 MIDI') && !L.isDawPort('MIDIIN2 (Other)'));
assert.equal(L.parse(0x90, 112, 100).index, 8);
assert.equal(L.parse(0x99, 36, 90).kind, 'drumPad');
assert.equal(L.parse(0xbf, 28, 5).index, 7);
assert.equal(L.parse(0xb6, 29, 15).index, L.LAYOUT.drum);
assert.equal(L.parse(0xbe, 21, 127), null);

const song = M.newSong();
song.tracks[0].instrument = M.INSTRUMENTS.indexOf('drums');
let time = 0;
const sent = [], log = [];
const host = {
  song, armed: 0, locked: false, stepsOpen: false, stepsClip: null, unit: 0.25, position: 0, playing: false, recording: false,
  arm(t) { this.armed = t; }, openSteps() { this.stepsOpen = true; }, closeSteps() { this.stepsOpen = false; },
  commit(s) { this.song = s; }, selectClip(t, i) { this.stepsClip = { t, i }; },
  togglePlay: () => log.push('play'), stopAndRewind: () => log.push('stop'), record: () => log.push('record'), undo: () => log.push('undo'),
  toggleLoop: () => log.push('loop'), toggleMetronome: () => log.push('metro'), pad: (p, on) => log.push(`pad ${p} ${on}`),
  colour: () => '#f2799f', say() {}, now: () => time,
  rowUses: 0, usedPitch: -1, showRow(p) { this.usedPitch = p; },
};
const k = new L.Launchkey(host);
k.connect((bytes) => sent.push(bytes.join(' ')));
assert.ok(sent.includes('159 12 127') && sent.includes('182 29 1') && sent.some((m) => m.startsWith('153 36 ')));

// drum pads play, buttons and their shifted meanings
k.message(0x99, 36, 90); k.message(0x89, 36, 0);
k.message(0xb0, 115, 127); k.message(0xb0, 63, 127); k.message(0xb0, 115, 127); k.message(0xb0, 117, 127); k.message(0xb0, 63, 0); k.message(0xb0, 105, 127);
assert.deepEqual(log, ['pad 36 true', 'pad 36 false', 'play', 'stop', 'undo', 'loop']);

// the keyboard switches to its DAW layout: the steps open; a pad makes a clip with the note, again removes it
k.message(0xb6, 29, 2);
assert.ok(host.stepsOpen);
sent.length = 0;
k.message(0x90, 100, 100);
assert.equal(host.song.tracks[0].clips.length, 1);
assert.deepEqual(host.song.tracks[0].clips[0].notes.map((n) => [n.start, n.pitch]), [[1, 36]]);
assert.ok(sent.some((m) => m.startsWith('144 100 ')));
k.message(0x90, 100, 100);
assert.equal(host.song.tracks[0].clips[0].notes.length, 0);
host.closeSteps(); sent.length = 0; k.update();
assert.ok(sent.includes('182 29 1'));

// knobs: volume, pan, reverb; no attack on drums, but on a synth
k.message(0xbf, 28, 127); assert.equal(host.song.tracks[0].volume, 1);
k.message(0xbf, 27, 65); assert.equal(host.song.tracks[0].pan, 0);
k.message(0xbf, 25, 64); assert.ok(Math.abs(host.song.tracks[0].effects[0].p[2] - 64 / 127) < 1e-6 && host.song.tracks[0].effects[0].type === 2);
k.message(0xbf, 23, 127); assert.ok(!host.song.tracks[0].env.custom);
host.song = M.setTrackInstrument(host.song, 0, 0).song;
k.message(0xbf, 23, 127); assert.ok(host.song.tracks[0].env.custom && Math.abs(host.song.tracks[0].env.attack - 5.001) < 1e-3);

// a turned knob is not sent back (pan's dead centre would pull it back), but a change made in the app is
time = 1000; sent.length = 0; k.update(); assert.ok(!sent.some((m) => m.startsWith('191 27 ')));
host.song = M.changeTrack(host.song, 0, (t) => { t.pan = 1; }).song;
k.update(); assert.ok(sent.includes('191 27 127'));

// pads follow: synth beats at middle C are drum pad 8 once the track plays drums; a row used on screen wins
const beats = [{ start: 1, pitch: 60 }];
assert.equal(L.soundToShow(beats, 0, true, 4), 8);
assert.equal(L.soundToShow(beats, 8, false, 4), 0);
assert.equal(L.soundToShow(beats, 3, true, 1), 3);
assert.equal(L.soundToShow([], -12, true, 4), 0);
host.song = M.setTrackInstrument(host.song, 0, M.INSTRUMENTS.indexOf('drums')).song;
host.openSteps(); k.update();
host.usedPitch = 43; ++host.rowUses; k.update();
assert.equal(k.sound, 7);
k.message(0xb0, 107, 127);   // pad down: the sound below, highlighted on screen
assert.equal(host.usedPitch, k.stepPitch());

k.disconnect();
assert.equal(sent.at(-1), '159 12 0');
console.log('launchkey ok');

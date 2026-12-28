// The Launchkey controls against a fake app and keyboard. Run: node web/test_launchkey.mjs
import assert from 'node:assert';
import * as M from './model.mjs';
import * as L from './app/launchkey.mjs';
import { drumLibrary } from './app/drum-kit.mjs';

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
const sent = [], log = [], played = [];
const host = {
  song, armed: 0, locked: false, stepsOpen: false, stepsClip: null, unit: 0.25, position: 0, playing: false, recording: false,
  arm(t) { this.armed = t; }, openSteps() { this.stepsOpen = true; }, closeSteps() { this.stepsOpen = false; },
  commit(s) { this.song = s; }, selectClip(t, i) { this.stepsClip = { t, i }; },
  toggleArm(t) { this.armed = this.armed === t ? -1 : t; }, toggleMute(t) { this.song = M.changeTrack(this.song, t, (x) => { x.mute = !x.mute; }).song; },
  addTrack() { this.song = M.addTrack(this.song).song; this.armed = this.song.tracks.length - 1; },
  latency: 0, level: 0, activity() { return this.level; }, canSound(t) { return !this.song.tracks[t].mute && this.audible; }, audible: false, jumpTo: (b) => log.push('jump ' + b),
  togglePlay: () => log.push('play'), stopAndRewind: () => log.push('stop'), record: () => log.push('record'), undo: () => log.push('undo'),
  toggleLoop: () => log.push('loop'), toggleMetronome: () => log.push('metro'),
  colour: () => '#f2799f', say() {}, now: () => time,
  rowUses: 0, usedPitch: -1, showRow(p) { this.usedPitch = p; },
  beat: null, selectedClip: () => -1, playPad: (status, pitch, velocity) => played.push([status, pitch, velocity]),
};
song.tracks[0].instrument = 0;   // (a highlighted drum track would make the pads its drums; see the end)
const k = new L.Launchkey(host);
k.connect((bytes) => sent.push(bytes.join(' ')));
// always the DAW layout, one pad per track (selected bright), the others dark; no sysex before it is allowed
assert.ok(sent.includes('159 12 127') && sent.includes('182 29 2') && !sent.some((m) => m.startsWith('240 ')));
const tint = L.paletteColour('#f2799f');
assert.ok(sent.includes(`144 96 ${tint}`) && sent.includes('144 97 0'));
const rgb = [], text = () => rgb.filter((m) => m[6] === 6);
k.enableSysex((bytes) => rgb.push(bytes));
assert.ok(rgb.filter((m) => m[6] === 4).length === 8);
assert.deepEqual(rgb.find((m) => m[6] === 1), [240, 0, 32, 41, 2, 19, 1, 67, 96, 127, 0, 30, 247]);
assert.equal(text().length, 24);
assert.equal(String.fromCharCode(...text()[2].slice(9, -1)), `${Math.round(k.knobPosition(0) * 100 / 127)} %`);

// drum pads are silent now; buttons and their shifted meanings; up / down jump to start / end
k.message(0x99, 36, 90); k.message(0x89, 36, 0);
k.message(0xb0, 115, 127); k.message(0xb0, 63, 127); k.message(0xb0, 115, 127); k.message(0xb0, 117, 127); k.message(0xb0, 63, 0); k.message(0xb0, 105, 127);
k.message(0xb0, 106, 127); k.message(0xb0, 107, 127);
assert.deepEqual(log, ['play', 'stop', 'undo', 'loop', 'jump 0', 'jump 0']);

// track pads: press selects, again deselects, dark pad adds, during playback mutes
k.message(0x90, 96, 100); assert.equal(host.armed, -1);
k.message(0xb0, 63, 127); k.message(0xb0, 63, 0);
k.message(0x90, 96, 100); assert.equal(host.armed, 0);
k.message(0x90, 97, 100); assert.ok(host.song.tracks.length === 2 && host.armed === 1);
host.playing = true; k.message(0x90, 96, 100); assert.ok(host.song.tracks[0].mute && host.armed === 1);
assert.ok(sent.includes('144 96 1'));
k.message(0x90, 96, 100); assert.ok(!host.song.tracks[0].mute);
rgb.length = 0; host.level = 1; host.audible = true; k.update(); assert.ok(rgb.some((m) => m[6] === 1 && m[8] === 96));   // a sounding track's pad pulses
// every audible track breathes over two seconds, whatever the position (selected: 0.45 up to 0.6); others stay steady
host.audible = true; host.level = 0;
const red = () => rgb.filter((m) => m[6] === 1 && m[8] === 96).at(-1)?.[9];
host.armed = 0; rgb.length = 0; time = 1000; k.update(); assert.equal(red(), Math.round(255 * 0.6) >> 1);
host.position = 2.75; k.update(); assert.equal(red(), Math.round(255 * 0.6) >> 1);
time = 2000; k.update(); assert.equal(red(), Math.round(255 * 0.45) >> 1);
host.audible = false; k.update(); assert.equal(red(), 127);
host.playing = false; host.level = 0; host.armed = 0; host.position = 0; time = 0;

host.song.tracks[0].instrument = M.INSTRUMENTS.indexOf('drums');
// "Drum" picked on the keyboard toggles the Steps view (not right after our own layout message)
k.message(0xb6, 29, 15); assert.ok(!host.stepsOpen);
time = 600; k.message(0xb6, 29, 15); assert.ok(host.stepsOpen);
sent.length = 0;
k.message(0x90, 100, 100);
assert.equal(host.song.tracks[0].clips.length, 1);
assert.deepEqual(host.song.tracks[0].clips[0].notes.map((n) => [n.start, n.pitch]), [[1, 36]]);
assert.ok(sent.some((m) => m.startsWith('144 100 ')));
k.message(0x90, 100, 100);
assert.equal(host.song.tracks[0].clips[0].notes.length, 0);
assert.deepEqual(L.stepLight(3, 16, true, true, false, 9), { colour: L.RED, pulse: true });
assert.deepEqual([L.stepLight(4, 16, false, false, false, 9).colour, L.stepLight(5, 16, false, false, true, 9).colour, L.stepLight(8, 16, false, false, true, 9).colour], [L.FAINT, 11, 9]);
// recording: the playhead's step pulses red; while playing the pads wait for the output latency
sent.length = 0; host.playing = host.recording = true; host.position = 1; host.latency = 0.25; k.update();
assert.ok(sent.includes(`146 98 ${L.RED}`), sent.join(','));
host.playing = host.recording = false; host.position = 0; host.latency = 0;
host.closeSteps(); sent.length = 0; k.update();
assert.ok(sent.includes('182 29 2'));

// knobs: volume, pan, reverb; no attack on drums, but on a synth
k.message(0xbf, 28, 127); assert.equal(host.song.tracks[0].volume, M.MAX_VOLUME);   // the fader's end: +12 dB
assert.equal(k.knobPosition(7), 127);
assert.equal(k.knobValueText(7), '+12.0 dB');
k.message(0xbf, 27, 65); assert.equal(host.song.tracks[0].pan, 0);
k.message(0xbf, 25, 64); assert.ok(Math.abs(host.song.tracks[0].effects[0].p[2] - 64 / 127) < 1e-6 && host.song.tracks[0].effects[0].type === 2);
k.message(0xbf, 23, 127); assert.ok(!host.song.tracks[0].env.custom);
host.song = M.setTrackInstrument(host.song, 0, 0).song;
k.message(0xbf, 23, 127); assert.ok(host.song.tracks[0].env.custom && Math.abs(host.song.tracks[0].env.attack - 5.001) < 1e-3);

// a turned knob is not sent back (pan's dead centre would pull it back), but a change made in the app is
time = 2000; sent.length = 0; k.update(); assert.ok(!sent.some((m) => m.startsWith('191 27 ')));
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
k.message(0xb0, 63, 127); k.message(0xb0, 107, 127); k.message(0xb0, 63, 0);   // Shift + pad down: the sound below, highlighted on screen
assert.equal(host.usedPitch, k.stepPitch());

// back in front after another program left DAW mode: DAW mode, layout, pop-ups, pads, knobs and screen texts all again
k.update(); sent.length = rgb.length = 0;
k.enterDawMode();
assert.ok(['159 12 127', '182 84 1', '182 29 2'].every((m) => sent.includes(m)));
assert.ok(sent.some((m) => m.startsWith('144 96 ')) && sent.some((m) => m.startsWith('191 21 ')));
assert.ok(rgb.filter((m) => m[6] === 4).length === 8 && text().length === 24);

k.disconnect();
assert.equal(sent.at(-1), '159 12 0');
sent.length = 0; k.enterDawMode(); assert.equal(sent.length, 0);   // nothing connected
// a highlighted drum track: the pads are its drums, as in the Beat builder; Shift shows the track pads again
{
  const kick = drumLibrary.drumAt(8), clip = M.newClip(0, 4);
  clip.notes = [M.newNote(0, 0.25, 36 + kick), M.newNote(1, 0.25, 36 + drumLibrary.drumAt(0))];
  host.song = { ...M.newSong(), tracks: [{ ...M.newTrack(), instrument: M.INSTRUMENTS.indexOf('drums'), clips: [clip] }] };
  host.armed = 0; host.stepsOpen = false; host.position = 0; host.playing = false;
  const d = new L.Launchkey(host), out = [];
  d.connect((bytes) => out.push(bytes.join(' ')));
  const pad = L.stepPadNote(8), tint = L.paletteColour('#f2799f');
  assert.ok(out.includes(`144 ${pad} ${tint}`) && out.includes(`144 ${L.stepPadNote(1)} ${L.FAINT}`));
  played.length = 0; out.length = 0; d.message(0x90, pad, 90); assert.ok(out.includes(`144 ${pad} ${L.WHITE}`)); d.message(0x80, pad, 0);
  assert.deepEqual(played, [[0x90, 36 + kick, 90], [0x80, 36 + kick, 0]]);
  // Func + pad erases that drum; Func alone stays the loop button
  log.length = 0; d.message(0xb0, 105, 127); assert.ok(out.includes(`144 ${pad} ${L.RED}`)); d.message(0x90, pad, 90); d.message(0xb0, 105, 0);
  assert.deepEqual([host.song.tracks[0].clips[0].notes.length, log], [1, []]);
  d.message(0xb0, 105, 127); d.message(0xb0, 105, 0); assert.deepEqual(log, ['loop']);
  played.length = 0; d.message(0xb0, 63, 127); d.message(0x90, L.stepPadNote(0), 90); d.message(0xb0, 63, 0);
  assert.deepEqual([played, host.armed], [[], -1]);
  // the Beat builder open: its pads, knobs and transport
  const beat = { calls: [], editedDrum: -1, eraseHeld: false, playing: true, beat: { strength: 1, feel: () => 0.5, hasDrum: (drum) => drum === kick },
    sounding: () => false, pad(i, v) { this.calls.push(['pad', i, Math.round(v * 127)]); }, setFeel(k_, v) { this.calls.push(['feel', k_, Math.round(v * 127)]); },
    togglePlay() { this.calls.push(['play']); }, undo() { this.calls.push(['undo']); } };
  host.beat = beat; out.length = 0; d.update();
  assert.ok(out.includes(`144 ${pad} ${L.paletteColour('#2f6fd6')}`) && out.includes(`144 ${L.stepPadNote(1)} ${L.FAINT}`) && out.includes('176 115 21'));
  d.message(0x90, pad, 100); d.message(0xbf, 22, 64); d.message(0xb0, 115, 127); d.message(0xb0, 63, 127); d.message(0xb0, 117, 127); d.message(0xb0, 105, 127);
  assert.deepEqual(beat.calls, [['pad', 8, 100], ['feel', 1, 64], ['play'], ['undo']]);
  assert.ok(beat.eraseHeld);
  host.beat = null;
}
console.log('launchkey ok');

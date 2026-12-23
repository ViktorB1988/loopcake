// Tests of MIDI and WAV export (web/app/export.mjs).  Run: node web/test_export.mjs   (needs web/host/engine.wasm)
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import * as M from './model.mjs';
import { writeSnapshot } from './snapshot.mjs';
import { midiFile, renderWav, songEndBeat } from './app/export.mjs';

const song = M.newSong();
const clip = M.newClip(0, 2);
clip.notes.push(M.newNote(0, 1, 60, Math.fround(0.8)));
song.tracks[0].clips.push(clip);
assert.equal(songEndBeat(song), 2);

const mid = midiFile(song), hex = Buffer.from(mid).toString('hex');
assert.ok(hex.startsWith('4d546864000000060001'));
assert.ok(hex.includes('903c66'), 'note on');
assert.ok(hex.includes('8360803c00'), 'note off one beat (480 ticks) later');

const module = await WebAssembly.compile(readFileSync(new URL('./host/engine.wasm', import.meta.url)));
const wav = renderWav(module, writeSnapshot(song), song, 48000);
const seconds = 2 * 60 / song.bpm + 3;
assert.equal(wav.length, 44 + Math.ceil(seconds * 48000) * 6);
assert.ok(wav.subarray(44, 44 + 48000).some((b) => b !== 0), 'the note can be heard');
console.log('export ok');

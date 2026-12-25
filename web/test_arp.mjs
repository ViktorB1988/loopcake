// The model edit behind the arpeggiator panel.
import * as M from './model.mjs';
import { noteLevel, heardBeat, clipSounds, trackActivity, canSound } from './app/highlight.mjs';
import { SWATCHES, SWATCH_NAMES, trackColour } from './app/palette.mjs';

let failures = 0;
const check = (ok, msg) => { if (!ok) { failures++; console.log('  FAIL', msg); } };

const song = M.newSong(), on = M.setTrackArp(song, 0, { on: true, pattern: 2 }).song;
check(on.tracks[0].arp.on && on.tracks[0].arp.pattern === 2 && on.tracks[0].arp.rate === 2, 'changes only what is given');
check(!song.tracks[0].arp.on, 'the old song is untouched');
check(M.setTrackArp(on, 0, { on: true }) === null && M.setTrackArp(on, 0, { gate: 0.6 }) === null && M.setTrackArp(on, 5, { on: false }) === null, 'nothing to do');
const out = M.setTrackArp(on, 0, { pattern: 99, rate: -3, octaves: 9, gate: 0 }).song.tracks[0].arp;
check(out.pattern === 9 && out.rate === 0 && out.octaves === 3 && out.gate === Math.fround(0.1), 'values are limited');
check(M.loadProject(M.serializeProject(on)).tracks[0].arp.pattern === 2, 'saved in the project');

// which notes an arpeggiator plays (arpAffects in engine/Song.h), and lighting them as heard
const notes = M.parseProject({ bpm: 120, tracks: [{ instrument: 'synth', clips: [{ start: 0, length: 4, notes: [[0, 1, 60, 1]] }, { start: 4, length: 4, arp: true, notes: [] }] }] });
check(!M.arpAffects(notes.tracks[0], 0) && M.arpAffects(notes.tracks[0], 1) && !M.arpAffects(notes.tracks[0], 2), "the clip's own switch");
check(M.arpAffects(M.setTrackArp(notes, 0, { on: true }).song.tracks[0], 0), "the track's arpeggiator");
const laned = structuredClone(notes); laned.tracks[0].arp.on = true; laned.tracks[0].laneSet = [{ ...M.newLane(), ownArp: true }];
check(!M.arpAffects(laned.tracks[0], 0), "a lane's own settings win");
const heard = () => 0.5;
check(noteLevel(notes, 0, 0, 60, 0, 1, 0.5, heard) === 1 && noteLevel(notes, 0, 0, 60, 0, 1, 1.01, heard) === 0, 'plain note: lit while it sounds');
check(noteLevel(notes, 0, 1, 60, 4, 1, 4.5, heard) === 0.5 && noteLevel(notes, 0, 1, 60, 4, 1, 5.05, heard) === 0.5 && noteLevel(notes, 0, 1, 60, 4, 1, 5.09, heard) === 0, 'arp note: the engine level, with the fade');
check(heardBeat(4, 0.25, 120) === 3.5 && heardBeat(0.1, 0.25, 120) === 0 && heardBeat(-2, 0.25, 120) === -2.5, 'the position waits for the sound');
check(clipSounds(notes, 0, 0, -1, new Set()) && !clipSounds(notes, 0, 0, 1, new Set()) && clipSounds(notes, 0, 0, 1, new Set(['0:0'])), 'solo');
check(trackActivity(notes, 0, 0, () => true, heard) === 1 && trackActivity(notes, 0, 2, () => true, heard) === 0 && trackActivity(notes, 0, 0, () => false, heard) === 0, 'activity for the pads');

check(canSound(notes, 0, -1, new Set()) && !canSound(notes, 0, 1, new Set()) && canSound(notes, 0, 1, new Set(['0:0'])) && !canSound(M.newSong(), 0, -1, new Set()), 'can be heard: unsilenced and with notes');

// 16 track colours, as the desktop app saves them
const many = M.parseProject({ tracks: [{ colour: 15, autoSlot: 12, clips: [] }, { colour: 40, clips: [] }] });
check(many.tracks[0].colour === 15 && many.tracks[0].autoSlot === 12 && many.tracks[1].colour === 15, 'colours 0..15');
check(M.loadProject(M.serializeProject(many)).tracks[0].colour === 15, 'and saved');
check(SWATCHES.length === 16 && SWATCH_NAMES.length === 16 && new Set(SWATCHES).size === 16 && trackColour(many.tracks[0]) === SWATCHES[15], 'palette');

console.log(failures ? failures + ' CHECKS FAILED' : 'ALL ARP CHECKS PASSED');
process.exit(failures ? 1 : 0);

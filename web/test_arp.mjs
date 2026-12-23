// The model edit behind the arpeggiator panel.
import * as M from './model.mjs';

let failures = 0;
const check = (ok, msg) => { if (!ok) { failures++; console.log('  FAIL', msg); } };

const song = M.newSong(), on = M.setTrackArp(song, 0, { on: true, pattern: 2 }).song;
check(on.tracks[0].arp.on && on.tracks[0].arp.pattern === 2 && on.tracks[0].arp.rate === 2, 'changes only what is given');
check(!song.tracks[0].arp.on, 'the old song is untouched');
check(M.setTrackArp(on, 0, { on: true }) === null && M.setTrackArp(on, 0, { gate: 0.6 }) === null && M.setTrackArp(on, 5, { on: false }) === null, 'nothing to do');
const out = M.setTrackArp(on, 0, { pattern: 99, rate: -3, octaves: 9, gate: 0 }).song.tracks[0].arp;
check(out.pattern === 9 && out.rate === 0 && out.octaves === 3 && out.gate === Math.fround(0.1), 'values are limited');
check(M.loadProject(M.serializeProject(on)).tracks[0].arp.pattern === 2, 'saved in the project');

console.log(failures ? failures + ' CHECKS FAILED' : 'ALL ARP CHECKS PASSED');
process.exit(failures ? 1 : 0);

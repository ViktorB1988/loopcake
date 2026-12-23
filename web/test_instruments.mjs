// The instrument picker's list and the model edit behind it.
import * as M from './model.mjs';
import { ITEMS, search } from './app/instruments.mjs';

let failures = 0;
const check = (ok, msg) => { if (!ok) { failures++; console.log('  FAIL', msg); } };

const builtIn = M.INSTRUMENTS.map((_, i) => i).filter((i) => i !== M.INSTRUMENT_VST);
check(ITEMS.length === builtIn.length && builtIn.every((i) => ITEMS.filter((it) => it.index === i).length === 1), 'every built-in instrument is listed exactly once');
check(search('wood knock')[0]?.label === 'Wood block' && search('zzz').length === 0, 'search');

const song = M.newSong(), at = (n) => M.INSTRUMENTS.indexOf(n);
const bass = M.setTrackInstrument(song, 0, at('bass')).song;
check(bass.tracks[0].instrument === at('bass') && bass.tracks[0].cutoff === Math.fround(0.45), 'instrument and its starting sound');
check(song.tracks[0].instrument === 0, 'the old song is untouched');
check(M.setTrackInstrument(bass, 0, at('bass')) === null && M.setTrackInstrument(bass, 0, M.INSTRUMENT_VST) === null && M.setTrackInstrument(bass, 9, 0) === null, 'nothing to do');
const custom = M.changeTrack(bass, 0, (t) => { t.env = { ...t.env, custom: true, attack: 0.5 }; }).song;
const organ = M.setTrackInstrument(custom, 0, at('organ')).song;
check(!organ.tracks[0].env.custom && organ.tracks[0].envStash.length === 1, 'custom envelope is put aside');
const back = M.setTrackInstrument(organ, 0, at('bass')).song;
check(back.tracks[0].env.attack === 0.5 && back.tracks[0].envStash.length === 0, '... and comes back');

console.log(failures ? failures + ' CHECKS FAILED' : 'ALL INSTRUMENT CHECKS PASSED');
process.exit(failures ? 1 : 0);

// The instrument picker's list and the model edit behind it.
import * as M from './model.mjs';
import { ITEMS, search } from './app/instruments.mjs';
import { favouriteItems } from './app/favourites.mjs';
import { defaultEnv, hasEnvelope } from './app/env-model.mjs';
import { writeSnapshot } from './snapshot.mjs';
import { renderWav } from './app/export.mjs';
import { existsSync, readFileSync } from 'node:fs';

let failures = 0;
const check = (ok, msg) => { if (!ok) { failures++; console.log('  FAIL', msg); } };

const builtIn = M.INSTRUMENTS.map((_, i) => i).filter((i) => i !== M.INSTRUMENT_VST);
check(ITEMS.length === builtIn.length && builtIn.every((i) => ITEMS.filter((it) => it.index === i).length === 1), 'every built-in instrument is listed exactly once');
check(search('wood knock')[0]?.label === 'Wood block' && search('zzz').length === 0, 'search');

const song = M.newSong(), at = (n) => M.INSTRUMENTS.indexOf(n);

// the picker's types: favourites first, then alphabetical; within a type the list's own order
const types = [...new Set([...favouriteItems([{ name: 'Mine' }]), ...ITEMS].map((it) => it.category))];
check(types.join() === 'Favourites,Acid,Ambient,Bass,Classic,Cyberpunk,Dystopian,Eerie,Keys,Leads and winds,Noise,Pads and strings,Plucked and mallets,Synth brass,Wood and brass,Wooden percussion', 'types in alphabetical order: ' + types.join());
const of = (c) => ITEMS.filter((it) => it.category === c).map((it) => it.label).join();
check(of('Classic') === 'Synth,Piano,Drum machine' && of('Synth brass') === 'Analog brass,Brass stab,Braam,Soft brass,Laser brass', 'order within a type');
check(of('Eerie') === 'Theremin,Ghost choir,Haunted music box,Whispers,Glass harmonica', 'the eerie sounds in their order');
check(search('cyberpunk').length === 5 && search('dystopian').length === 5 && search('synth brass').some((it) => it.label === 'Braam') && search('eerie').length === 5, 'the new sounds are found');

// against the C++ sources: names and their order, the picker's texts and types, the default envelopes
const source = (p) => readFileSync(new URL('../' + p, import.meta.url), 'utf8');
const labels = new Map([...source('engine/Song.h').matchAll(/case Instrument::(\w+):\s*return "([^"]+)";/g)].map((m) => [m[1], m[2].toLowerCase()]));
const order = source('engine/Song.h').match(/enum class Instrument \{([^}]*)\}/)[1].replace(/\/\/.*/g, '').split(',').map((s) => s.trim()).filter(Boolean);
// (the enum starts with synth, drums, piano, vst: those are named differently on screen)
check(order.length === M.INSTRUMENTS.length && order.every((id, i) => M.INSTRUMENTS[i] === (i < 4 ? id : labels.get(id))), 'names in the order of the enum');
const listed = [...source('Source/MainTracks.cpp').matchAll(/\{ "([^"]*)", "([^"]*)", "([^"]*)", \(int\) Instrument::(\w+), "([^"]*)" \},/g)];
check(listed.length > 75 && listed.every(([, label, detail, words, id, category]) => {
  const it = ITEMS.find((x) => x.index === order.indexOf(id));
  return it && it.label === label && it.detail === detail && it.words === words && it.category === category;
}), 'the same texts as the desktop list');
const envs = [...source('engine/ToneEngine.cpp').matchAll(/case Instrument::(\w+):\s+return env\(([^)]*)\);/g)];
check(envs.length > 75 && envs.every(([, id, args]) => [0, 0.3, 1].every((decay) => {
  const i = order.indexOf(id), e = defaultEnv(i, decay);
  const want = args.split(',').map((a) => Function('decay', 'return ' + a.replace(/(\d)f\b/g, '$1'))(decay));
  return !hasEnvelope(i) || [e.attack, e.decay, e.sustain, e.release].every((v, k) => Math.abs(v - want[k]) < 1e-6);
})), 'the same default envelopes as the engine');

// every new sound is heard, stays finite and survives saving; the engine knows its number
const engine = new URL('./host/engine.wasm', import.meta.url);
if (!existsSync(engine)) console.log('  (the engine is not built: the listening checks are left out)');
else {
  const module = await WebAssembly.compile(readFileSync(engine));
  const sounds = new Set();
  for (const it of ITEMS.filter((x) => x.index > at('bloom'))) {
    const made = M.setTrackInstrument(M.newSong(), 0, it.index).song, clip = M.newClip(0, 2);
    clip.notes.push(M.newNote(0, 2, 48, Math.fround(0.8)));
    made.tracks[0].clips.push(clip);
    check(M.parseProject(JSON.parse(M.serializeProject(made))).tracks[0].instrument === it.index, it.label + ' is saved and loaded');
    const wav = renderWav(module, writeSnapshot(made), made, 8000), body = wav.subarray(44);
    check(body.some((b) => b !== 0), it.label + ' can be heard');
    sounds.add(Buffer.from(body).toString('base64'));
  }
  check(sounds.size === 21, 'twenty-one different sounds');
}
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

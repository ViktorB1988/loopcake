// The instrument picker's list and the model edit behind it.
import * as M from './model.mjs';
import { ITEMS, search, envMarked } from './app/instruments.mjs';
import { pack, fitBlocks, sideways, familyColour, BLOCK_GAP, BLOCK_PAD } from './app/category-blocks.mjs';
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
check(types.join() === 'Favourites,Acid,Ambient,Bass,Classic,Cyberpunk,Dystopian,Eerie,Leads and winds,Noise,Pads and strings,Plucked and mallets,Synth brass,Wood and brass,Wooden percussion', 'types in alphabetical order: ' + types.join());
const of = (c) => ITEMS.filter((it) => it.category === c).map((it) => it.label).join();
check(of('Classic') === 'Synth,Piano,Drum machine,Organ' && of('Synth brass') === 'Analog brass,Brass stab,Braam,Soft brass,Laser brass', 'order within a type');
check(of('Eerie') === 'Theremin,Ghost choir,Haunted music box,Whispers,Glass harmonica', 'the eerie sounds in their order');
check(search('cyberpunk').length === 5 && search('dystopian').length === 5 && search('synth brass').some((it) => it.label === 'Braam') && search('eerie').length === 5, 'the new sounds are found');

// the blocks: each whole in a column, in order, the longest column as short as it can be
const packed = pack([100, 60, 60, 100], 2);
check(packed.places.map((p) => p.column + ':' + p.y).join() === '0:0,0:' + (100 + BLOCK_GAP) + ',1:0,1:' + (60 + BLOCK_GAP) && packed.tallest === 160 + BLOCK_GAP, 'two even columns');
check(pack([50, 50], 1).tallest === 100 + BLOCK_GAP && pack([50], 4).places[0].column === 0 && pack([], 3).tallest === 0, 'one column, one block, none');
const counts = types.slice(1).map((c) => ITEMS.filter((it) => it.category === c).length);
for (const columns of [2, 3, 4, 6]) {
  const { places, heights, tallest } = fitBlocks(counts, columns, 700, { high: 21, low: 16, otherwise: 19, headingExtra: 3 });
  check(places.every((p, i) => p.column < columns && p.y + heights[i] <= tallest
    && (i === 0 || (p.column === places[i - 1].column ? p.y === places[i - 1].y + heights[i - 1] + BLOCK_GAP : p.column === places[i - 1].column + 1 && p.y === 0))), columns + ' columns: whole blocks in order');
}
const roomy = fitBlocks([3, 3], 2, 500, { high: 21, low: 16, headingExtra: 3 }), tight = fitBlocks([30], 1, 100, { high: 21, low: 16, otherwise: 19 });
check(roomy.row === 21 && roomy.heights[0] === 24 + 63 + BLOCK_PAD && tight.row === 19 && tight.tallest > 100, 'the tallest rows that fit, else the fallback');
check(fitBlocks([10], 1, 10 * 18.5 + 18.5 + BLOCK_PAD, { high: 21, low: 11, step: 0.5 }).row === 18.5, 'half steps');
// left / right: the nearest entry of the next column
const at_ = [{ x: 0, y: 0 }, { x: 0, y: 40 }, { x: 1, y: 30 }, { x: 1, y: 90 }, { x: 2, y: 0 }];
check(sideways(at_, 1, 1) === 2 && sideways(at_, 3, -1) === 1 && sideways(at_, 0, 1) === 2 && sideways(at_, 4, 1) === 4 && sideways(at_, 0, -1) === 0, 'sideways');
check(types.slice(1).every((c) => c === 'Noise' || familyColour(c) !== familyColour('Noise')) && familyColour('Favourites') !== familyColour('Noise'), 'every type has its family colour');

// the "ENV" mark: the instrument with an envelope of its own, and those put aside
const marked = M.changeTrack(M.newSong(), 0, (t) => { t.env = { ...t.env, custom: true }; }).song;
check([...envMarked(marked.tracks[0])].join() === '0' && envMarked(M.newSong().tracks[0]).size === 0 && envMarked(undefined).size === 0, 'ENV mark');
check([...envMarked(M.setTrackInstrument(marked, 0, at('bass')).song.tracks[0])].join() === '0', 'ENV mark of an envelope put aside');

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

// Tests of effects and lane / clip sound settings (web/app/sound-model.mjs).  Run: node web/test_sound.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import * as S from './app/sound-model.mjs';
import * as K from './app/sound-knobs.mjs';
import { pasteAtHeld, copyClips, copyTracks } from './app/clipboard.mjs';
import { writeSnapshot } from './snapshot.mjs';

assert.equal(S.paramText(1, 0, 0.5), '1/4');
assert.equal(S.paramText(5, 0, 0.5), '-20 dB');
assert.equal(S.paramText(2, 2, 0.25), '25%');

let song = M.newSong();
song.tracks[0].clips.push(M.newClip(0, 4));
song.tracks[0].effects.push(S.newEffect(2));
const lane = { t: 0, lane: 0 }, clip = { t: 0, clip: 0 };

assert.equal(S.inherited(song, clip).effects.length, 1);   // follows the track
song = S.setOwn(song, lane, 'pan', true);
song = S.changeBlock(song, lane, (b) => { b.pan = -0.5; });
assert.equal(S.inherited(song, clip).pan, -0.5);           // the clip follows its lane
song = S.setOwn(song, clip, 'pan', true);
assert.equal(S.ownBlock(song, clip).pan, -0.5);            // starts from what was heard
song = S.setOwn(song, clip, 'fx', true);
song = S.changeBlock(song, clip, (b, tr) => { S.effectList(b, tr).push(S.newEffect(1)); });
assert.equal(S.ownBlock(song, clip).effects.length, 2); assert.equal(song.tracks[0].effects.length, 1);
song = S.setOwn(song, clip, 'fx', false);
assert.equal(S.inherited(song, clip).effects.length, 1);

// survives saving and loading
const back = M.loadProject(M.serializeProject(song));
assert.equal(back.tracks[0].laneSet[0].ownPan, true); assert.equal(back.tracks[0].clips[0].over.ownPan, true);
assert.equal(back.tracks[0].effects[0].type, 2);
assert.equal(S.exists(song, { t: 0, clip: 5 }), false);

// A new track takes over the instrument and sound of the active one, not level or effects; Novation Play is not doubled
{
  const s = M.newSong(), a = s.tracks[0];
  Object.assign(a, { instrument: 1, cutoff: 0.3, resonance: 0.4, volume: 0.2, pan: -0.5, drumOrder: [...Array(16).keys()].reverse() });
  a.env.custom = true; a.envStash.push({ instrument: 0, env: M.newEnv() }); a.effects.push(S.newEffect(2)); a.arp.on = true;
  const n = M.addTrack(s, 0).song.tracks[1];
  for (const k of ['instrument', 'cutoff', 'resonance', 'env', 'envStash', 'drumOrder']) assert.deepEqual(n[k], a[k]);
  assert.deepEqual([n.volume, n.pan, n.effects, n.arp.on, n.clips], [M.newTrack().volume, 0, [], false, []]);
  assert.equal(M.addTrack(s).song.tracks[1].instrument, 0);   // (no track active: the default one)
  a.instrument = M.INSTRUMENT_VST; a.vstId = 'VST3-Play-8e17d52a-102d974f';
  const p = M.addTrack(s, 0).song.tracks[1];
  assert.deepEqual([p.instrument, p.vstId], [0, '']);
}

// Copy / paste sound: a track takes everything, a lane everything but instrument and volume; clips and names stay
{
  const s = M.newSong(), a = s.tracks[0];
  Object.assign(a, { instrument: 1, volume: 0.4, pan: -0.5 }); a.effects.push(S.newEffect(2)); a.arp.on = true;
  s.tracks.push(M.newTrack('Keep')); s.tracks[1].clips.push(M.newClip(0, 4)); s.tracks[1].mute = true;
  const copy = M.copySound(s, 0);
  const lane = M.pasteSound(s, copy, 1, 1);
  assert.equal(lane.instrumentTaken, false);
  const b = lane.song.tracks[1], l = b.laneSet[1];
  assert.deepEqual([b.instrument, b.volume, l.ownSound, l.ownArp, l.arp.on, l.ownFx, l.effects.length, l.ownPan], [0, M.newTrack().volume, true, true, true, true, 1, false]);
  const whole = M.pasteSound(s, copy, 1), w = whole.song.tracks[1];
  assert.equal(whole.instrumentTaken, true);
  assert.deepEqual([w.instrument, w.volume, w.pan, w.effects.length, w.arp.on, w.name, w.mute, w.clips.length], [1, 0.4, -0.5, 1, true, 'Keep', true, 1]);
  assert.equal(s.tracks[1].instrument, 0);   // (the old song stays: that is the undo)
  // a lane's own settings are what is copied from it, its pan included
  a.laneSet = [M.newLane()]; Object.assign(a.laneSet[0], { ownPan: true, pan: 0.75, ownSound: true, cutoff: 0.2 });
  const own = M.pasteSound(s, M.copySound(s, 0, 0), 1).song.tracks[1];
  assert.deepEqual([own.pan, own.cutoff, own.effects.length], [0.75, 0.2, 1]);
  // a second Novation Play is refused, the rest of the sound still arrives
  Object.assign(a, { instrument: M.INSTRUMENT_VST, vstId: 'VST3-Play-8e17d52a-102d974f' });
  const play = M.pasteSound(s, M.copySound(s, 0), 1);
  assert.deepEqual([play.instrumentTaken, play.song.tracks[1].instrument, play.song.tracks[1].volume], [false, 0, 0.4]);
}

// ---- the sound patch (SoundPatch): saved as "patch" with only the values that differ, as Source/ProjectFile.cpp
{
  let s = M.newSong();
  assert.equal('patch' in M.projectToObject(s).tracks[0], false);
  s = M.changeTrack(s, 0, (tr) => { tr.patch.lfoAmt = 0.5; tr.patch.osc2Pitch = 0.75; tr.volume = 0.25; tr.cutoff = 0.1; tr.effects.push(S.newEffect(1)); }).song;
  assert.deepEqual(M.projectToObject(s).tracks[0].patch, { lfoAmt: 0.5, osc2Pitch: 0.75 });
  const back = M.loadProject(M.serializeProject(s)).tracks[0].patch;
  assert.deepEqual(back, s.tracks[0].patch);
  assert.deepEqual(M.parseProject({ tracks: [{ patch: { detune: 7, spread: -1 } }] }).tracks[0].patch, { ...M.newPatch(), detune: 1 });
  // the engine gets all nine values (after the arpeggiator), and a change reaches the snapshot
  assert.equal(writeSnapshot(s).length, writeSnapshot(M.newSong()).length + 5);   // (one effect)
  assert.deepEqual([...writeSnapshot(s).slice(22, 31)], M.PATCH_KEYS.map((k) => s.tracks[0].patch[k]));
  // copied with "Copy sound" / "Paste sound"
  const two = M.addTrack(s).song;
  two.tracks[1].patch = M.newPatch();
  assert.deepEqual(M.pasteSound(two, M.copySound(two, 0), 1).song.tracks[1].patch, s.tracks[0].patch);
  // "Revert to default": the instrument's own sound, the effects stay
  const r = M.revertSound(s, 0).song.tracks[0];
  assert.deepEqual([r.patch, r.env.custom, r.cutoff, r.volume, r.effects.length], [M.newPatch(), false, Math.fround(0.65), M.newTrack().volume, 1]);
  // up to eight effects
  assert.equal(M.MAX_EFFECTS, 8);
  s.tracks[0].effects = Array.from({ length: 9 }, () => S.newEffect(1));
  assert.equal(M.loadProject(M.serializeProject(s)).tracks[0].effects.length, 8);
}

// ---- the knobs of the Sound view
{
  const tr = M.newTrack(), knobs = K.GROUPS.flatMap((g) => g.knobs), knob = (id) => knobs.find((k) => k.id === id);
  assert.equal(K.hasOwnSound(tr), false);
  assert.ok(Math.abs(K.knobToTime(K.timeToKnob(0.3)) - 0.3) < 1e-9);
  knob('env.attack').set(tr, knob('env.attack').standard(tr));
  assert.equal(tr.env.custom, true); assert.equal(K.hasOwnSound(tr), true);
  assert.equal(knob('patch.osc2Pitch').text(1), '+24 st'); assert.equal(knob('patch.osc2Detune').text(0), '-50 cents');
  const drums = { ...M.newTrack(), instrument: 1 };
  assert.deepEqual(knobs.filter((k) => k.works(drums)).map((k) => k.id), ['cutoff', 'resonance', 'volume']);
  assert.deepEqual(knobs.filter((k) => k.works({ ...M.newTrack(), instrument: M.INSTRUMENT_VST })).map((k) => k.id), ['volume']);
  assert.equal(K.knobName(knob('cutoff'), drums), 'Tone');
  // the curve: dragging a point changes its own value(s)
  const env = { attack: 0.01, decay: 0.2, sustain: 0.5, release: 0.3 }, p = K.curvePoints(env, 200, 100);
  assert.equal(p.length, 4); assert.equal(p[1][1], 50);
  assert.deepEqual(Object.keys(K.curveDrag(env, 1, 10, -10, 200, 100)), ['decay', 'sustain']);
  assert.ok(K.curveDrag(env, 0, 20, 0, 200, 100).attack > env.attack);
}

// ---- making room, stopping at clips, and Ctrl+V while the position bar is held
{
  const s = M.newSong(), at = (start, length = 4, lane = 0) => ({ ...M.newClip(start, length), lane });
  s.tracks[0].clips.push(at(0), at(6), at(11, 2), at(30), at(8, 4, 1));
  assert.deepEqual(M.makeRoom(s, [[0, at(8)]]).tracks[0].clips.map((c) => c.start), [0, 12, 16, 30, 8]);
  const g = M.newSong();
  g.tracks[0].clips.push(at(0), at(10), at(16), at(24));
  const sel = [[0, 1], [0, 2]];
  assert.deepEqual([-9, -2, 9].map((d) => M.stopAtClips(g, sel, d)), [-6, -2, 4]);
  const same = pasteAtHeld(g, copyClips(g, [[0, 0]]), 10, 0);
  assert.equal(same.song.tracks[0].clips[same.placed[0][1]].start, 10);
  assert.deepEqual(same.song.tracks[0].clips.map((c) => c.start), [0, 14, 18, 24, 10]);
  const other = pasteAtHeld(g, copyClips(s, [[0, 0]]), 16, -1, copyTracks(s));
  assert.equal(other.song.tracks[0].clips[other.placed[0][1]].start, 16);
  assert.deepEqual(other.song.tracks[0].clips.map((c) => c.start), [0, 10, 20, 24, 16]);
}
console.log('sound ok');

// ---- the settings only some instruments have (engine/InstrumentExtras.h)
{
  const at = (name) => ({ ...M.newTrack(), instrument: M.INSTRUMENTS.indexOf(name) });
  const special = K.GROUPS.find((g) => g.special);
  const shown = (tr) => special.knobs.filter((k) => k.works(tr)).map((k) => K.knobName(k, tr));
  assert.deepEqual(shown(at('white noise')), ['Freq', 'Focus', 'Random', 'Grain', 'Smooth']);
  assert.deepEqual(shown(at('wind')), ['Speed', 'Gusts', 'Whistle', 'Random']);
  assert.deepEqual(shown(at('crackle')), ['Density', 'Length']);
  assert.deepEqual(shown(at('synth')), []); assert.deepEqual(shown(at('bloom')), []); assert.deepEqual(shown(at('drums')), []);
  assert.equal(K.groupTitle(special, at('white noise')), 'White noise');
  const noise = at('white noise'), [freq, , random] = special.knobs;
  assert.equal(freq.get(noise), 0.5); assert.equal(freq.standard(noise), 0.5);
  assert.equal(freq.text(0, noise), '60 Hz'); assert.equal(freq.text(1, noise), '15.0 kHz'); assert.equal(random.text(0.25, noise), '25 %');
  assert.equal(special.knobs[0].text(0.5, at('wind')), '0.17 Hz');
  random.set(noise, 0.75);
  assert.deepEqual([noise.patch.extraFor, noise.patch.extra0, noise.patch.extra2], [noise.instrument, -1, 0.75]);
  noise.instrument = M.INSTRUMENTS.indexOf('wind');
  assert.equal(special.knobs[2].get(noise), 0.5);            // another instrument's values are not taken
  special.knobs[0].set(noise, 0.25);
  assert.deepEqual([noise.patch.extraFor, noise.patch.extra0, noise.patch.extra2], [noise.instrument, 0.25, -1]);
  // saved, handed to the engine, and reset by "Revert to default"
  let s = M.newSong(); s.tracks[0] = noise;
  const back = M.loadProject(M.serializeProject(s)).tracks[0];
  assert.deepEqual([back.patch.extraFor, back.patch.extra0, back.patch.extra1], [noise.instrument, 0.25, -1]);
  assert.equal(M.revertSound(s, 0).song.tracks[0].patch.extraFor, -1);
}

// ---- a take lane in the Sound view
{
  let s = M.newSong(); s.tracks[0].minLanes = 2; s.tracks[0].effects.push(S.newEffect(2));
  const shown = S.laneStandIn(s.tracks[0], 1);
  assert.deepEqual([shown.cutoff, shown.volume, shown.effects.length], [s.tracks[0].cutoff, 1, 1]);   // what it plays: the track's
  assert.equal(S.editLane(s, 0, 1, () => {}), null);
  // only what is changed becomes the lane's own
  const loud = S.editLane(s, 0, 1, (t) => { t.volume = 0.5; }).tracks[0].laneSet[1];
  assert.deepEqual([loud.volume, loud.ownSound, loud.ownFx], [0.5, false, false]);
  s = S.editLane(s, 0, 1, (t) => { K.setEnv(t, { attack: 0.5 }); });
  let l = s.tracks[0].laneSet[1];
  assert.deepEqual([l.ownSound, l.ownFx, l.env.attack, l.cutoff], [true, false, 0.5, s.tracks[0].cutoff]);
  assert.equal(s.tracks[0].env.custom, false);
  s = S.editLane(s, 0, 1, (t) => { t.effects[0].p[2] = 1; });
  l = s.tracks[0].laneSet[1];
  assert.deepEqual([l.ownFx, l.effects[0].p[2], s.tracks[0].effects[0].p[2]], [true, 1, S.newEffect(2).p[2]]);
  // "Follow track" gives up sound, effects and volume, not the pan
  s = S.changeBlock(s, { t: 0, lane: 1 }, (b) => { b.ownPan = true; b.pan = 0.5; b.volume = 0.5; });
  l = S.followTrack(s, 0, 1).tracks[0].laneSet[1];
  assert.deepEqual([l.ownSound, l.ownFx, l.effects.length, l.volume, l.ownPan], [false, false, 0, 1, true]);
  assert.equal(S.followTrack(M.newSong(), 0, 1), null);
}

// ---- the lane's own fader
{
  let s = M.newSong(); s.tracks[0].minLanes = 3;
  assert.equal(M.setLaneVolume(s, 0, 0, 0.5), null);         // lane 1 has none
  assert.equal(M.setLaneVolume(s, 0, 1, 1), null);
  s = M.setLaneVolume(s, 0, 2, 0.5).song;
  assert.deepEqual(s.tracks[0].laneSet.map((l) => l.volume), [1, 1, 0.5]);
  assert.equal(M.loadProject(M.serializeProject(s)).tracks[0].laneSet[2].volume, 0.5);
  assert.notDeepEqual(writeSnapshot(s), writeSnapshot(M.newSong()));
  assert.equal(M.setLaneVolume(s, 0, 2, 1).song.tracks[0].laneSet.length, 0);   // nothing left to say
  s = M.setLaneVolume(s, 0, 1, 0.25).song;
  assert.equal(M.deleteLane(s, 0, 0).song.tracks[0].laneSet[0].volume, 1);      // moved up to lane 1: no fader, so full
}
console.log('instrument settings and lane faders ok');


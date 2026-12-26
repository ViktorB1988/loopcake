// Tests of effects and lane / clip sound settings (web/app/sound-model.mjs).  Run: node web/test_sound.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import * as S from './app/sound-model.mjs';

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
console.log('sound ok');

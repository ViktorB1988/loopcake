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
console.log('sound ok');

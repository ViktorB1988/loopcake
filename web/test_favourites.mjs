// Tests of the favourite sounds (web/app/favourites.mjs).  Run: node web/test_favourites.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import * as F from './app/favourites.mjs';
import { ITEMS, search } from './app/instruments.mjs';
import { newEffect } from './app/sound-model.mjs';

const store = () => { const m = new Map(); return { getItem: (k) => m.get(k) ?? null, setItem: (k, v) => { m.set(k, String(v)); } }; };

const song = M.newSong(), a = song.tracks[0];
Object.assign(a, { instrument: 1, cutoff: Math.fround(0.3), volume: Math.fround(0.2), pan: -0.5, drumOrder: [...Array(16).keys()].reverse() });
a.env.custom = true; a.patch.lfoAmt = 0.5; a.effects.push(newEffect(2)); a.arp.on = true; a.clips.push(M.newClip(0, 4));
song.tracks.push(M.newTrack('Keep'));
Object.assign(song.tracks[1], { volume: Math.fround(0.9), pan: 0.25 });
song.tracks[1].clips.push(M.newClip(4, 4));

// saving: the name is trimmed and cut to 24 characters; the same name (ignoring case) replaces
let r = F.addFavourite([], song, 0, '  Fat kit  ');
assert.deepEqual([r.name, r.replaced, r.list.length, r.list[0].sound.clips.length], ['Fat kit', false, 1, 0]);
assert.equal(F.addFavourite(r.list, song, 0, 'x'.repeat(30)).name.length, F.NAME_MAX);
assert.equal(F.addFavourite(r.list, song, 0, '   '), null);
assert.equal(F.addFavourite(r.list, song, 5, 'no track'), null);
const again = F.addFavourite(r.list, song, 1, 'FAT KIT');
assert.deepEqual([again.replaced, again.list.length, again.list[0].name, again.list[0].sound.instrument], [true, 1, 'FAT KIT', 0]);

// storage: the entry format of the desktop app, and everything comes back
const s = store();
assert.deepEqual(F.loadFavourites(s), []);
assert.equal(F.saveFavourites(r.list, s), true);
const entry = JSON.parse(s.getItem('loopcake.favourites'))[0];
assert.deepEqual([Object.keys(entry), entry.name, entry.sound.version, entry.sound.tracks.length], [['name', 'sound'], 'Fat kit', 2, 1]);
const list = F.loadFavourites(s);
for (const k of ['instrument', 'cutoff', 'env', 'patch', 'drumOrder', 'effects', 'arp']) assert.deepEqual(list[0].sound[k], r.list[0].sound[k], k);

// unreadable storage: nothing listed, but a copy is kept
const bad = store(); bad.setItem('loopcake.favourites', '{oops');
assert.deepEqual(F.loadFavourites(bad), []); assert.equal(bad.getItem('loopcake.favourites.broken'), '{oops');
const full = { getItem: () => null, setItem: () => { throw new Error('quota'); } };
assert.equal(F.saveFavourites(list, full), false);

// an entry that cannot be read is not listed, but saving keeps it
const mixed = store(), alien = { name: 'From later', sound: { format: 3 } };
mixed.setItem('loopcake.favourites', JSON.stringify([alien, entry, 5]));
assert.deepEqual(F.loadFavourites(mixed).map((f) => f.name), ['Fat kit']);
F.saveFavourites([], mixed);
assert.deepEqual(JSON.parse(mixed.getItem('loopcake.favourites')), [alien, 5]);
// broken storage that cannot be set aside, or storage that cannot be read: never written over
let kept = '{oops';
const stuck = { getItem: () => kept, setItem: (k, v) => { if (k.endsWith('.broken')) throw new Error('quota'); kept = v; } };
assert.equal(F.saveFavourites(list, stuck), false); assert.equal(kept, '{oops');
const blocked = { getItem: () => { throw new Error('blocked'); }, setItem: () => assert.fail('written') };
assert.deepEqual(F.loadFavourites(blocked), []); assert.equal(F.saveFavourites(list, blocked), false);
assert.equal(F.saveFavourites(list, null), false);

// picking one: like Paste sound, but the track keeps its volume and pan (and name and clips); the old song is the undo
const applied = F.applyFavourite(song, list[0], 1), w = applied.song.tracks[1];
assert.equal(applied.instrumentTaken, true);
assert.deepEqual([w.instrument, w.cutoff, w.effects.length, w.arp.on, w.patch.lfoAmt], [1, Math.fround(0.3), 1, true, 0.5]);
assert.deepEqual([w.volume, w.pan, w.name, w.clips.length], [Math.fround(0.9), 0.25, 'Keep', 1]);
assert.equal(song.tracks[1].instrument, 0);
assert.equal(F.applyFavourite(song, list[0], 7), null);

// the menu: rename, overwrite, delete; a list that changed meanwhile is left alone
const at = { k: 0, name: 'Fat kit' }, stale = { k: 0, name: 'Gone' };
assert.equal(F.renameFavourite(list, at, ' Slim ')[0].name, 'Slim');
assert.equal(F.renameFavourite(list, at, ' '), null);
const two = F.addFavourite(list, song, 1, 'Other').list;
assert.equal(F.renameFavourite(two, at, 'OTHER'), null);
assert.equal(F.renameFavourite(two, at, 'FAT KIT')[0].name, 'FAT KIT');
assert.equal(F.overwriteFavourite(list, at, song, 1)[0].sound.instrument, 0);
assert.equal(F.overwriteFavourite(list, at, song, -1), null);
assert.deepEqual(F.removeFavourite(list, at), []);
for (const fn of [F.removeFavourite(list, stale), F.renameFavourite(list, stale, 'x'), F.overwriteFavourite(list, stale, song, 1)]) assert.equal(fn, null);

// the instrument list: a type of their own, first, searchable
const items = [...F.favouriteItems(list), ...ITEMS];
assert.deepEqual([items[0].category, items[0].label, items[0].index], ['Favourites', 'Fat kit', F.FIRST_ID]);
assert.equal(search('fat', items)[0].index, F.FIRST_ID);
assert.equal(search('favorite', items).length, 1);
assert.equal(search('drum', items).some((it) => it.index === F.FIRST_ID), false);
assert.equal(M.setTrackInstrument(song, 0, F.FIRST_ID), null);   // (pointing at one lends nothing to the track)

console.log('favourites: all tests passed');

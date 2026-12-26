// Checks of web/app/timeline-geometry.mjs (layout and hit testing of the timeline).
import assert from 'node:assert/strict';
import { newSong, newTrack, newClip, newTakeLane } from './model.mjs';
import { View, RULER_H, COLL_H } from './app/timeline-geometry.mjs';

const song = newSong();
song.tracks.push(newTrack('B'));
song.tracks[0].clips.push(newClip(0, 4), { ...newClip(8, 4), lane: 1 });
song.tracks[1].clips.push(newClip(4, 8));
const v = new View(); v.song = song; v.width = 1000; v.height = 500;
// header controls
const at = (t, key) => v.headerRects(t).find((r) => r.key === key), mid = (r) => v.hitHeader(r.x + r.w / 2, r.y + r.h / 2);
for (const key of ['solo', 'mute', 'collapse', 'instrument', 'arp', 'arpMore', 'sound']) assert.equal(mid(at(1, key)).key, key);
assert.equal(at(0, 'laneFX').lane, 1); assert.equal(at(1, 'laneFX'), undefined);
assert.ok(!at(0, 'sound').off && !at(0, 'arp').off);
assert.ok(!at(0, 'env') && !at(0, 'fx') && !at(0, 'tone'), 'one Sound button instead of ENV, FX and Tone');
const vol = v.paramRects(0)[0];
assert.equal(v.hitParam(vol.x + 1, vol.y + 3).key, 'volume');
assert.equal(v.paramValue(vol, -50), 1); assert.equal(v.paramValue(vol, 5000), 0);   // upright: full at the top
assert.ok(vol.h > vol.w && vol.x + vol.w < v.headerW && v.headerRects(0).every((r) => r.x + r.w <= vol.x - 4), 'the fader stands right of every header button');
song.tracks[0].collapsed = true; assert.equal(v.paramRects(0).length, 0); song.tracks[0].collapsed = false;

assert.equal(v.laneCount(0), 2); assert.equal(v.laneCount(1), 1);
assert.equal(v.trackTop(0), RULER_H); assert.equal(v.trackTop(1), RULER_H + 128);
assert.equal(v.trackAt(RULER_H + 5), 0); assert.equal(v.trackAt(RULER_H + 130), 1); assert.equal(v.trackAt(5), -1);
assert.equal(v.trackAt(RULER_H + 128 + 64 + 5), -2);                       // the "+ Add track" row
assert.equal(v.laneAt(0, RULER_H + 70), 1);
// time <-> x
v.ppb = 40; v.viewStart = 2;
assert.equal(v.beatToX(2), v.headerW); assert.equal(v.xToBeat(v.beatToX(7.5)), 7.5);
v.zoomAt(2, 500); assert.ok(Math.abs(v.xToBeat(500) - (2 + (500 - v.headerW) / 40)) < 1e-9);
v.ppb = 40; v.viewStart = 0;
// hits
const hit = (beat, y) => v.hitClip(v.beatToX(beat), y);
assert.deepEqual(hit(2, RULER_H + 20), { t: 0, i: 0 });
assert.equal(hit(2, RULER_H + 20 + 64), null);                              // lane 1 is empty at beat 2
assert.deepEqual(hit(9, RULER_H + 20 + 64), { t: 0, i: 1 });
assert.deepEqual(hit(6, RULER_H + 128 + 10), { t: 1, i: 0 });
assert.equal(hit(2, 10), null);
assert.equal(v.hitClip(10, RULER_H + 10), null);                            // header
// edges
assert.equal(v.edgeOf(0, 0, v.beatToX(4) - 2), 'r'); assert.equal(v.edgeOf(0, 0, v.beatToX(0) + 3), 'l'); assert.equal(v.edgeOf(0, 0, v.beatToX(2)), '');
// collapsed track: one row, all lanes on top of each other
song.tracks[0].collapsed = true;
assert.equal(v.blockH(0), COLL_H); assert.equal(v.trackTop(1), RULER_H + COLL_H);
assert.deepEqual(hit(9, RULER_H + 10), { t: 0, i: 1 });
song.tracks[0].collapsed = false;
// scrolling
v.height = 150; assert.ok(v.maxScrollY() > 0); v.scrollY = 1e6; v.clampScroll(); assert.equal(v.scrollY, v.maxScrollY());
v.scrollY = 0;
// snapping
v.ppb = 40; assert.equal(v.snap(1.13), 1.25); assert.equal(v.snap(1.13, true), 0); assert.equal(v.snap(2.6, true), 4);
v.ppb = 3; assert.equal(v.snap(5.4), 4);
v.ppb = 100; assert.equal(v.snap(1.13), 1.125); v.ppb = 400; assert.equal(v.snapStep(), 1 / 32);
// marquee
v.ppb = 40; assert.deepEqual(v.clipsIn({ x0: v.beatToX(3), y0: RULER_H + 10, x1: v.beatToX(5), y1: RULER_H + 20 }), [[0, 0]]);
assert.equal(v.clipsIn({ x0: 0, y0: 0, x1: 2000, y1: 2000 }).length, 3);
// collapsed sections are squeezed to a fixed-width block
{
  const w = new View(); w.song = newSong(); w.ppb = 35; w.song.sections = [{ name: 'A', start: 4, end: 12, firstTrack: 0, lastTrack: 0, collapsed: true }];
  assert.equal(w.warp(4), 4); assert.equal(w.warp(12), 6); assert.equal(w.warp(16), 10); assert.equal(w.unwarp(10), 16); assert.equal(w.unwarp(5), 8);
  assert.equal(w.xToBeat(w.beatToX(20)), 20);
}
console.log('ALL GEOMETRY CHECKS PASSED');

// phone rail: narrow headers with mute and solo, and a chosen grid
{
  const { View, RAIL_W } = await import('./app/timeline-geometry.mjs');
  const M = await import('./model.mjs');
  const v = new View(); v.song = M.newSong(); v.setRail(true);
  const keys = v.headerRects(0).map((r) => r.key).join();
  if (v.headerW !== RAIL_W || keys !== 'mute,solo' || v.paramRects(0).length) { console.error('FAIL rail', keys); process.exit(1); }
  v.snapFixed = 'bar'; if (v.snap(5.4) !== 4) { console.error('FAIL snap bar'); process.exit(1); }
  v.snapFixed = 1; if (v.snap(5.4) !== 5) { console.error('FAIL snap beat'); process.exit(1); }
  console.log('rail ok');
}

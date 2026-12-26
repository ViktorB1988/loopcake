// Tests of the per-project view (web/app/views.mjs).  Run: node web/test_views.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import { Projects } from './app/projects.mjs';
import { captureView, applyView, Views } from './app/views.mjs';
import { RollView } from './app/roll-geometry.mjs';

const screen = () => ({ timeline: { ppb: 40, viewStart: 0, scrollY: 0 }, roll: new RollView(), steps: { cellW: 26, rowH: 22 } });
const memory = () => { const m = new Map(); return { getItem: (k) => m.get(k) ?? null, setItem: (k, v) => m.set(k, String(v)) }; };

// capture and apply
const a = screen();
Object.assign(a.timeline, { ppb: 90, viewStart: 12, scrollY: 50 });
a.roll.zoomAt(2, 200); Object.assign(a.steps, { cellW: 40, rowH: 30 });
const view = captureView({ ...a, armed: 2, trackPct: 150 });
assert.equal(view.rollPpb, 120);
const b = screen();
assert.deepEqual(applyView(view, b), { trackPct: 150, armed: 2 });
assert.deepEqual(captureView({ ...b, armed: 2, trackPct: 150 }), view);
// never looked at: zoom stays, the position is the start
assert.deepEqual(applyView(null, b), {});
assert.deepEqual([b.timeline.ppb, b.timeline.viewStart, b.timeline.scrollY, b.roll.userPpb, b.steps.cellW], [90, 0, 0, 120, 40]);
// a view saved before these existed, and damaged values
assert.deepEqual(applyView({ ppb: 80, viewStart: 4, scrollY: 0 }, b), { trackPct: undefined, armed: undefined });
assert.deepEqual([b.timeline.ppb, b.roll.userPpb, b.steps.rowH], [80, 120, 30]);
applyView({ ppb: 'x', rollPpb: null, cellW: 1e6, armed: -7 }, b);
assert.deepEqual([b.timeline.ppb, b.roll.userPpb, b.steps.cellW], [80, null, 90]);

// kept by cloud project, file and file name; a song without any is not kept
const storage = memory(), views = new Views(storage);
views.remember({ view });
assert.equal(storage.getItem('loopcake.views'), null);
views.remember({ view, fileId: 'f1' });
views.remember({ view: { ppb: 7 }, cloud: { id: 'c1' } });
views.remember({ view: { ppb: 9 }, fileName: 'x.dawproj' });
const again = new Views(storage);   // after a reload
assert.deepEqual(again.recall({ fileId: 'f1' }), view);
assert.deepEqual(again.recall({ fileId: 'f1', cloud: { id: 'c1' } }), { ppb: 7 });
assert.deepEqual(again.recall({ fileName: 'x.dawproj' }), { ppb: 9 });
assert.equal(again.recall({ fileId: 'other' }), null);

// an idle second window does not overwrite what another one kept
const idle = new Views(storage), tab = { view: { ppb: 1 }, fileId: 'f2' };
idle.seen(tab);
views.remember({ view: { ppb: 2 }, fileId: 'f2' });
idle.remember(tab);
assert.equal(idle.recall({ fileId: 'f2' }).ppb, 2);
// only the newest 200 are kept
for (let i = 0; i < 210; ++i) views.remember({ view: { ppb: i }, fileId: 'n' + i });
assert.equal(Object.keys(views.all()).length, 200);
assert.equal(views.recall({ fileId: 'n209' }).ppb, 209); assert.equal(views.recall({ fileId: 'f1' }), null);
// blocked storage
const blocked = new Views({ getItem() { throw new Error(); }, setItem() { throw new Error(); } });
blocked.remember({ view, fileId: 'f' }); assert.equal(blocked.recall({ fileId: 'f' }), null);

// the tabs keep view and file name over a restart; the view is not part of the project
const p = new Projects(M.newSong(), 'A');
p.current.view = view; p.current.fileName = 'a.dawproj';
const back = Projects.restore(p.serialize());
assert.deepEqual(back.current.view, view); assert.equal(back.current.fileName, 'a.dawproj');
assert.equal('view' in JSON.parse(M.serializeProject(back.current.history.current)), false);
assert.equal(back.current.history.dirty, false);
console.log('views ok');

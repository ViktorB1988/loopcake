// Tests of the cloud auto-save (web/app/auto-save.mjs) with a made-up clock and cloud.  Run: node web/test_autosave.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import { Projects } from './app/projects.mjs';
import { CloudAutoSave, IDLE, SPACING } from './app/auto-save.mjs';

const song = (bpm) => { const s = M.newSong(); s.bpm = bpm; return s; };
let time = 0, on = true, busy = false, fail = 0, user = 'ann', during = null, queue = Promise.resolve();
const sent = [], said = [];
const p = new Projects(song(100), 'A');
p.current.cloud = { id: 'x', rev: 1, user: 'ann' };
const api = {
  get user() { return user; },
  async replace(name, data, link) {
    sent.push({ name, data, rev: link.rev });
    during?.();
    if (fail) throw Object.assign(new Error('no'), { status: fail });
    return { ...link, rev: link.rev + 1 };
  },
};
const auto = new CloudAutoSave(api, {
  enabled: () => on, busy: () => busy, current: () => p.current, isOpen: (t) => p.tabs.includes(t),
  queue: (job) => (queue = queue.then(job)), data: (t, s) => s.bpm,
  uploaded: (t, link, s) => { t.cloud = link; t.cloudSong = s; }, status: (text) => said.push(text),
}, () => time);
const edit = (bpm, tab = p.current) => tab.history.commit(song(bpm));
const later = async (ms) => { await auto.tick(); time += ms; await auto.tick(); };

await later(SPACING);
assert.equal(sent.length, 0, 'nothing edited');
edit(101);
await later(IDLE - 1);
assert.equal(sent.length, 0, 'not idle yet');
on = false; await later(IDLE); on = true;
busy = true; await later(IDLE); busy = false;
assert.equal(sent.length, 0, 'off or busy');
await auto.tick();
assert.deepEqual(sent, [{ name: 'A', data: 101, rev: 1 }]);
assert.equal(p.current.cloud.rev, 2);

edit(102); await later(SPACING - 1);
assert.equal(sent.length, 1, 'at most every 5 minutes');
during = () => edit(103);   // edited while it uploads
time += 1; await auto.tick(); during = null;
assert.equal(sent.length, 2);
assert.equal(p.current.cloudSong.bpm, 102); assert.notEqual(p.current.history.current, p.current.cloudSong);

// Another error: again after 5 minutes.
fail = 500; await later(SPACING); assert.equal(sent.length, 3);
await later(SPACING - 1); assert.equal(sent.length, 3);
fail = 0; time += 1; await auto.tick(); assert.equal(sent.length, 4);

// What needs a person stops it until a manual save.
for (const status of [401, 412, 404]) {
  edit(status); fail = status; await later(SPACING);
  const n = sent.length; fail = 0; await later(SPACING);
  assert.equal(sent.length, n, 'stopped after ' + status);
  auto.saved(p.current, 'x', p.current.history.current);
}
user = null; edit(110); const n = sent.length;
await later(SPACING); assert.equal(sent.length, n, 'signed out'); assert.match(said.at(-1), /sign in/);
user = 'ann'; await later(SPACING); assert.equal(sent.length, n);
auto.saved(p.current, 'x', p.current.history.current);

// A manual save that goes first: nothing left to do. A tab closed while waiting: not sent. Switched: still its own song.
edit(120); time += SPACING; await auto.tick(); time += IDLE;
queue = queue.then(() => auto.saved(p.current, 'x', p.current.history.current));
await auto.tick(); assert.equal(sent.length, n, 'manual save first');
edit(121); time += SPACING; await auto.tick(); time += IDLE;
const tab = p.current;
let run = auto.tick(); p.add(song(90), 'B'); await run;
assert.equal(sent.at(-1).data, 121); assert.equal(tab.cloudSong.bpm, 121);
p.select(0); edit(122); time += SPACING; await auto.tick(); time += IDLE;
const count = sent.length;
run = auto.tick(); p.close(0); await run;
assert.equal(sent.length, count, 'closed');
// An earlier version is not saved over the latest one until saved by hand; a pause is the tab's own.
const count2 = sent.length;
p.current.cloud = { id: 'x', rev: 5, user: 'ann', old: true };
edit(130); await later(SPACING);
assert.equal(sent.length, count2, 'earlier version');
const { old, ...current } = p.current.cloud; p.current.cloud = current;
await later(SPACING); assert.equal(sent.length, count2 + 1);
const first = p.current;
edit(131); fail = 412; await later(SPACING); fail = 0;
p.add(song(90), 'Same project'); p.current.cloud = { ...first.cloud };
edit(132); await later(SPACING);
assert.equal(sent.at(-1).data, 132, 'another tab of the same project is not paused');
console.log('auto-save ok');

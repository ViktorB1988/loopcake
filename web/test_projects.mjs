// Tests of the project tabs and their autosaved form (web/app/projects.mjs).  Run: node web/test_projects.mjs
import assert from 'node:assert/strict';
import * as M from './model.mjs';
import { Projects } from './app/projects.mjs';

const song = (bpm) => { const s = M.newSong(); s.bpm = bpm; return s; };
const p = new Projects(song(100), 'A');
p.add(song(110), 'B'); p.add(song(120), 'C');
assert.equal(p.active, 2);
assert.equal(p.select(1), true); assert.equal(p.current.name, 'B');
assert.equal(p.move(1, 0), true); assert.equal(p.current.name, 'B'); assert.equal(p.active, 0);
assert.equal(p.rename(0, '  '), false); assert.equal(p.rename(0, 'Bee'), true);
p.current.view = { ppb: 80 };

const back = Projects.restore(p.serialize());
assert.deepEqual(back.tabs.map((t) => t.name), ['Bee', 'A', 'C']);
assert.equal(back.active, 0); assert.equal(back.current.history.current.bpm, 110); assert.equal(back.current.view.ppb, 80);
assert.equal(Projects.restore('not json'), null);
assert.equal(Projects.restore('{"tabs":[]}'), null);
assert.equal(Projects.restore('{"tabs":[{"name":"x"}]}'), null);

assert.equal(p.close(0), true); assert.equal(p.current.name, 'A');
p.select(1); p.close(0); assert.equal(p.current.name, 'C'); assert.equal(p.active, 0);
p.close(0); assert.equal(p.tabs.length, 1); assert.equal(p.current.name, 'Untitled');
console.log('projects ok');

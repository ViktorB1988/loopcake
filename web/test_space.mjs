// Space = play / stop from anywhere (space-bar.mjs). Run: node web/test_space.mjs
import assert from 'node:assert';
import { spaceBar, takesSpace } from './app/space-bar.mjs';

const key = (target, more = {}) => ({ key: ' ', target, prevented: false, stopped: false,
  preventDefault() { this.prevented = true; }, stopImmediatePropagation() { this.stopped = true; }, ...more });
const input = (type, value = '') => ({ tagName: 'INPUT', type, value });

// buttons, sliders, lists, checkboxes and panels don't keep it; neither do empty text fields
for (const el of [{ tagName: 'BODY' }, { tagName: 'BUTTON' }, { tagName: 'CANVAS' }, { tagName: 'SELECT' }, { tagName: 'DIV' },
  input('range', '0.5'), input('checkbox', 'on'), input('number', '120'), input('search'), input('text'), input('password')])
  assert.ok(takesSpace(key(el)), el.tagName + ' ' + el.type);
// what is being typed into keeps it
for (const el of [input('search', 'warm'), input('text', 'My'), input('password', 'correct horse'), input('email', 'a'), { tagName: 'TEXTAREA', value: 'x' }])
  assert.ok(!takesSpace(key(el)), el.type);
for (const more of [{ ctrlKey: true }, { shiftKey: true }, { altKey: true }, { metaKey: true }, { key: 'a' }])
  assert.ok(!takesSpace(key({ tagName: 'BODY' }, more)));

const listeners = {};
let presses = 0;
spaceBar({ addEventListener: (type, fn, capture) => { assert.equal(capture, true); listeners[type] = fn; } }, () => ++presses);
const down = key({ tagName: 'BUTTON' });
listeners.keydown(down);
assert.deepEqual([presses, down.prevented, down.stopped], [1, true, true]);
const held = key({ tagName: 'BUTTON' }, { repeat: true });   // held down: swallowed, no second toggle
listeners.keydown(held);
assert.deepEqual([presses, held.prevented], [1, true]);
const up = key({ tagName: 'BUTTON' });
listeners.keyup(up);
assert.ok(up.prevented);
const typed = key(input('text', 'a'));
listeners.keydown(typed); listeners.keyup(typed);
assert.deepEqual([presses, typed.prevented, typed.stopped], [1, false, false]);
console.log('space bar: all tests passed');

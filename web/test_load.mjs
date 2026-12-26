// The audio load meter: the worklet's measuring (run in Node with a fake Date.now) and the status line text.
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';
import { loadText } from './app/load-meter.mjs';

const dir = path.dirname(fileURLToPath(import.meta.url));
let failures = 0;
const check = (ok, msg) => { if (!ok) { failures++; console.log('  FAIL', msg); } };

const sandbox = { sampleRate: 48000, AudioWorkletProcessor: class {}, registerProcessor: () => {} };
vm.createContext(sandbox);
vm.runInContext(fs.readFileSync(path.join(dir, 'host/worklet.js'), 'utf8') + '\nthis.LoadMeter = LoadMeter;', sandbox);

// Renders `seconds` of 128-frame blocks as a device with 10 ms callbacks does (back to back, then idle), each block taking
// `cost(t)` ms; the clock ticks every `tick` ms. Returns what the meter reports.
function measure(cost, { seconds = 5, tick = 1 } = {}) {
  const meter = new sandbox.LoadMeter(48000), block = (128 / 48000) * 1000, reports = [];
  let now = 1234.567, done = 0, seed = 1;
  const clock = () => Math.floor(now / tick) * tick;
  for (let call = 1; done * block < seconds * 1000; ++call) {
    seed = (seed * 48271) % 2147483647;
    now = Math.max(now, 1234.567 + call * 10.0013 + (seed / 2147483647) * 0.6);   // wake-up jitter
    for (; done * block < call * 10; ++done) {
      const start = clock();
      now += cost(done * block);
      const load = meter.add(start, clock(), 128);
      if (load !== undefined) reports.push(load);
    }
  }
  return reports;
}

const block = 128 / 48;
for (const percent of [0, 5, 30, 75, 95]) {
  const r = measure(() => (block * percent) / 100);
  check(r.length === 4 || r.length === 5, `one report a second (${r.length})`);
  check(r.every((x) => Math.abs(x - percent) <= 4), `${percent} % load is reported as ${r.join(', ')}`);
}
// The highest quarter second counts, not the mean of the second.
const spike = measure((t) => block * (t >= 1000 && t < 1300 ? 0.8 : 0.1));
check(Math.abs(spike[0] - 10) <= 4 && spike[1] > 70 && Math.abs(spike[2] - 10) <= 4, `a short spike shows: ${spike.join(', ')}`);
// Coarse clocks (privacy settings): nothing rather than a number.
for (const tick of [16.667, 100]) check(measure(() => block * 0.3, { tick }).every((x) => x === null), `a ${tick} ms clock gives no number`);
// A clock that is set back in the middle does not make a wild number.
const meter = new sandbox.LoadMeter(48000);
let t = 1e6, seen = [];
for (let b = 0; b < 800; ++b) {
  if (b === 100) t -= 5000;
  const load = meter.add(t, b === 200 ? t - 40 : t + 1, 128);
  t += 3;
  if (load !== undefined) seen.push(load);
}
check(seen.length && seen.every((x) => x >= 0 && x <= 50), `clock changes are left out: ${seen.join(', ')}`);

check(loadText(12).text === 'Audio CPU 12 %' && loadText(12).level === '', 'plain text');
check(loadText(69).level === '' && loadText(70).level === 'high' && loadText(89).level === 'high' && loadText(90).level === 'over', 'colour steps');
check(loadText(5, 1).text === 'Audio CPU 5 %   1 dropout' && loadText(5, 3).text === 'Audio CPU 5 %   3 dropouts', 'dropouts');
check(loadText(null).text === '' && loadText(null, 2).text === '2 dropouts' && loadText(null).level === '', 'unknown load shows no number');

console.log(failures ? `${failures} failures` : 'load meter: all checks passed');
process.exit(failures ? 1 : 0);

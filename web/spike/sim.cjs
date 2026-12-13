// Runs worklet.js in Node with fake AudioWorklet globals to check it end to end.
const fs = require('fs');
let Proc;
global.AudioWorkletProcessor = class { constructor() { this.port = { postMessage: (m) => { if (m.type !== 'status') console.log('msg', m); else last = m; }, onmessage: null }; } };
global.registerProcessor = (n, c) => { Proc = c; };
global.sampleRate = 48000; global.currentTime = 0;
let last;
eval(fs.readFileSync(__dirname + '/worklet.js', 'utf8'));
const wmod = new WebAssembly.Module(fs.readFileSync(__dirname + '/engine.wasm'));
const p = new Proc({ processorOptions: { module: wmod } });
const out = [new Float32Array(128), new Float32Array(128)];
let peak = 0;
const run = (blocks) => { for (let b = 0; b < blocks; ++b) { currentTime += 128 / 48000; p.process([], [out]); for (const x of out[0]) peak = Math.max(peak, Math.abs(x)); } };
p.port.onmessage({ data: { type: 'note', on: true, note: 60, velocity: 100 } });
run(200); console.log('after live note: peak', peak.toFixed(3));
peak = 0;
p.port.onmessage({ data: { type: 'demo' } }); p.port.onmessage({ data: { type: 'play', on: true } });
run(2000); console.log('after demo: peak', peak.toFixed(3), 'status', last);

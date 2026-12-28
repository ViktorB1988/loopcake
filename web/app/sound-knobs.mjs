// The sliders of the Sound view (the knobs of Source/SoundPanel.h): their boxes, ranges and value texts, the envelope curve and
// what "has a sound of its own". Slider values are 0..1. No DOM: tested by web/test_sound.mjs.
import * as M from '../model.mjs';
import { dbText } from './mixer.mjs';
import * as E from './env-model.mjs';

const f = Math.fround;
const clamp = (v) => Math.min(1, Math.max(0, v));

export const timeToKnob = (s) => clamp(Math.log(Math.max(0.001, s) / 0.001) / Math.log(8000));
export const knobToTime = (v) => 0.001 * 8000 ** v;
export const envOf = (tr) => (tr.env.custom ? tr.env : E.defaultEnv(tr.instrument, tr.resonance));
export const isPlugin = (tr) => tr.instrument === M.INSTRUMENT_VST;
export const builtIn = (tr) => !isPlugin(tr);
export const pitched = (tr) => builtIn(tr) && M.INSTRUMENTS[tr.instrument] !== 'drums';
export const enveloped = (tr) => E.hasEnvelope(tr.instrument);
// A plucked string keeps the pitch it was struck with: no glide or pitch LFO.
export const bends = (tr) => pitched(tr) && !['pluck', 'harp', 'pluck bass'].includes(M.INSTRUMENTS[tr.instrument]);

// Changes the envelope of a track (in place), starting from what is heard now.
export function setEnv(tr, changes) {
  const now = envOf(tr), env = { custom: true };
  for (const k of ['attack', 'decay', 'sustain', 'release']) env[k] = f(changes[k] ?? now[k]);
  tr.env = env;
}

const percent = (v) => Math.round(v * 100) + ' %';
const signed = (n, unit) => (n > 0 ? '+' : '') + n + unit;
const envKnob = (name, key, time) => ({
  id: 'env.' + key, name, works: enveloped,
  get: (tr) => (time ? timeToKnob(envOf(tr)[key]) : envOf(tr)[key]),
  standard: (tr) => { const v = E.defaultEnv(tr.instrument, tr.resonance)[key]; return time ? timeToKnob(v) : v; },
  set: (tr, v) => setEnv(tr, { [key]: time ? knobToTime(v) : v }),
  text: time ? (v) => E.timeText(knobToTime(v)) : percent,
});
const toneKnob = (name, key) => ({ id: key, name, works: builtIn, get: (tr) => tr[key], standard: () => M.newTrack()[key], set: (tr, v) => { tr[key] = f(v); }, text: percent });
const patchKnob = (name, key, text = percent, centred = false, works = pitched) => ({
  id: 'patch.' + key, name, works, get: (tr) => tr.patch[key], standard: () => M.newPatch()[key], set: (tr, v) => { tr.patch[key] = f(v); }, text, centred,
});

// ---- the settings only some instruments have (engine/InstrumentExtras.h): [name, standard, Hz of a value (for a frequency or speed)].
// At its standard value the instrument sounds as designed.
const noiseHz = (v) => 60 * 250 ** v;   // 60 Hz .. 15 kHz
const gustHz = (v) => 0.17 * 8 ** (2 * v - 1);
const waveHz = (v) => 0.12 * 6 ** (2 * v - 1);
const pulseHz = (v) => 0.5 * 24 ** v;
const wobbleHz = (v) => 2.5 * 4 ** (2 * v - 1);
const NOISE = [['Freq', 0.5, noiseHz], ['Focus', 0], ['Random', 0], ['Grain', 0], ['Smooth', 0.5]];
const EXTRAS = {
  'white noise': NOISE, 'pink noise': NOISE, 'brown noise': NOISE,
  wind: [['Speed', 0.5, gustHz], ['Gusts', 0.5], ['Whistle', 0.5], ['Random', 0]],
  waves: [['Speed', 0.5, waveHz], ['Depth', 0.85]],
  steam: [['Speed', 0.3, pulseHz], ['Pulse', 0], ['Random', 0], ['Grain', 0]],
  crackle: [['Density', 0.5], ['Length', 0.5]],
  'wobble bass': [['Speed', 0.5, wobbleHz], ['Depth', 1]],
};
export const MAX_EXTRAS = 5;
export const extrasOf = (tr) => (tr && EXTRAS[M.INSTRUMENTS[tr.instrument]]) || [];
// The value a track plays setting k of its instrument with (its own one, else the standard).
export function extraValue(tr, k) {
  const spec = extrasOf(tr)[k];
  if (!spec) return 0;
  const own = tr.patch.extraFor === tr.instrument ? tr.patch['extra' + k] : -1;
  return own >= 0 ? own : f(spec[1]);
}
export function setExtra(tr, k, v) {
  if (tr.patch.extraFor !== tr.instrument) {   // those of another instrument mean something else
    for (let i = 0; i < MAX_EXTRAS; ++i) tr.patch['extra' + i] = -1;
    tr.patch.extraFor = tr.instrument;
  }
  tr.patch['extra' + k] = f(v);
}
const hzText = (hz) => (hz >= 1000 ? (hz / 1000).toFixed(1) + ' kHz' : hz.toFixed(hz < 10 ? 2 : 0) + ' Hz');
const extraKnob = (k) => ({
  id: 'extra.' + k, extra: k, works: (tr) => builtIn(tr) && k < extrasOf(tr).length, get: (tr) => extraValue(tr, k),
  standard: (tr) => f(extrasOf(tr)[k]?.[1] ?? 0), set: (tr, v) => setExtra(tr, k, v),
  text: (v, tr) => { const hz = extrasOf(tr)[k]?.[2]; return hz ? hzText(hz(v)) : percent(v); },
});
const instrumentName = (tr) => { const n = M.INSTRUMENTS[tr.instrument] ?? ''; return n.charAt(0).toUpperCase() + n.slice(1); };

// Two rows of boxes; `graphic` is drawn beside the sliders.
export const GROUPS = [
  { title: 'Amp envelope', row: 0, graphic: 'curve', knobs: [envKnob('Attack', 'attack', true), envKnob('Decay', 'decay', true), envKnob('Sustain', 'sustain', false), envKnob('Release', 'release', true)] },
  { title: 'Filter', row: 0, graphic: 'pad', knobs: [toneKnob('Cutoff', 'cutoff'), toneKnob('Resonance', 'resonance'), patchKnob('Glide', 'glide', percent, false, bends)] },
  { title: 'Pitch LFO', row: 0, knobs: [patchKnob('Delay', 'lfoDelay', percent, false, bends), patchKnob('Freq', 'lfoFreq', percent, false, bends), patchKnob('Amount', 'lfoAmt', percent, false, bends)] },
  { title: 'Oscillator 2', row: 1, knobs: [patchKnob('Level', 'osc2Level'),
    patchKnob('Pitch', 'osc2Pitch', (v) => signed(Math.round((v - 0.5) * 48), ' st'), true),
    patchKnob('Fine', 'osc2Detune', (v) => signed(Math.round((v - 0.5) * 100), ' cents'), true)] },
  { title: 'Unison', row: 1, knobs: [patchKnob('Detune', 'detune'), patchKnob('Spread', 'spread')] },
  // the instrument's own settings: titled with its name, shown only if it has any
  { title: 'Special', row: 1, special: true, knobs: Array.from({ length: MAX_EXTRAS }, (_, k) => extraKnob(k)) },
  { title: 'Output', row: 1, knobs: [{ id: 'volume', name: 'Volume', works: () => true, get: (tr) => M.gainToFader(tr.volume), standard: () => M.gainToFader(M.newTrack().volume), set: (tr, v) => { tr.volume = f(M.faderToGain(v)); }, text: (v) => dbText(M.faderToGain(v)) }] },
];

// What has nothing to work on is left out: the envelope of an instrument without one; on drums everything about a pitch.
export const groupShown = (group, tr) => {
  if (group.special) return !!extrasOf(tr).length;
  if (!tr) return true;
  if (group.graphic === 'curve') return enveloped(tr);
  return M.INSTRUMENTS[tr.instrument] !== 'drums' || !['Pitch LFO', 'Oscillator 2', 'Unison'].includes(group.title);
};
export const knobShown = (knob, tr) => !(tr && knob.id === 'patch.glide' && M.INSTRUMENTS[tr.instrument] === 'drums');

// Outside the synth, cutoff and resonance are the instrument's tone and decay.
export const groupTitle = (group, tr) => (group.special && tr ? instrumentName(tr) : group.title === 'Filter' && tr && M.INSTRUMENTS[tr.instrument] !== 'synth' ? 'Tone' : group.title);
// A setting that does nothing as it stands (drawn paler, so that what shapes the sound shows at a glance).
export const idle = (group, knob, tr) => {
  if (group.title === 'Oscillator 2') return tr.patch.osc2Level < 0.005;
  if (group.title !== 'Unison' && knob.name !== 'Glide' && !(group.title === 'Pitch LFO' && knob.name !== 'Freq')) return false;
  return knob.get(tr) < 0.005;
};
export const knobName = (knob, tr) => {
  if (knob.extra !== undefined) return extrasOf(tr)[knob.extra]?.[0] ?? '';
  if (!tr || M.INSTRUMENTS[tr.instrument] === 'synth') return knob.name;
  return knob.id === 'cutoff' ? 'Tone' : knob.id === 'resonance' ? 'Decay' : knob.name;
};

// The "Sound" button of a track header is lit when the track has a sound of its own.
export function hasOwnSound(tr) {
  const none = M.newPatch(), p = tr.patch;
  return tr.env.custom || tr.effects.length > 0 || p.detune !== none.detune || p.glide !== none.glide || p.lfoAmt !== none.lfoAmt || p.osc2Level !== none.osc2Level;
}

// ---- the envelope as a curve in a w x h box, with a point to drag for each of its values ----
const HOLD = 0.5;
export const curveUnit = (w) => w / (3 * 1.06 + HOLD);   // fixed, so a point stays under the mouse
// The ends of attack, decay, the held part and release.
export function curvePoints(env, w, h) {
  const u = curveUnit(w), level = h - h * clamp(env.sustain);
  const a = (0.06 + timeToKnob(env.attack)) * u, d = a + (0.06 + timeToKnob(env.decay)) * u, s = d + HOLD * u, r = s + (0.06 + timeToKnob(env.release)) * u;
  return [[a, 0], [d, level], [s, level], [r, h]];
}
// Point `k` (0..3) dragged by dx, dy from where the envelope was `start`: the changed values.
export function curveDrag(start, k, dx, dy, w, h) {
  const x = dx / curveUnit(w), moved = (s) => knobToTime(clamp(timeToKnob(s) + x)), out = {};
  if (k === 0) out.attack = moved(start.attack);
  if (k === 1) out.decay = moved(start.decay);
  if (k === 3) out.release = moved(start.release);
  if (k === 1 || k === 2) out.sustain = clamp(start.sustain - dy / h);
  return out;
}

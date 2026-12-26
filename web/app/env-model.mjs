// The envelope (ADSR): each instrument's own default (instrumentDefaultEnv of engine/ToneEngine.cpp) and the slider and
// curve scales of Source/EnvPanel.h. No DOM.
import * as M from '../model.mjs';

// [attack, decay, sustain, release]; d = the track's Decay knob (resonance).
const ENVS = {
  bass: (d) => [0.003, 0.12 + 0.5 * d, 0.55, 0.10], organ: () => [0.008, 0, 1, 0.07], pluck: () => [0.001, 0, 1, 0.12],
  strings: (d) => [0.30, 0.2, 0.85, 0.5 + 0.8 * d], bell: (d) => [0.001, 0.8 + 3 * d, 0, 0.4], lead: () => [0.01, 0.15, 0.7, 0.12],
  'sub bass': () => [0.005, 0.2, 0.85, 0.10], 'acid bass': (d) => [0.002, 0.15 + 0.4 * d, 0.5, 0.08], brass: () => [0.05, 0.1, 0.85, 0.15],
  'saw lead': () => [0.005, 0.1, 0.8, 0.15], 'chip lead': (d) => [0.002, 0.05 + 0.2 * d, 0.7, 0.05],
  'warm pad': (d) => [0.6, 0.3, 0.85, 0.8 + 1.2 * d], vibraphone: (d) => [0.001, 1.5 + 3 * d, 0, 0.5],
  marimba: (d) => [0.001, 0.3 + d, 0, 0.2], kalimba: (d) => [0.001, 0.4 + 1.2 * d, 0, 0.25], harp: () => [0.001, 0, 1, 0.2],
  flute: () => [0.08, 0.1, 0.9, 0.15], drone: (d) => [2, 0.5, 0.95, 3 + 3 * d], 'glass pad': (d) => [1.2, 0.5, 0.9, 2.5 + 3 * d],
  'choir pad': (d) => [1, 0.4, 0.9, 2 + 2.5 * d], shimmer: (d) => [1.5, 0.5, 0.9, 3 + 3 * d], 'dark pad': (d) => [1.8, 0.5, 0.9, 3 + 3 * d],
  'air pad': (d) => [1.6, 0.5, 0.85, 2.5 + 2.5 * d], 'bowed pad': (d) => [0.8, 0.3, 0.9, 1.5 + 2 * d], crystal: (d) => [0.6, 1.5, 0.6, 3 + 3 * d],
  'acid square': (d) => [0.002, 0.15 + 0.4 * d, 0.5, 0.08], 'acid lead': (d) => [0.003, 0.2 + 0.5 * d, 0.6, 0.10],
  squelch: (d) => [0.002, 0.12 + 0.3 * d, 0.35, 0.07], 'acid stab': (d) => [0.002, 0.10 + 0.25 * d, 0, 0.10],
  'rave stab': (d) => [0.003, 0.20 + 0.35 * d, 0, 0.15], 'acid pluck': (d) => [0.001, 0.12 + 0.3 * d, 0, 0.08],
  aurora: (d) => [2.2, 0.5, 0.9, 3.5 + 3 * d], 'tape pad': (d) => [0.5, 0.3, 0.85, 1 + 1.5 * d], cathedral: (d) => [0.9, 0.3, 0.95, 2 + 2 * d],
  frozen: (d) => [1.4, 0.5, 0.9, 3 + 3 * d], nebula: (d) => [1.8, 0.5, 0.85, 3 + 3 * d], 'music box': (d) => [0.001, 1 + 2 * d, 0, 0.4],
  'white noise': () => [0.01, 0.1, 1, 0.2], 'pink noise': () => [0.01, 0.1, 1, 0.2], 'brown noise': () => [0.05, 0.1, 1, 0.5],
  wind: (d) => [1, 0.3, 0.9, 1.5 + 1.5 * d], waves: (d) => [1.5, 0.4, 0.9, 2 + 2 * d], steam: (d) => [0.005, 0.25 + 0.8 * d, 0, 0.1],
  crackle: () => [0.01, 0.1, 1, 0.3], 'reese bass': () => [0.01, 0.2, 0.85, 0.15], 'fm bass': (d) => [0.002, 0.15 + 0.4 * d, 0.55, 0.10],
  'moog bass': (d) => [0.004, 0.2 + 0.4 * d, 0.65, 0.10], 'wobble bass': () => [0.005, 0.2, 0.9, 0.12],
  'rumble bass': (d) => [0.003, 0.3 + 0.8 * d, 0, 0.25], 'pluck bass': () => [0.001, 0, 1, 0.15], clarinet: () => [0.05, 0.1, 0.9, 0.12],
  oboe: () => [0.04, 0.1, 0.9, 0.12], bassoon: () => [0.06, 0.1, 0.9, 0.15], saxophone: () => [0.04, 0.1, 0.9, 0.12],
  trumpet: () => [0.03, 0.1, 0.85, 0.10], trombone: () => [0.07, 0.1, 0.85, 0.15], 'french horn': () => [0.12, 0.15, 0.85, 0.25],
  recorder: () => [0.05, 0.1, 0.9, 0.10], 'pan flute': () => [0.06, 0.1, 0.9, 0.15], xylophone: (d) => [0.001, 0.25 + 0.8 * d, 0, 0.10],
  'wood block': (d) => [0.001, 0.06 + 0.2 * d, 0, 0.03], 'temple block': (d) => [0.001, 0.18 + 0.5 * d, 0, 0.05],
  'log drum': (d) => [0.001, 0.4 + d, 0, 0.15], claves: (d) => [0.001, 0.05 + 0.15 * d, 0, 0.02],
  bloom: (d) => [0.7, 0.5, 0.9, 2 + 2.5 * d], 'neon brass': (d) => [0.22, 0.4, 0.85, 0.8 + 1.5 * d], 'sync lead': () => [0.005, 0.15, 0.8, 0.15],
  'chrome bass': (d) => [0.003, 0.2 + 0.4 * d, 0.7, 0.10], hologram: (d) => [0.002, 1.2 + 2 * d, 0.2, 1.2],
  'megacity drone': (d) => [1.5, 0.5, 0.95, 3 + 3 * d], 'air raid siren': (d) => [0.8, 0.3, 1, 1 + 2 * d], 'broken radio': () => [0.005, 0.1, 0.9, 0.1],
  'doom bell': (d) => [0.002, 4 + 4 * d, 0, 3], 'iron clang': (d) => [0.001, 0.35 + 0.7 * d, 0, 0.2], 'reactor hum': () => [0.6, 0.2, 1, 1],
  'analog brass': (d) => [0.04, 0.3, 0.8, 0.2 + 0.4 * d], 'brass stab': (d) => [0.008, 0.2 + 0.5 * d, 0, 0.15],
  braam: (d) => [0.12, 1, 0.8, 1 + 2 * d], 'soft brass': (d) => [0.18, 0.3, 0.85, 0.4 + 0.8 * d], 'laser brass': (d) => [0.02, 0.25, 0.8, 0.2 + 0.4 * d],
  theremin: (d) => [0.25, 0.2, 0.95, 0.5 + 0.8 * d], 'ghost choir': (d) => [1.5, 0.4, 0.9, 3 + 3 * d], 'haunted music box': (d) => [0.002, 1.5 + 2 * d, 0, 1.2],
  whispers: (d) => [0.4, 0.2, 0.9, 0.8 + 1.2 * d], 'glass harmonica': (d) => [0.7, 0.5, 0.8, 2 + 2 * d],
  'pa chime': (d) => [0.003, 2.2 + 2.5 * d, 0, 1.6],
};

// Drums, the piano and plugins have no envelope to edit.
export const hasEnvelope = (instrument) => !['drums', 'piano', 'vst'].includes(M.INSTRUMENTS[instrument]);
export function defaultEnv(instrument, decay) {
  const [attack, dec, sustain, release] = (ENVS[M.INSTRUMENTS[instrument]] ?? (() => [0.005, 0.25, 0.6, 0.25]))(decay);
  return { custom: false, attack, decay: dec, sustain, release };
}

export const RANGES = { attack: { min: 0.001, max: 5, mid: 0.2 }, decay: { min: 0.001, max: 5, mid: 0.3 }, sustain: { min: 0, max: 1, mid: 0.5 }, release: { min: 0.001, max: 8, mid: 0.4 } };
const skew = ({ min, max, mid }) => Math.log(0.5) / Math.log((mid - min) / (max - min));
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
export const toSlider = (key, v) => { const r = RANGES[key]; return clamp((v - r.min) / (r.max - r.min), 0, 1) ** skew(r); };
export const fromSlider = (key, p) => { const r = RANGES[key]; return r.min + (r.max - r.min) * clamp(p, 0, 1) ** (1 / skew(r)); };

// The curve: times on a log scale.
export const toFrac = (t, max) => clamp(Math.log(Math.max(0.002, t) / 0.002) / Math.log(max / 0.002), 0, 1);
export const fromFrac = (f, max) => 0.002 * (max / 0.002) ** clamp(f, 0, 1);
const PART = 0.28, HOLD = 0.16;
// Corner points of the curve in a w x h box: start, attack top, decay end, end of the held part, end of the release.
export function curve(env, w, h) {
  const a = toFrac(env.attack, 5) * PART * w, d = a + toFrac(env.decay, 5) * PART * w, s = d + HOLD * w;
  const y = h - env.sustain * h;
  return [[0, h], [a, 0], [d, y], [s, y], [s + toFrac(env.release, 8) * PART * w, h]];
}
// Dragging corner `k` (1 attack, 2 decay / sustain, 4 release) to x, y: the changed values.
export function drag(env, k, x, y, w, h) {
  const c = curve(env, w, h);
  if (k === 1) return { attack: Math.max(0.001, fromFrac(x / (PART * w), 5)) };
  if (k === 2) return { decay: Math.max(0.001, fromFrac((x - c[1][0]) / (PART * w), 5)), sustain: clamp(1 - y / h, 0, 1) };
  return { release: Math.max(0.001, fromFrac((x - c[3][0]) / (PART * w), 8)) };
}
export const timeText = (t) => (t < 1 ? Math.round(t * 1000) + ' ms' : t.toFixed(2) + ' s');

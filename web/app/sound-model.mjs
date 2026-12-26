// Effects and the own sound settings of a take lane or a clip (rules of Source/EffectInfo.h and the clip sound side panel).
// A target is { t } (the track's effects), { t, lane } or { t, clip }. No DOM: tested by web/test_sound.mjs.
import * as M from '../model.mjs';

const f = Math.fround;
export const EFFECT_INFO = [
  null,
  { name: 'Delay', params: ['Time', 'Feedback', 'Mix'], defaults: [0.5, 0.35, 0.3] },
  { name: 'Reverb', params: ['Size', 'Damping', 'Mix'], defaults: [0.5, 0.5, 0.25] },
  { name: 'Chorus', params: ['Rate', 'Depth', 'Mix'], defaults: [0.25, 0.4, 0.4] },
  { name: 'Distortion', params: ['Drive', 'Tone', 'Mix'], defaults: [0.3, 0.7, 0.6] },
  { name: 'Compressor', params: ['Threshold', 'Ratio', 'Makeup'], defaults: [0.5, 0.3, 0.2] },
];

export function paramText(type, index, v) {
  const pct = Math.round(v * 100) + '%';
  if (type === 1 && index === 0) return ['1/16', '1/8', '3/16', '1/4', '3/8', '1/2'][Math.min(5, Math.floor(v * 6))];
  if (type === 3 && index === 0) return (0.1 + v * 4).toFixed(1) + ' Hz';
  if (type === 5) return index === 0 ? Math.round(-40 + v * 40) + ' dB' : index === 1 ? (1 + v * 11).toFixed(1) + ':1' : '+' + (v * 12).toFixed(1) + ' dB';
  return pct;
}

export const newEffect = (type) => ({ type, bypass: false, p: EFFECT_INFO[type].defaults.map(f), vstId: '', vstName: '', vstState: '' });

export const exists = (song, at) => !!song.tracks[at.t] && (at.clip === undefined || !!song.tracks[at.t].clips[at.clip]);

// The block holding a target's own settings (null when it has none yet).
export function ownBlock(song, at) {
  const tr = song.tracks[at.t];
  if (at.clip !== undefined) return tr.clips[at.clip].over;
  return at.lane !== undefined ? tr.laneSet[at.lane] ?? null : null;
}

// What the target sounds like now: for each part (sound, pan, arp, fx) its own value, else the lane's (for a clip), else the track's.
export function inherited(song, at) {
  const tr = song.tracks[at.t];
  const lane = tr.laneSet[at.clip !== undefined ? tr.clips[at.clip].lane : at.lane];
  const own = ownBlock(song, at);
  const pick = (flag, get, fallback) => {
    if (own?.[flag]) return get(own);
    return at.clip !== undefined && lane?.[flag] ? get(lane) : fallback;
  };
  return {
    sound: pick('ownSound', (b) => ({ cutoff: b.cutoff, resonance: b.resonance, env: b.env }), { cutoff: tr.cutoff, resonance: tr.resonance, env: tr.env }),
    pan: pick('ownPan', (b) => b.pan, tr.pan),
    arp: pick('ownArp', (b) => b.arp, tr.arp),
    effects: pick('ownFx', (b) => b.effects, tr.effects.filter((e) => e.type !== M.EFFECT_VST)),
  };
}

// Runs fn(block, track) on a copy of the song, creating the lane's block when needed. Returns the new song.
export function changeBlock(song, at, fn) {
  const s = structuredClone(song), tr = s.tracks[at.t];
  let block = null;
  if (at.clip !== undefined) block = tr.clips[at.clip].over;
  else if (at.lane !== undefined) { while (tr.laneSet.length <= at.lane) tr.laneSet.push(M.newLane()); block = tr.laneSet[at.lane]; }
  fn(block, tr);
  return s;
}

const FLAGS = { sound: 'ownSound', pan: 'ownPan', arp: 'ownArp', fx: 'ownFx' };
// Switches "own settings" of one part on (starting from what is heard now) or off (following the lane / track again).
export function setOwn(song, at, part, on) {
  const now = inherited(song, at);
  return changeBlock(song, at, (b) => {
    b[FLAGS[part]] = on;
    if (!on) return;
    if (part === 'sound') { b.cutoff = now.sound.cutoff; b.resonance = now.sound.resonance; b.env = structuredClone(now.sound.env); }
    if (part === 'pan') b.pan = now.pan;
    if (part === 'arp') b.arp = structuredClone(now.arp);
    if (part === 'fx') b.effects = structuredClone(now.effects);
  });
}

// The effect list that is edited: the track's, or the target's own.
export const effectList = (block, tr) => (block ? block.effects : tr.effects);

// ---- a take lane in the Sound view: it edits a stand-in of the track that carries the values the lane plays
export function laneStandIn(tr, lane) {
  const ls = tr.laneSet[lane], out = { ...tr, patch: { ...tr.patch } };
  if (ls?.ownSound) Object.assign(out, { cutoff: ls.cutoff, resonance: ls.resonance, env: ls.env });
  out.env = { ...out.env };
  out.volume = ls?.volume ?? 1;
  out.effects = structuredClone(ls?.ownFx ? ls.effects : tr.effects.filter((e) => e.type !== M.EFFECT_VST));
  return out;
}

// Runs fn(stand-in); only what it changed becomes the lane's own (envelope and tone together, the effects, the volume).
// Returns the new song, or null when nothing changed.
export function editLane(song, t, lane, fn) {
  const now = laneStandIn(song.tracks[t], lane), next = laneStandIn(song.tracks[t], lane);
  fn(next);
  const differs = (a, b) => JSON.stringify(a) !== JSON.stringify(b);
  const sound = next.cutoff !== now.cutoff || next.resonance !== now.resonance || differs(next.env, now.env);
  const fx = differs(next.effects, now.effects), volume = next.volume !== now.volume;
  if (!sound && !fx && !volume) return null;
  return changeBlock(song, { t, lane }, (b) => {
    if (sound) Object.assign(b, { ownSound: true, cutoff: next.cutoff, resonance: next.resonance, env: structuredClone(next.env) });
    if (fx) Object.assign(b, { ownFx: true, effects: next.effects });
    b.volume = next.volume;
  });
}

// "Follow track": the lane gives up its own sound, effects and volume. Null when it has none.
export function followTrack(song, t, lane) {
  const ls = song.tracks[t].laneSet[lane];
  if (!ls || (!ls.ownSound && !ls.ownFx && ls.volume === 1)) return null;
  return changeBlock(song, { t, lane }, (b) => { Object.assign(b, { ownSound: false, ownFx: false, effects: [], volume: 1 }); });
}

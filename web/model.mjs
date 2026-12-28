// Song model, edits, undo and .dawproj load/save for the web app.
// Port of Source/Song.h, Source/SongEdit.h and Source/ProjectFile.cpp: the file format stays compatible both ways.
// All times are in beats. Floats that are C++ `float` there are rounded with Math.fround so values match bit for bit.
//
// A song is plain data (JSON-like), safe to structuredClone:
//   { bpm, master, timeSigNum, timeSigDen, keyLock, tracks: [ track ], markers: [ { beat, name } ],
//     sections: [ { name, start, end, firstTrack, lastTrack, collapsed } ] }
//   track = { name, instrument (index into INSTRUMENTS), vstId, vstName, vstState, cutoff, resonance, volume, pan, mute,
//             effects: [ { type (index into EFFECTS), bypass, p: [3], vstId, vstName, vstState } ],
//             clips: [ { start, length, loop (pattern length, 0 = no loop), lane, name, muted, arp, over (a lane block, see newLane),
//                        notes: [ { start, length, pitch, velocity, muted } ] } ],
//             volumeAuto: [ { beat, value } ], arp: { on, pattern, rate, octaves, gate }, collapsed, colour, autoSlot,
//             env: { custom, attack, decay, sustain, release }, envStash: [ { instrument, env } ],
//             laneSet: [ lane block ] (own sound / pan / ARP / effects per take lane, index = lane), laneAuto: [ [ { beat, value } ] ]
//             (a volume line per lane), minLanes (lanes added by hand), drumOrder ([] or a permutation of 0..15) }
//   lane block = { muted, volume, ownSound, cutoff, resonance, env, ownPan, pan, ownArp, arp, ownFx, effects }
// Edits take a song and return a NEW song (or null when nothing was done); the old one stays untouched (that is the undo).

export const INSTRUMENTS = ['synth', 'drums', 'piano', 'vst', 'bass', 'organ', 'pluck', 'strings', 'bell', 'lead',
  'sub bass', 'acid bass', 'brass', 'saw lead', 'chip lead', 'warm pad', 'vibraphone', 'marimba', 'kalimba', 'harp', 'flute',
  'drone', 'glass pad', 'choir pad', 'shimmer', 'dark pad', 'air pad', 'bowed pad', 'crystal',
  'acid square', 'acid lead', 'squelch', 'acid stab', 'rave stab', 'acid pluck',
  'aurora', 'tape pad', 'cathedral', 'frozen', 'nebula', 'music box',
  'white noise', 'pink noise', 'brown noise', 'wind', 'waves', 'steam', 'crackle',
  'reese bass', 'fm bass', 'moog bass', 'wobble bass', 'rumble bass', 'pluck bass',
  'clarinet', 'oboe', 'bassoon', 'saxophone', 'trumpet', 'trombone', 'french horn', 'recorder', 'pan flute',
  'xylophone', 'wood block', 'temple block', 'log drum', 'claves', 'bloom',
  'neon brass', 'sync lead', 'chrome bass', 'hologram', 'megacity drone', 'air raid siren', 'broken radio', 'doom bell', 'iron clang', 'reactor hum',
  'analog brass', 'brass stab', 'braam', 'soft brass', 'laser brass',
  'theremin', 'ghost choir', 'haunted music box', 'whispers', 'glass harmonica', 'pa chime'];   // = the Instrument enum order of engine/Song.h (the file stores the lower-case label)
export const INSTRUMENT_VST = 3;
export const EFFECTS = ['none', 'delay', 'reverb', 'chorus', 'distortion', 'compressor', 'plugin'];   // EffectType order; the file says "plugin" for a VST
export const EFFECT_VST = 6;
export const MAX_TRACKS = 16, MAX_EFFECTS = 8;
export const ARP_PATTERNS = 10, ARP_RATES = 11, MAX_LANES = 16, MAX_SECTIONS = 64;

const f = Math.fround;
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const num = (v, d) => (typeof v === 'number' && Number.isFinite(v) ? v : d);
const unit = (v, d) => f(clamp(num(v, d), 0, 1));
const str = (v) => (typeof v === 'string' ? v : v == null ? '' : String(v));

// ---- construction -----------------------------------------------------------------------------------------------

export const newEnv = () => ({ custom: false, attack: f(0.01), decay: f(0.2), sustain: f(0.7), release: f(0.3) });
// The extra sound controls of the built-in instruments (not the drum machine), all 0..1 (SoundPatch in engine/Song.h); the
// defaults leave the sound as it is. The order is the snapshot's.
export const newPatch = () => ({ detune: 0, spread: 0, glide: 0, lfoDelay: 0, lfoFreq: f(0.4), lfoAmt: 0, osc2Level: 0, osc2Pitch: 0.5, osc2Detune: 0.5, extraFor: -1, extra0: -1, extra1: -1, extra2: -1, extra3: -1, extra4: -1 });
const EXTRA_KEYS = ['extra0', 'extra1', 'extra2', 'extra3', 'extra4'];
export const PATCH_KEYS = Object.keys(newPatch()).filter((k) => !k.startsWith('extra'));   // the 0..1 controls every instrument has
export const newArp = () => ({ on: false, pattern: 0, rate: 2, octaves: 1, gate: f(0.6) });
// Sound settings of a take lane or of a single clip; whatever is not "own" follows the track (or the lane).
// Track and lane faders reach +12 dB (as in engine/Song.h). Along a fader: the gain itself up to 0 dB (at three quarters),
// decibels above it. The master stays 0..1.
export const MAX_VOLUME = Math.fround(3.9810717), UNITY_FADER = 0.75;
export function faderToGain(position) {
  const p = Math.min(1, Math.max(0, position));
  return p <= UNITY_FADER ? p / UNITY_FADER : Math.pow(10, (p - UNITY_FADER) / (1 - UNITY_FADER) * 12 / 20);
}
export function gainToFader(gain) {
  const g = Math.min(MAX_VOLUME, Math.max(0, gain));
  return g <= 1 ? g * UNITY_FADER : UNITY_FADER + 20 * Math.log10(g) / 12 * (1 - UNITY_FADER);
}
// A fader dragged close to 0 dB goes there (the timeline and the mixer).
export const snapUnity = (position) => (Math.abs(position - UNITY_FADER) < 0.015 ? UNITY_FADER : position);

export const newLane = () => ({ muted: false, volume: 1, ownSound: false, cutoff: f(0.65), resonance: f(0.1), env: newEnv(), ownPan: false, pan: 0,
  ownArp: false, arp: newArp(), ownFx: false, effects: [] });
export const laneAny = (l) => l.ownSound || l.ownPan || l.ownFx || l.ownArp;
export const clipOverrides = (c) => !!c.over && laneAny(c.over);
// (tone: drums only, this hit's own settings, see app/drum-kit.mjs packTone; 0: as its pad sounds)
export const newNote = (start, length, pitch = 60, velocity = f(0.8)) => ({ start, length, pitch, velocity, muted: false, tone: 0 });

// The equalizer of a track (Eq in engine/Song.h): a low shelf, two bells and a high shelf.
export const EQ_BANDS = 4, EQ_MAX_GAIN = 18, EQ_LOWEST = 20, EQ_HIGHEST = 20000;
export const newEq = () => ({ on: true, freq: [100, 500, 2000, 8000], gain: [0, 0, 0, 0] });
export const eqFlat = (eq) => eq.gain.every((g) => Math.abs(g) <= f(0.05));
// A copy of a clip for another place: without the transient `looped` mark of its notes (app/loop-follow.mjs).
export function copyClip(c) {
  const copy = structuredClone(c);
  for (const n of copy.notes) delete n.looped;
  return copy;
}
export const newClip = (start = 0, length = 4) => ({ start, length, loop: 0, lane: 0, name: '', muted: false, arp: false, over: newLane(), notes: [] });
// The clip of a track that the Notes view shows when only the track is chosen: the one under the position line, else the
// next one after it, else the last one (-1: the track has none).
export function defaultClip(clips, at) {
  let next = -1, last = -1;
  for (let i = 0; i < clips.length; ++i) {
    const c = clips[i];
    if (at >= c.start && at < c.start + c.length) return i;
    if (c.start >= at && (next < 0 || c.start < clips[next].start)) next = i;
    if (last < 0 || c.start > clips[last].start) last = i;
  }
  return next >= 0 ? next : last;
}
// A click into the empty note grid: a one-bar clip in the bar of the position `at`, with a note of length `step` where the
// click was (`beat` from the clip's start). Returns { song, clip } (its index), or null.
export function startClipWithNote(song, t, at, beat, step, pitch) {
  const tr = song.tracks[t], bar = barBeats(song);
  if (!tr || beat < 0 || beat >= bar) return null;
  const s = structuredClone(song), clips = s.tracks[t].clips;
  const c = newClip(freeClipStart(clips, Math.floor(at / bar) * bar, bar, -1, true, 0), bar);
  c.notes.push(newNote(Math.max(0, Math.floor((c.start + beat) / step + 1e-9) * step - c.start), step, Math.max(0, Math.min(127, pitch)), f(0.8)));
  clips.push(c);
  return { song: s, clip: clips.length - 1 };
}
export const newTrack = (name = 'Track 1') => ({
  name, instrument: 0, vstId: '', vstName: '', vstState: '', cutoff: f(0.65), resonance: f(0.1), volume: f(0.8), pan: 0, mute: false,
  effects: [], clips: [], volumeAuto: [], laneSet: [], laneAuto: [], arp: newArp(),
  collapsed: false, colour: -1, autoSlot: -1, minLanes: 1, drumOrder: [], env: newEnv(), envStash: [],
  patch: newPatch(), eq: newEq(),
});
export const MAX_MARKERS = 64;
export const newSong = () => ({ bpm: 120, master: 1, timeSigNum: 4, timeSigDen: 4, keyLock: 0, tracks: [newTrack()], markers: [], sections: [] });
export const barBeats = (song) => song.timeSigNum * 4 / song.timeSigDen;

// ---- clips and lanes (Song.h) -----------------------------------------------------------------------------------

const EPS = 1e-9;

// The start closest to `start` where a clip of this length fits between the other clips of the lane (ignoring clip `ignore`).
export function freeClipStart(clips, start, length, ignore, onlyAfter = false, lane = 0) {
  start = Math.max(0, start);
  const fits = (s) => {
    if (s < -EPS || (onlyAfter && s < start - EPS)) return false;
    for (let i = 0; i < clips.length; ++i)
      if (i !== ignore && clips[i].lane === lane && s < clips[i].start + clips[i].length - EPS && s + length > clips[i].start + EPS) return false;
    return true;
  };
  if (fits(start)) return start;
  let best = -1, bestDist = 1e18;
  const consider = (s) => { if (fits(s) && Math.abs(s - start) < bestDist) { best = s; bestDist = Math.abs(s - start); } };
  consider(0);
  for (let i = 0; i < clips.length; ++i) {
    if (i === ignore || clips[i].lane !== lane) continue;
    consider(clips[i].start + clips[i].length);
    consider(clips[i].start - length);
  }
  return best >= 0 ? best : start;
}

// Limits a new extent [start, end] of clip `index` so it does not run into its neighbours. Returns [start, end].
export function clampClipExtent(clips, index, start, end) {
  const c = clips[index];
  let prevEnd = 0, nextStart = 1e18;
  for (let i = 0; i < clips.length; ++i) {
    if (i === index || clips[i].lane !== c.lane) continue;
    const s = clips[i].start, e = s + clips[i].length;
    if (e <= c.start + EPS) prevEnd = Math.max(prevEnd, e);
    if (s >= c.start + c.length - EPS) nextStart = Math.min(nextStart, s);
  }
  return [Math.max(start, prevEnd), Math.min(end, nextStart)];
}

// The engine slot a clip plays through (Song.h): slots 0..15 are the take lanes, 16..31 clips with sound of their own.
const LANE_SLOTS = 16, MAX_SLOTS = 32;
// Are the notes of this clip played through an arpeggiator (the clip's own switch, its lane's settings or the track's)?
export function arpAffects(track, i) {
  const c = track?.clips[i];
  if (!c) return false;
  if (c.arp) return true;
  // (a clip beyond the last slot plays with its lane's settings)
  const own = clipOverrides(c) && track.clips.slice(0, i).filter(clipOverrides).length < MAX_SLOTS - LANE_SLOTS;
  const lane = track.laneSet[Math.min(c.lane, LANE_SLOTS - 1)];
  if (own && c.over.ownArp) return !!c.over.arp.on;
  return lane?.ownArp ? !!lane.arp.on : !!track.arp.on;
}

// A clip has no ARP switch of its own any more (its sound settings override the arpeggiator instead): one saved with it
// becomes an override where it would otherwise stop being arpeggiated (clipArpToOverride in engine/Song.h). In place.
export function clipArpToOverride(track) {
  for (const c of track.clips) {
    if (!c.arp) continue;
    c.arp = false;
    const lane = track.laneSet[Math.min(c.lane, LANE_SLOTS - 1)];
    const followed = lane?.ownArp ? lane.arp : track.arp;
    if (c.over.ownArp || followed.on) continue;
    c.over.ownArp = true;
    c.over.arp = { ...followed, on: true };
  }
}

// Calls fn(absoluteStart, length, note) for every note the clip plays, repeats of a looped clip included.
export function forEachClipNote(c, fn) {
  if (c.loop <= 0) {
    for (const n of c.notes) {
      if (n.start < -EPS || n.start >= c.length - EPS) continue;   // outside the clip: kept in the data, but silent
      fn(c.start + n.start, Math.min(n.length, c.length - n.start), n);
    }
    return;
  }
  const reps = Math.ceil(c.length / c.loop - EPS);
  for (let r = 0; r < reps; ++r)
    for (const n of c.notes) {
      const s = r * c.loop + n.start;
      if (s >= c.length - EPS) continue;
      fn(c.start + s, Math.min(n.length, c.length - s), n);
    }
}

// Turns a looped clip into a plain one (in place; the caller works on a clone).
export function bakeLoop(c) {
  if (c.loop <= 0) return;
  const baked = [];
  forEachClipNote(c, (abs, length, n) => baked.push({ ...n, start: abs - c.start, length }));
  c.notes = baked;
  c.loop = 0;
}

export const clipsOverlap = (a, b) => a.start < b.start + b.length - EPS && b.start < a.start + a.length - EPS;

// Keeps the lanes consistent: clips on one lane never overlap (a clip that would is moved to the next lane that is free, in place).
// Lanes without any clip stay (empty lanes the user can fill or delete).
export function tidyTakes(track) {
  const clips = track.clips;
  const order = clips.map((_, i) => i);
  order.sort((a, b) => (clips[a].lane !== clips[b].lane ? clips[a].lane - clips[b].lane : clips[a].start - clips[b].start) || a - b);   // stable
  const placed = [];
  for (const i of order) {
    let lane = Math.max(0, clips[i].lane);
    for (;; ++lane) {
      while (lane >= placed.length) placed.push([]);
      if (!placed[lane].some((j) => clipsOverlap(clips[i], clips[j]))) break;
    }
    placed[lane].push(i);
    clips[i].lane = lane;
  }
}

export const laneCountOf = (track) => track.clips.reduce((n, c) => Math.max(n, c.lane + 1), Math.max(1, track.minLanes || 1));

// The lane a new take goes to: the first lane without clips (e.g. one added by hand), else a new one below.
export function newTakeLane(track) {
  const n = laneCountOf(track);
  for (let l = 0; l < n; ++l) if (!track.clips.some((c) => c.lane === l)) return l;
  return n;
}

export function volumeAutoAt(points, beat) {
  if (!points.length) return 1;
  if (beat <= points[0].beat) return points[0].value;
  const last = points[points.length - 1];
  if (beat >= last.beat) return last.value;
  for (let i = 1; i < points.length; ++i)
    if (beat < points[i].beat) {
      const span = points[i].beat - points[i - 1].beat;
      const t = span > EPS ? (beat - points[i - 1].beat) / span : 1;
      return f(points[i - 1].value + t * (points[i].value - points[i - 1].value));
    }
  return last.value;
}

// ---- project file (ProjectFile.cpp) -----------------------------------------------------------------------------

const fileInstrumentName = (i) => INSTRUMENTS[i] ?? 'synth';
const isObj = (v) => v && typeof v === 'object' && !Array.isArray(v);
const toInt = (v, d = 0) => (typeof v === 'number' && Number.isFinite(v) ? Math.trunc(v) : v === true ? 1 : d);   // juce::var -> int
const LANE_FX = ['delay', 'reverb', 'chorus', 'distortion', 'compressor'];   // the effects a lane or clip may have of its own (no plugins)

const readEnvObj = (e) => ({ custom: true, attack: f(clamp(num(e.a, 0.01), 0.001, 8)), decay: f(clamp(num(e.d, 0.2), 0.001, 8)),
  sustain: f(clamp(num(e.s, 0.7), 0, 1)), release: f(clamp(num(e.r, 0.3), 0.001, 8)) });
const readArpObj = (a) => ({ on: !!a.on, pattern: clamp(toInt(a.pattern, 0), 0, ARP_PATTERNS - 1), rate: clamp(toInt(a.rate, 2), 0, ARP_RATES - 1),
  octaves: clamp(toInt(a.octaves, 1), 1, 3), gate: f(clamp(num(a.gate, 0.6), 0.1, 1)) });
const readLine = (arr) => (Array.isArray(arr) ? arr : []).filter((pv) => Array.isArray(pv) && pv.length >= 2)
  .map((pv) => ({ beat: num(pv[0], 0), value: f(clamp(num(pv[1], 1), 0, 1)) }));

// A lane's (or a clip's "sound") own settings: soundFromVar in ProjectFile.cpp.
function readLaneBlock(lv) {
  const ls = newLane();
  if (!isObj(lv)) return ls;
  ls.muted = !!lv.muted;
  if ('volume' in lv) ls.volume = f(clamp(num(lv.volume, 1), 0, MAX_VOLUME));
  if ('cutoff' in lv) {
    ls.ownSound = true;
    ls.cutoff = f(clamp(num(lv.cutoff, 0.65), 0, 1));
    ls.resonance = f(clamp(num(lv.resonance, 0.1), 0, 1));
    if ('a' in lv) ls.env = readEnvObj(lv);
  }
  if (isObj(lv.arp)) { ls.ownArp = true; ls.arp = readArpObj(lv.arp); }
  if ('pan' in lv) { ls.ownPan = true; ls.pan = f(clamp(num(lv.pan, 0), -1, 1)); }
  if (Array.isArray(lv.effects)) {
    ls.ownFx = true;
    for (const ev of lv.effects) {
      if (ls.effects.length >= MAX_EFFECTS) break;
      const type = EFFECTS.indexOf(str(ev?.type));
      if (type <= 0 || !LANE_FX.includes(EFFECTS[type])) continue;
      const slot = { type, bypass: !!ev.bypass, p: [f(0.5), f(0.5), f(0.5)], vstId: '', vstName: '', vstState: '' };
      if (Array.isArray(ev.p)) for (let k = 0; k < 3 && k < ev.p.length; ++k) slot.p[k] = f(clamp(num(ev.p[k], 0), 0, 1));
      ls.effects.push(slot);
    }
  }
  return ls;
}

const envObj = (e) => ({ a: e.attack, d: e.decay, s: e.sustain, r: e.release });
const arpObj = (a) => ({ on: a.on, pattern: a.pattern, rate: a.rate, octaves: a.octaves, gate: a.gate });
const fxObj = (e) => ({ type: EFFECTS[e.type], bypass: e.bypass, p: [...e.p] });
function laneBlockObject(ls, withMuted) {
  const o = {};
  if (withMuted && ls.muted) o.muted = true;
  if (withMuted && ls.volume !== 1) o.volume = ls.volume;
  if (ls.ownSound) { o.cutoff = ls.cutoff; o.resonance = ls.resonance; if (ls.env.custom) Object.assign(o, envObj(ls.env)); }
  if (ls.ownPan) o.pan = ls.pan;
  if (ls.ownArp) o.arp = arpObj(ls.arp);
  if (ls.ownFx) o.effects = ls.effects.map(fxObj);
  return o;
}

// Accepts the parsed JSON of a .dawproj; returns a song, or null when it is not a project.
export function parseProject(root) {
  if (!root || typeof root !== 'object' || Array.isArray(root) || !('tracks' in root)) return null;
  const song = newSong();
  song.bpm = num(root.bpm, 0) > 0 ? clamp(root.bpm, 40, 240) : 120;
  song.tracks = [];
  if (Array.isArray(root.timeSig) && root.timeSig.length === 2) {
    const n = toInt(root.timeSig[0]), d = toInt(root.timeSig[1]);
    if (n >= 1 && n <= 16 && [2, 4, 8, 16].includes(d)) { song.timeSigNum = n; song.timeSigDen = d; }
  }
  song.keyLock = 'keyLock' in root ? clamp(toInt(root.keyLock), -1, 23) : -1;   // files without a key: off
  if ('master' in root) song.master = f(clamp(num(root.master, 1), 0, 1));
  const legacyCutoff = unit(root.cutoff, 0.65), legacyRes = unit(root.resonance, 0.1);   // version 1: one filter for the whole song

  for (const tv of Array.isArray(root.tracks) ? root.tracks : []) {
    if (song.tracks.length >= MAX_TRACKS) break;
    const tr = newTrack(typeof tv?.name === 'string' ? tv.name : 'Track ' + (song.tracks.length + 1));
    const tvv = isObj(tv) ? tv : {};
    const iname = str(tvv.instrument ?? 'synth');
    const idx = INSTRUMENTS.indexOf(iname);
    tr.instrument = idx >= 0 ? idx : 0;
    tr.vstId = str(tvv.vstId); tr.vstName = str(tvv.vstName); tr.vstState = str(tvv.vstState);
    if (tr.instrument === INSTRUMENT_VST && !tr.vstId) tr.instrument = 0;
    tr.cutoff = 'cutoff' in tvv ? unit(tvv.cutoff, legacyCutoff) : legacyCutoff;
    tr.resonance = 'resonance' in tvv ? unit(tvv.resonance, legacyRes) : legacyRes;
    tr.volume = f(clamp(num(tvv.volume, 0.8), 0, MAX_VOLUME));
    tr.pan = 'pan' in tvv ? f(clamp(num(tvv.pan, 0), -1, 1)) : 0;
    tr.mute = !!tvv.mute;
    tr.collapsed = !!tvv.collapsed;
    if (Array.isArray(tvv.drumOrder) && tvv.drumOrder.length === 16) {
      const o = tvv.drumOrder.map((v) => toInt(v));
      const seen = new Set(o);
      if (seen.size === 16 && Math.min(...seen) === 0 && Math.max(...seen) === 15) tr.drumOrder = o;
    }
    tr.minLanes = clamp(toInt(tvv.lanes, 1), 1, 16);
    tr.colour = clamp(toInt(tvv.colour, -1), -1, 15);
    tr.autoSlot = clamp(toInt(tvv.autoSlot, -1), -1, 15);
    if (isObj(tvv.arp)) tr.arp = readArpObj(tvv.arp);
    if (isObj(tvv.patch)) {
      for (const k of PATCH_KEYS) tr.patch[k] = unit(tvv.patch[k], tr.patch[k]);
      for (const k of EXTRA_KEYS) if (typeof tvv.patch[k] === 'number') { tr.patch[k] = unit(tvv.patch[k], 0); tr.patch.extraFor = tr.instrument; }
    }
    if (isObj(tvv.env)) tr.env = readEnvObj(tvv.env);
    for (const ev of Array.isArray(tvv.envStash) ? tvv.envStash : []) {
      const k = INSTRUMENTS.indexOf(str(ev?.instrument));
      if (k >= 0) tr.envStash.push({ instrument: k, env: readEnvObj(ev) });
    }
    tr.volumeAuto = readLine(tvv.volumeAuto);
    if (Array.isArray(tvv.laneAuto))
      for (const lv of tvv.laneAuto) { tr.laneAuto.push(readLine(lv)); if (tr.laneAuto.length >= MAX_LANES) break; }
    if (Array.isArray(tvv.laneSet))
      for (const lv of tvv.laneSet) { const ls = readLaneBlock(lv); if (!tr.laneSet.length) ls.volume = 1; tr.laneSet.push(ls); if (tr.laneSet.length >= MAX_LANES) break; }
    for (const ev of Array.isArray(tvv.effects) ? tvv.effects : []) {
      if (tr.effects.length >= MAX_EFFECTS) break;
      const type = EFFECTS.indexOf(str(ev?.type));
      if (type <= 0) continue;   // unknown effect: skip it
      const slot = { type, bypass: !!ev.bypass, p: [f(0.5), f(0.5), f(0.5)], vstId: '', vstName: '', vstState: '' };
      if (type === EFFECT_VST) {
        slot.vstId = str(ev.vstId); slot.vstName = str(ev.vstName); slot.vstState = str(ev.vstState);
        if (!slot.vstId) continue;
      }
      if (Array.isArray(ev.p)) for (let k = 0; k < 3 && k < ev.p.length; ++k) slot.p[k] = f(clamp(num(ev.p[k], 0), 0, 1));
      tr.effects.push(slot);
    }
    for (const cv of Array.isArray(tvv.clips) ? tvv.clips : []) {
      const c = newClip(Math.max(0, num(cv?.start, 0)), Math.max(1, num(cv?.length, 4)));
      c.name = str(cv?.name);
      c.loop = Math.max(0, num(cv?.loop, 0));
      c.lane = clamp(toInt(cv?.lane, 0), 0, 64);
      c.muted = !!cv?.muted;
      c.arp = !!cv?.arp;
      if (isObj(cv?.sound)) { c.over = readLaneBlock(cv.sound); c.over.muted = false; }
      for (const nv of Array.isArray(cv?.notes) ? cv.notes : [])
        if (Array.isArray(nv) && nv.length >= 4) {
          const n = newNote(Math.max(0, num(nv[0], 0)), Math.max(0.0625, num(nv[1], 0)), clamp(Math.trunc(num(nv[2], 0)), 0, 127), f(clamp(num(nv[3], 0), 0, 1)));
          n.muted = nv.length >= 5 && toInt(nv[4]) !== 0;
          n.tone = nv.length >= 6 ? Math.max(0, Math.floor(num(nv[5], 0))) : 0;
          c.notes.push(n);
        }
      tr.clips.push(c);
    }
    tidyTakes(tr);   // lanes are recomputed from the overlaps
    clipArpToOverride(tr);
    if (isObj(tvv.eq)) {
      tr.eq.on = tvv.eq.on === undefined ? true : !!tvv.eq.on;
      for (let k = 0; k < EQ_BANDS; ++k) {
        if (Array.isArray(tvv.eq.freq) && k < tvv.eq.freq.length) tr.eq.freq[k] = f(clamp(num(tvv.eq.freq[k], tr.eq.freq[k]), EQ_LOWEST, EQ_HIGHEST));
        if (Array.isArray(tvv.eq.gain) && k < tvv.eq.gain.length) tr.eq.gain[k] = f(clamp(num(tvv.eq.gain[k], 0), -EQ_MAX_GAIN, EQ_MAX_GAIN));
      }
    }
    song.tracks.push(tr);
  }
  if (song.tracks.length === 0) song.tracks.push(newTrack());
  if (Array.isArray(root.markers))
    for (const mv of root.markers)
      if (song.markers.length < MAX_MARKERS && Array.isArray(mv) && mv.length >= 2) song.markers.push({ beat: Math.max(0, num(mv[0], 0)), name: str(mv[1]) });
  song.markers.sort((a, b) => a.beat - b.beat);   // stable
  if (Array.isArray(root.sections))
    for (const sv of root.sections)
      if (song.sections.length < MAX_SECTIONS && Array.isArray(sv) && sv.length >= 5) {
        const start = Math.max(0, num(sv[1], 0));
        const first = clamp(toInt(sv[3]), 0, song.tracks.length - 1);
        song.sections.push({ name: str(sv[0]), start, end: Math.max(start + 1, num(sv[2], 0)), firstTrack: first,
          lastTrack: clamp(toInt(sv[4]), first, song.tracks.length - 1), collapsed: sv.length >= 6 && !!sv[5] });
      }
  return song;
}

// Song -> the object that is written as .dawproj JSON (same keys and omissions as ProjectFile::toJson).
export function projectToObject(song) {
  const root = { version: 2, bpm: song.bpm };
  if (song.timeSigNum !== 4 || song.timeSigDen !== 4) root.timeSig = [song.timeSigNum, song.timeSigDen];
  root.master = song.master;
  root.keyLock = song.keyLock;
  root.tracks = song.tracks.map((t) => {
    const o = { name: t.name, instrument: fileInstrumentName(t.instrument) };
    if (t.instrument === INSTRUMENT_VST) { o.vstId = t.vstId; o.vstName = t.vstName; o.vstState = t.vstState; }
    Object.assign(o, { cutoff: t.cutoff, resonance: t.resonance, volume: t.volume, pan: t.pan, mute: t.mute });
    if (t.collapsed) o.collapsed = true;
    if (t.drumOrder?.length === 16) o.drumOrder = [...t.drumOrder];
    if (t.minLanes > 1) o.lanes = t.minLanes;
    if (t.colour >= 0) o.colour = t.colour;
    if (t.autoSlot >= 0) o.autoSlot = t.autoSlot;
    const standard = newPatch(), changed = PATCH_KEYS.filter((k) => t.patch[k] !== standard[k]);
    if (t.patch.extraFor === t.instrument) changed.push(...EXTRA_KEYS.filter((k) => t.patch[k] >= 0));
    if (changed.length) o.patch = Object.fromEntries(changed.map((k) => [k, t.patch[k]]));
    if (t.env.custom) o.env = envObj(t.env);
    const q = t.eq;
    if (q && (!q.on || !eqFlat(q) || q.freq.some((v, k) => v !== newEq().freq[k]))) o.eq = { on: q.on, freq: [...q.freq], gain: [...q.gain] };
    if (t.envStash.length) o.envStash = t.envStash.map((s) => ({ instrument: fileInstrumentName(s.instrument), ...envObj(s.env) }));
    const a = t.arp;
    if (a.on || a.pattern !== 0 || a.rate !== 2 || a.octaves !== 1 || a.gate !== f(0.6)) o.arp = arpObj(a);
    if (t.volumeAuto.length) o.volumeAuto = t.volumeAuto.map((p) => [p.beat, p.value]);
    if (t.laneAuto?.length) o.laneAuto = t.laneAuto.map((line) => line.map((p) => [p.beat, p.value]));
    if (t.laneSet?.length) o.laneSet = t.laneSet.map((ls) => laneBlockObject(ls, true));
    o.effects = t.effects.map((e) => {
      const eo = { type: EFFECTS[e.type] };
      if (e.type === EFFECT_VST) { eo.vstId = e.vstId; eo.vstName = e.vstName; eo.vstState = e.vstState; }
      eo.bypass = e.bypass; eo.p = [...e.p];
      return eo;
    });
    o.clips = t.clips.map((c) => {
      const co = { start: c.start, length: c.length };
      if (c.name) co.name = c.name;
      if (c.loop > 0) co.loop = c.loop;
      if (c.muted) co.muted = true;
      if (c.arp) co.arp = true;
      if (clipOverrides(c)) co.sound = laneBlockObject(c.over, false);
      if (c.lane > 0) co.lane = c.lane;
      co.notes = c.notes.map((n) => {
        const note = [n.start, n.length, n.pitch, n.velocity];
        if (n.muted || n.tone) note.push(n.muted ? 1 : 0);
        if (n.tone) note.push(n.tone);
        return note;
      });
      return co;
    });
    return o;
  });
  if (song.markers.length) root.markers = song.markers.map((m) => [m.beat, m.name]);
  if (song.sections.length) root.sections = song.sections.map((sc) => [sc.name, sc.start, sc.end, sc.firstTrack, sc.lastTrack, sc.collapsed]);
  return root;
}

export const serializeProject = (song) => JSON.stringify(projectToObject(song), null, 2);
export function loadProject(text) { try { return parseProject(JSON.parse(text)); } catch { return null; } }

// ---- edits (SongEdit.h) -----------------------------------------------------------------------------------------
// Every edit validates its indices, works on a copy and returns { song, track, clip } (track/clip = what to highlight, -1 = none)
// or null when nothing was done.

const validTrack = (s, t) => Number.isInteger(t) && t >= 0 && t < s.tracks.length;
const validClip = (s, t, i) => validTrack(s, t) && Number.isInteger(i) && i >= 0 && i < s.tracks[t].clips.length;
const done = (song, track = -1, clip = -1) => ({ song, track, clip });
const edit = (song, fn) => { const s = structuredClone(song); const r = fn(s); return r ? (r === true ? done(s) : r) : null; };

// ---- what Loop holds on to (SongEdit.h ClipMark, followClip, clipsOfLane)
// The clips Loop repeats when it is set on a whole track (lane -1) or on one take lane of it: [[t, i], ...].
export const clipsOfLane = (song, t, lane = -1) => (song.tracks[t]?.clips ?? []).flatMap((c, i) => (lane < 0 || c.lane === lane ? [[t, i]] : []));

// A clip that is remembered while the song is edited (clips have no id): where it is and what it holds, { track, clip, was }.
// Finds it again after edits, moves and deletions of other clips: the mark is updated. False: it is gone.
export function followClip(song, mark) {
  const was = mark.was;
  const sameContent = (c) => Math.abs(c.length - was.length) <= EPS && c.notes.length === was.notes.length
    && c.notes.every((n, i) => n.pitch === was.notes[i].pitch && Math.abs(n.start - was.notes[i].start) <= EPS);
  const samePlace = (c) => c.lane === was.lane && Math.abs(c.start - was.start) < EPS;
  const found = (t, i) => { mark.track = t; mark.clip = i; mark.was = song.tracks[t].clips[i]; return true; };
  const search = (t, fits) => song.tracks[t]?.clips.findIndex(fits) ?? -1;
  const now = song.tracks[mark.track]?.clips[mark.clip];
  if (now && samePlace(now) && sameContent(now)) return found(mark.track, mark.clip);
  let i = search(mark.track, (c) => samePlace(c) && sameContent(c));
  if (i >= 0) return found(mark.track, i);   // (another clip number)
  if (now && (samePlace(now) || sameContent(now))) return found(mark.track, mark.clip);   // (edited, or moved)
  i = search(mark.track, samePlace);
  if (i >= 0) return found(mark.track, i);
  for (let t = 0; t < song.tracks.length; ++t) {   // moved to another place or track
    i = search(t, sameContent);
    if (i >= 0) return found(t, i);
  }
  return false;
}

// ---- pasting notes into a clip (SongEdit::sameNotes, pasteNotesInto)
// Would pasting `source` into `target` add nothing (the clip itself, or a copy of it)?
export function sameNotes(source, target) {
  const list = (c) => { const v = []; forEachClipNote(c, (at, _l, n) => v.push([at - c.start, n.pitch])); return JSON.stringify(v.sort((a, b) => a[0] - b[0] || a[1] - b[1])); };
  return list(source) === list(target);
}
// The notes of `source` join clip i of track t, at the same places counted from the clip's start. A shorter clip grows when the
// room behind it is free (else the notes past its end stay silent). A note that is already there is not doubled.
// Result: { song, track, clip, all } (all: no note ended up past the end) or null.
export function pasteNotesInto(song, source, t, i) {
  if (!validClip(song, t, i)) return null;
  const s = structuredClone(song), clips = s.tracks[t].clips, target = clips[i];
  bakeLoop(target);
  if (source.length > target.length + EPS && freeClipStart(clips, target.start, source.length, i, true, target.lane) <= target.start + EPS)
    target.length = source.length;
  let all = true;
  forEachClipNote(source, (at, length, n) => {
    const copy = { ...n, start: at - source.start, length };
    delete copy.looped;
    if (target.notes.some((o) => o.pitch === copy.pitch && Math.abs(o.start - copy.start) < 1e-6)) return;
    all = all && copy.start < target.length - EPS;
    target.notes.push(copy);
  });
  return { ...done(s, t, i), all };
}

export const moveClip = (song, from, clip, to, newStart, lane = -1) => !validClip(song, from, clip) || !validTrack(song, to) ? null : edit(song, (s) => {
  const [moved] = s.tracks[from].clips.splice(clip, 1);
  const target = s.tracks[to].clips;
  if (lane >= 0) moved.lane = lane;
  else if (from !== to) moved.lane = 0;
  moved.start = freeClipStart(target, Math.max(0, newStart), moved.length, -1, false, moved.lane);
  target.push(moved);
  return done(s, to, target.length - 1);
});

// Moves several clips together: `delta` beats sideways, `dTrack` tracks down, `dLane` lanes down. Nothing moves if a clip would leave
// the tracks or go above the first lane. Result: { song, placed: [[track, clip], ...] } in the order given, or null.
// Where a dragged clip lands when its start or end is within `reach` beats of another clip's start or end (SongEdit::edgeSnap).
// `skip` = [track, clip] pairs that move along. Null if none is that close.
export function edgeSnap(song, skip, at, length, reach) {
  let best = null, dist = reach;
  song.tracks.forEach((tr, t) => tr.clips.forEach((c, i) => {
    if (skip.some(([a, b]) => a === t && b === i)) return;
    for (const edge of [c.start, c.start + c.length]) for (const start of [edge, edge - length]) if (start >= 0 && Math.abs(start - at) <= dist) { best = start; dist = Math.abs(start - at); }
  }));
  return best;
}
export function moveClipsTo(song, sel, delta, dTrack, dLane) {
  if (!sel.length) return null;
  let minStart = 1e18;
  for (const [t, i] of sel) {
    if (!validClip(song, t, i) || !validTrack(song, t + dTrack)) return null;
    if (song.tracks[t].clips[i].lane + dLane < 0) return null;
    minStart = Math.min(minStart, song.tracks[t].clips[i].start);
  }
  delta = Math.max(delta, -minStart);
  const s = structuredClone(song);
  if (dTrack === 0) {
    for (const [t, i] of sel) { const c = s.tracks[t].clips[i]; c.start += delta; c.lane += dLane; }
    return { song: s, placed: sel.map(([t, i]) => [t, i]) };
  }
  const order = [...sel].sort((a, b) => (a[0] !== b[0] ? a[0] - b[0] : b[1] - a[1]));   // highest clip numbers first
  const taken = order.map(([t, i]) => { const [c] = s.tracks[t].clips.splice(i, 1); return [[t, i], c]; });
  const placed = sel.map(() => [-1, -1]);
  for (const [[t, i], c] of taken) {
    c.start += delta; c.lane += dLane;
    const dst = s.tracks[t + dTrack].clips;
    dst.push(c);
    sel.forEach(([st, si], k) => { if (st === t && si === i) placed[k] = [t + dTrack, dst.length - 1]; });
  }
  return { song: s, placed };
}

// Sideways drag of several clips (SongEdit::stopAtClips): how far they can go before one of them touches a clip that stays
// behind (same track and lane).
export function stopAtClips(song, sel, delta) {
  for (const [t, i] of sel) {
    if (!validClip(song, t, i)) continue;
    const clips = song.tracks[t].clips, c = clips[i];
    clips.forEach((o, k) => {
      if (o.lane !== c.lane || sel.some(([a, b]) => a === t && b === k)) return;
      if (delta < 0 && o.start + o.length <= c.start + EPS) delta = Math.max(delta, Math.min(0, o.start + o.length - c.start));
      else if (delta > 0 && o.start >= c.start + c.length - EPS) delta = Math.min(delta, Math.max(0, o.start - (c.start + c.length)));
    });
  }
  return delta;
}

// Makes room on the lanes where `incoming` ([[track, clip], ...] with their new starts) is about to land (SongEdit::makeRoom):
// clips in the way move behind it, and the ones they then run into move on as well. Returns a new song.
export function makeRoom(song, incoming) {
  const s = structuredClone(song), passed = new Set();
  for (const [t, first] of incoming) {
    const lane = first.lane;
    if (!validTrack(s, t) || passed.has(t + ':' + lane)) continue;   // one pass per track and lane
    passed.add(t + ':' + lane);
    let lo = 1e18, hi = 0;
    for (const [t2, c] of incoming) if (t2 === t && c.lane === lane) { lo = Math.min(lo, c.start); hi = Math.max(hi, c.start + c.length); }
    for (const c of s.tracks[t].clips.filter((c) => c.lane === lane && c.start + c.length > lo + EPS).sort((a, b) => a.start - b.start)) {
      if (c.start >= hi - EPS) break;   // there is room from here on
      c.start = hi; hi += c.length;
    }
  }
  return s;
}

// Moves several clips sideways by the same distance (never before the song start). sel = [[track, clip], ...]
export const moveClipsBy = (song, sel, delta) => !sel.some(([t, i]) => validClip(song, t, i)) ? null : edit(song, (s) => {
  for (const [t, i] of sel) if (validClip(s, t, i)) s.tracks[t].clips[i].start = Math.max(0, s.tracks[t].clips[i].start + delta);
  return true;
});

export const trimClip = (song, t, i, newStart, newEnd) => !validClip(song, t, i) || newEnd - newStart < 1 ? null : edit(song, (s) => {
  const clips = s.tracks[t].clips;
  [newStart, newEnd] = clampClipExtent(clips, i, newStart, newEnd);
  if (newEnd - newStart < 1) return null;
  const clip = clips[i];
  const delta = newStart - clip.start;
  if (clip.loop <= 0) for (const n of clip.notes) n.start -= delta;   // a looped clip only changes its extent
  clip.start = newStart;
  clip.length = newEnd - newStart;
  return done(s, t, i);
});

export const toggleLoop = (song, t, i) => !validClip(song, t, i) ? null : edit(song, (s) => {
  const clip = s.tracks[t].clips[i];
  if (clip.loop > 0) bakeLoop(clip); else clip.loop = clip.length;
  return done(s, t, i);
});

export const duplicateClip = (song, t, i) => !validClip(song, t, i) ? null : edit(song, (s) => {
  const clips = s.tracks[t].clips;
  const copy = copyClip(clips[i]);
  copy.start = freeClipStart(clips, copy.start + copy.length, copy.length, -1, true, copy.lane);
  clips.push(copy);
  return done(s, t, clips.length - 1);
});

// Puts a copy of `clip` on a track at `beat` (rounded to a quarter), after an existing clip, never on top of one.
export const pasteClip = (song, clip, track, beat, lane = 0) => !validTrack(song, track) ? null : edit(song, (s) => {
  const copy = copyClip(clip);
  copy.lane = Math.max(0, lane);
  copy.start = Math.max(0, Math.round(beat * 4) / 4);
  const clips = s.tracks[track].clips;
  copy.start = freeClipStart(clips, copy.start, copy.length, -1, true, copy.lane);
  clips.push(copy);
  return done(s, track, clips.length - 1);
});

// Puts copies of several clips ([[track, clip], ...] = clip objects with the track they came from) back with the same distances between
// them and on their own lanes, starting at `beat`; when that would run into clips on the same lane, the whole group moves on to just
// behind them. Result: { song, placed: [[track, clip], ...] } or null.
export function pasteClips(song, group, beat) {
  let lo = 1e18;
  for (const [t, c] of group) if (validTrack(song, t)) lo = Math.min(lo, c.start);
  if (lo > 1e17) return null;
  let shift = Math.max(0, Math.round(beat * 4) / 4);
  for (let pass = 0; pass < 400; ++pass) {
    let moved = false;
    for (const [t, c] of group) {
      if (!validTrack(song, t)) continue;
      const st = c.start - lo + shift;
      for (const o of song.tracks[t].clips)
        if (o.lane === c.lane && st < o.start + o.length - EPS && st + c.length > o.start + EPS) {
          shift = o.start + o.length - (c.start - lo);
          moved = true;
          break;
        }
      if (moved) break;
    }
    if (!moved) break;
  }
  const s = structuredClone(song);
  const placed = [];
  for (const [t, c] of group) {
    if (!validTrack(s, t)) continue;
    const copy = copyClip(c);
    copy.start = c.start - lo + shift;
    s.tracks[t].clips.push(copy);
    placed.push([t, s.tracks[t].clips.length - 1]);
  }
  return { song: s, placed };
}

// Pastes clips copied in another project ([[track there, clip], ...]; `sources[n]` is that project's track n) at the positions they
// had. The topmost one goes onto track `onto` and the others keep their distance below it (-1: same track numbers); a track this
// project lacks is added with the source track's instrument and sound (empty tracks fill a gap, so the distances stay). Clips in the
// way push the whole group on, as with pasteClips.
export function pasteFromProject(song, group, sources, onto = -1) {
  if (!group.length) return null;
  const top = Math.min(...group.map(([t]) => t)), shift = validTrack(song, onto) ? onto - top : 0;
  const s = structuredClone(song), had = s.tracks.length;
  const dressed = new Set();   // new tracks that have their source track's settings
  const moved = group.map(([from, c]) => {
    const t = Math.min(from + shift, MAX_TRACKS - 1);   // (no room for more tracks: the last one)
    while (s.tracks.length <= t) appendTrack(s);   // a gap is filled, so a second paste finds the same tracks
    const source = sources[from];
    if (t >= had && !dressed.has(t) && source) {
      const tr = structuredClone(source);
      tr.clips = [];
      tr.volumeAuto = []; tr.laneAuto = [];   // (volume lines belong to the other song's timeline)
      tr.autoSlot = -1;                       // gets its own colour here
      if (s.tracks.some((o, k) => k !== t && o.name === tr.name)) tr.name = s.tracks[t].name;
      s.tracks[t] = tr;
      dressed.add(t);
    }
    return [t, c];
  });
  return pasteClips(s, moved, Math.min(...group.map(([, c]) => c.start)));
}

// The clip of a track under `beat` (the one on the lowest lane if several overlap), or -1.
export function clipAt(song, t, beat) {
  if (!validTrack(song, t)) return -1;
  const clips = song.tracks[t].clips;
  let best = -1;
  clips.forEach((c, k) => { if (beat > c.start && beat < c.start + c.length && (best < 0 || c.lane < clips[best].lane)) best = k; });
  return best;
}

// Splits a clip at `beat` (rounded to a quarter). A looped clip is baked first. The left half keeps the index, the right is appended.
// Both halves keep the clip's settings (muted, ARP, own sound, lane); the title stays on the left.
// Cuts clips[i] at `beat` in place (see splitClip). Returns false when the cut is not inside the clip.
function splitInPlace(clips, i, beat) {
  bakeLoop(clips[i]);
  const orig = clips[i];
  const cut = Math.round((beat - orig.start) * 4) / 4;
  if (cut <= 0 || cut >= orig.length) return false;
  const left = { ...structuredClone(orig), notes: [], loop: 0, start: orig.start, length: cut };
  const right = { ...structuredClone(orig), notes: [], loop: 0, name: '', start: orig.start + cut, length: orig.length - cut };
  for (const n of orig.notes) {
    const end = n.start + n.length;
    if (end <= cut) left.notes.push({ ...n });
    else if (n.start >= cut) right.notes.push({ ...n, start: n.start - cut });
    else { left.notes.push({ ...n, length: cut - n.start }); right.notes.push({ ...n, start: 0, length: end - cut }); }
  }
  clips[i] = left;
  clips.push(right);
  return true;
}
export const splitClip = (song, t, i, beat) => !validClip(song, t, i) ? null : edit(song, (s) => splitInPlace(s.tracks[t].clips, i, beat) ? done(s, t, i) : null);

// Scales a clip in time by `factor` (> 1 slower, < 1 faster): notes and clip length; the length is rounded up to whole bars (at least one).
// Null when the next clip on the lane is in the way.
export const stretchClip = (song, t, i, factor) => !validClip(song, t, i) || !(factor > 0) ? null : edit(song, (s) => {
  const clips = s.tracks[t].clips, c = clips[i];
  const bar = barBeats(s);
  const wanted = Math.max(bar, Math.ceil(c.length * factor / bar - 1e-9) * bar);
  const [a, b] = clampClipExtent(clips, i, c.start, c.start + wanted);
  if (b - a < wanted - EPS) return null;
  for (const n of c.notes) { n.start *= factor; n.length = Math.max(1 / 64, n.length * factor); }
  c.length = wanted;
  return done(s, t, i);
});

export const canCombine = (song, sel) => sel.length >= 2 && sel.every(([t, i]) => validClip(song, t, i) && t === sel[0][0]);

// Joins several clips of one track into one clip that spans them all; the earliest clip stays (name, lane); looped clips are baked first.
export const combineClips = (song, sel) => !canCombine(song, sel) ? null : edit(song, (s) => {
  const t = sel[0][0], clips = s.tracks[t].clips;
  const order = [...sel].sort((a, b) => clips[a[1]].start - clips[b[1]].start);   // (stable)
  const keep = order[0][1];
  let lo = 1e18, hi = 0;
  for (const [, i] of order) { bakeLoop(clips[i]); lo = Math.min(lo, clips[i].start); hi = Math.max(hi, clips[i].start + clips[i].length); }
  const joined = { ...structuredClone(clips[keep]), notes: [], start: lo, length: hi - lo };
  for (const [, i] of order) for (const n of clips[i].notes) joined.notes.push({ ...n, start: n.start + clips[i].start - lo });
  joined.notes.sort((a, b) => a.start - b.start);   // (stable)
  clips[keep] = joined;
  let newIndex = keep;
  const gone = order.slice(1).map(([, i]) => i).sort((a, b) => b - a);
  for (const g of gone) { clips.splice(g, 1); if (g < keep) --newIndex; }
  return done(s, t, newIndex);
});

// Removes a take lane together with its clips; the lanes below move up (with their settings and volume lines). False for the only lane.
export const deleteLane = (song, t, lane) => !validTrack(song, t) || laneCountOf(song.tracks[t]) <= 1 || lane < 0 || lane >= laneCountOf(song.tracks[t]) ? null : edit(song, (s) => {
  const tr = s.tracks[t];
  const n = laneCountOf(tr);
  tr.clips = tr.clips.filter((c) => c.lane !== lane);
  for (const c of tr.clips) if (c.lane > lane) --c.lane;
  tr.minLanes = Math.max(1, Math.min(tr.minLanes, n - 1));
  if (lane < tr.laneAuto.length) tr.laneAuto.splice(lane, 1);
  if (lane < tr.laneSet.length) tr.laneSet.splice(lane, 1);
  if (tr.laneSet.length) tr.laneSet[0].volume = 1;   // (lane 1 has no fader of its own: it is the track's row)
  return true;
});

export const deleteClips = (song, sel) => !sel.some(([t, i]) => validClip(song, t, i)) ? null : edit(song, (s) => {
  const order = [...sel].sort((a, b) => (a[0] !== b[0] ? a[0] - b[0] : b[1] - a[1]));   // highest clip numbers first
  for (const [t, i] of order) if (validClip(s, t, i)) s.tracks[t].clips.splice(i, 1);
  return true;
});

export const transposeTrack = (song, t, semitones) => !validTrack(song, t) || !semitones ? null : edit(song, (s) => {
  for (const c of s.tracks[t].clips) for (const n of c.notes) n.pitch = clamp(n.pitch + semitones, 0, 127);
  return true;
});

// Appends a new, empty, numbered track to `s` (in place) and returns its index.
function appendTrack(s) {
  // The first free number: after deleting a track, names stay unique.
  let n = s.tracks.length + 1;
  while (s.tracks.some((o) => o.name === 'Track ' + n)) ++n;
  return s.tracks.push(newTrack('Track ' + n)) - 1;
}
// `from`: the track that was active; the new one takes over its instrument (-1: the default instrument).
export const addTrack = (song, from = -1) => song.tracks.length >= MAX_TRACKS ? null : edit(song, (s) => {
  const t = appendTrack(s);
  copyInstrument(s, from, t);
  return done(s, t);
});

// ---- instrument and sound of a track, taken over by another one (SongEdit::copyInstrument, copySound, pasteSound) ----

// (the web app plays no plugins, but it keeps those of a desktop project: Novation Play must not end up on two tracks)
const isNovationPlay = (vstId) => vstId.startsWith('VST3-Play-') && vstId.endsWith('-102d974f');
const playTrack = (s) => s.tracks.findIndex((t) => t.instrument === INSTRUMENT_VST && isNovationPlay(t.vstId));
const INSTRUMENT_FIELDS = ['instrument', 'vstId', 'vstName', 'vstState', 'drumOrder', 'envStash'];
const TONE_FIELDS = ['cutoff', 'resonance', 'env'];
const take = (to, from, keys) => { for (const k of keys) to[k] = structuredClone(from[k]); };

// Gives track `to` of `s` (in place) the instrument of track `from`, with its sound settings (not level, effects, arpeggiator
// or clips). Novation Play can only be loaded once, so a second track keeps the default instrument.
export function copyInstrument(s, from, to) {
  if (!validTrack(s, from) || !validTrack(s, to) || from === to) return;
  const a = s.tracks[from];
  if (a.instrument === INSTRUMENT_VST && isNovationPlay(a.vstId)) return;
  take(s.tracks[to], a, [...INSTRUMENT_FIELDS, ...TONE_FIELDS]);
}

// "Copy sound": everything that shapes how a track (lane -1) or one of its lanes sounds. Result (or null):
// { track (only the sound fields matter; a lane's own settings are applied), fromLane, lanePanOwn, lanePan }.
export function copySound(song, t, lane = -1) {
  if (!validTrack(song, t)) return null;
  const tr = structuredClone({ ...song.tracks[t], clips: [], volumeAuto: [], laneAuto: [], laneSet: [] });
  const c = { track: tr, fromLane: lane >= 0, lanePanOwn: false, lanePan: 0 };
  const l = lane >= 0 ? song.tracks[t].laneSet[lane] : null;
  if (!l) return c;
  if (l.ownSound) take(tr, l, TONE_FIELDS);
  if (l.ownFx) take(tr, l, ['effects']);
  if (l.ownArp) take(tr, l, ['arp']);
  c.lanePanOwn = l.ownPan; c.lanePan = l.pan;
  return c;
}

// "Paste sound" onto a track (lane -1) or onto one lane of it. A lane cannot have an instrument of its own, so it takes the
// rest. Result: { song, instrumentTaken } or null; instrumentTaken is false when the instrument could not be taken over
// (another one on a lane, or a second Novation Play).
export function pasteSound(song, copy, t, lane = -1) {
  if (!copy || !validTrack(song, t)) return null;
  const s = structuredClone(song), b = s.tracks[t], a = copy.track;
  if (lane >= 0) {
    while (b.laneSet.length <= lane) b.laneSet.push(newLane());
    const l = b.laneSet[lane];
    take(l, a, [...TONE_FIELDS, 'arp']);
    l.ownSound = l.ownArp = true;
    l.ownPan = copy.lanePanOwn; l.pan = copy.lanePan;
    if (b.instrument !== INSTRUMENT_VST) {   // (lanes of a plugin track have no effects of their own)
      l.ownFx = true;
      l.effects = structuredClone(a.effects.filter((e) => e.type !== EFFECT_VST).slice(0, MAX_EFFECTS));
    }
    return { song: s, instrumentTaken: a.instrument === b.instrument && (a.instrument !== INSTRUMENT_VST || a.vstId === b.vstId) };
  }
  const play = playTrack(s);
  const instrumentTaken = !(a.instrument === INSTRUMENT_VST && isNovationPlay(a.vstId) && play >= 0 && play !== t);
  if (instrumentTaken) take(b, a, INSTRUMENT_FIELDS);
  take(b, a, [...TONE_FIELDS, 'patch', 'effects', 'arp']);
  b.volume = a.volume;
  b.pan = copy.fromLane && copy.lanePanOwn ? copy.lanePan : a.pan;
  return { song: s, instrumentTaken };
}

// Removes a track (the last one stays). Sections lose the track (and vanish when it was their only one); those below move up.
export const removeTrack = (song, t) => song.tracks.length <= 1 || !validTrack(song, t) ? null : edit(song, (s) => {
  s.tracks.splice(t, 1);
  for (const sec of s.sections) {
    if (sec.firstTrack > t) --sec.firstTrack;
    if (sec.lastTrack >= t) --sec.lastTrack;
  }
  s.sections = s.sections.filter((sec) => sec.firstTrack <= sec.lastTrack);
  return true;
});

// Moves a track to another position in the list; sections follow their tracks (they cover the range the tracks now span).
export const moveTrack = (song, from, to) => !validTrack(song, from) || !validTrack(song, to) || from === to ? null : edit(song, (s) => {
  const [tr] = s.tracks.splice(from, 1);
  s.tracks.splice(to, 0, tr);
  const newIndex = (i) => (i === from ? to : from < to ? (i > from && i <= to ? i - 1 : i) : (i >= to && i < from ? i + 1 : i));
  for (const sec of s.sections) {
    let lo = 1 << 20, hi = -1;
    for (let i = sec.firstTrack; i <= sec.lastTrack; ++i) { lo = Math.min(lo, newIndex(i)); hi = Math.max(hi, newIndex(i)); }
    sec.firstTrack = lo; sec.lastTrack = hi;
  }
  return true;
});

// Generic property change on a track / the song (cutoff, volume, name, mute, effects, ...). `change(trackCopy)` mutates a copy.
export const changeTrack = (song, t, change) => !validTrack(song, t) ? null : edit(song, (s) => { change(s.tracks[t]); return done(s, t); });
// A lane's own fader, on top of the track's (lanes below the first). Trailing blocks that say nothing are dropped.
const laneDefault = (l) => !laneAny(l) && !l.muted && l.volume === 1;
export function setLaneVolume(song, t, lane, volume) {
  const v = f(clamp(volume, 0, MAX_VOLUME));
  if (!validTrack(song, t) || lane < 1 || lane >= MAX_LANES || (song.tracks[t].laneSet[lane]?.volume ?? 1) === v) return null;
  return changeTrack(song, t, (tr) => {
    while (tr.laneSet.length <= lane) tr.laneSet.push(newLane());
    tr.laneSet[lane].volume = v;
    while (tr.laneSet.length && laneDefault(tr.laneSet[tr.laneSet.length - 1])) tr.laneSet.pop();
  });
}
// Tone / decay an instrument starts with (cutoff, resonance), as startingTone in engine/Song.h.
export const startingTone = (instrument) => (START_SOUND[INSTRUMENTS[instrument]] ?? [0.55, 0.5]).map(f);
const START_SOUND = { synth: [0.65, 0.1], drums: [1, 0.5], piano: [0.5, 0.5], bass: [0.45, 0.4], organ: [0.6, 0.5], pluck: [0.7, 0.6],
  strings: [0.6, 0.5], bell: [0.5, 0.5], lead: [0.7, 0.3], 'white noise': [0.9, 0.5], 'pink noise': [0.9, 0.5],
  'brown noise': [0.9, 0.5], steam: [0.9, 0.5], crackle: [0.9, 0.5] };   // everything else: [0.55, 0.5]

// Gives a track another built-in instrument. Every instrument keeps its own envelope: the current custom one is put aside
// and the new instrument's comes back.
export function setTrackInstrument(song, t, instrument) {
  if (!validTrack(song, t) || instrument === INSTRUMENT_VST || !INSTRUMENTS[instrument] || song.tracks[t].instrument === instrument) return null;
  return changeTrack(song, t, (tr) => {
    if (tr.env.custom) {
      const kept = tr.envStash.find((s) => s.instrument === tr.instrument);
      if (kept) kept.env = tr.env; else tr.envStash.push({ instrument: tr.instrument, env: tr.env });
    }
    const k = tr.envStash.findIndex((s) => s.instrument === instrument);
    tr.env = k >= 0 ? tr.envStash.splice(k, 1)[0].env : newEnv();
    tr.instrument = instrument;
    [tr.cutoff, tr.resonance] = startingTone(instrument);
  });
}
// "Revert to default": the instrument's own sound again (envelope, tone, patch, level); effects stay.
export function revertSound(song, t) {
  return changeTrack(song, t, (tr) => {
    if (tr.instrument !== INSTRUMENT_VST) [tr.cutoff, tr.resonance] = startingTone(tr.instrument);
    tr.env = newEnv(); tr.patch = newPatch(); tr.volume = f(0.8);
  });
}
// Changes some of a track's arpeggiator settings { on, pattern, rate, octaves, gate }.
export function setTrackArp(song, t, changes) {
  if (!validTrack(song, t)) return null;
  const old = song.tracks[t].arp, a = { ...old, ...changes };
  a.on = !!a.on;
  a.pattern = clamp(Math.round(num(a.pattern, 0)), 0, ARP_PATTERNS - 1);
  a.rate = clamp(Math.round(num(a.rate, 2)), 0, ARP_RATES - 1);
  a.octaves = clamp(Math.round(num(a.octaves, 1)), 1, 3);
  a.gate = f(clamp(num(a.gate, 0.6), 0.1, 1));
  if (Object.keys(a).every((k) => a[k] === old[k])) return null;
  return changeTrack(song, t, (tr) => { tr.arp = a; });
}
export const changeSong = (song, change) => edit(song, (s) => { change(s); return true; });

// ---- undo / redo ------------------------------------------------------------------------------------------------
// Songs are never mutated, so history just keeps references. `commit(song, label)` after an edit; consecutive commits with the
// same non-empty `mergeKey` (e.g. dragging a slider) replace each other, so one drag is one undo step.

export class History {
  constructor(song, limit = 200) { this.limit = limit; this.reset(song); }
  reset(song) { this.past = []; this.future = []; this.current = song; this.lastKey = null; this.savedSong = song; }
  get canUndo() { return this.past.length > 0; }
  get canRedo() { return this.future.length > 0; }
  get dirty() { return this.current !== this.savedSong; }
  markSaved() { this.savedSong = this.current; }
  commit(song, mergeKey = null) {
    if (song === this.current) return this.current;
    if (!(mergeKey && mergeKey === this.lastKey && this.past.length)) {
      this.past.push(this.current);
      if (this.past.length > this.limit) this.past.shift();
    }
    this.lastKey = mergeKey;
    this.current = song;
    this.future = [];
    return song;
  }
  undo() { if (!this.past.length) return null; this.future.push(this.current); this.current = this.past.pop(); this.lastKey = null; return this.current; }
  redo() { if (!this.future.length) return null; this.past.push(this.current); this.current = this.future.pop(); this.lastKey = null; return this.current; }
}

// ---- section markers (SongEdit.h) -------------------------------------------------------------------------------

export const snapMarker = (beat) => Math.max(0, Math.round(beat * 4) / 4);
const insertMarker = (markers, m) => {
  let at = 0;
  while (at < markers.length && markers[at].beat < m.beat) ++at;
  markers.splice(at, 0, m);
  return at;
};

// Adds a marker at `beat` (rounded to a quarter); one already there is renamed. Result: { song, marker } or null (limit reached).
export function addMarker(song, beat, name) {
  beat = snapMarker(beat);
  const s = structuredClone(song);
  const k = s.markers.findIndex((m) => m.beat === beat);
  if (k >= 0) { s.markers[k].name = name; return { song: s, marker: k }; }
  if (s.markers.length >= MAX_MARKERS) return null;
  return { song: s, marker: insertMarker(s.markers, { beat, name }) };
}
export const renameMarker = (song, i, name) => !(i >= 0 && i < song.markers.length) || song.markers[i].name === name ? null
  : edit(song, (s) => { s.markers[i].name = name; return true; });
export const deleteMarker = (song, i) => !(i >= 0 && i < song.markers.length) ? null : edit(song, (s) => { s.markers.splice(i, 1); return true; });
// Moves a marker (rounded to a quarter). Result: { song, marker } or null (nothing changed / another marker is there).
export function moveMarker(song, i, beat) {
  if (!(i >= 0 && i < song.markers.length)) return null;
  beat = snapMarker(beat);
  if (song.markers.some((m) => m.beat === beat)) return null;
  const s = structuredClone(song);
  const [m] = s.markers.splice(i, 1);
  m.beat = beat;
  return { song: s, marker: insertMarker(s.markers, m) };
}

// The section around `beat`: from the marker at or before it to the next marker (or the end of the last clip). null if none.
export function sectionAt(song, beat) {
  let found = -1;
  song.markers.forEach((m, k) => { if (m.beat <= beat + EPS) found = k; });
  if (found < 0) return null;
  const start = song.markers[found].beat;
  let end = start;
  if (found + 1 < song.markers.length) end = song.markers[found + 1].beat;
  else for (const t of song.tracks) for (const c of t.clips) end = Math.max(end, c.start + c.length);
  return end - start >= 1 ? { start, end, marker: found } : null;
}

// Cuts every clip of a track that crosses `beat` in two (all lanes), so sections start and end on clip borders.
function splitAllAt(tr, beat) {
  for (let i = 0; i < tr.clips.length; ++i) {
    const c = tr.clips[i];
    if (beat > c.start + EPS && beat < c.start + c.length - EPS) splitInPlace(tr.clips, i, beat);
  }
}

// Repeats the section [start, end) `times` more times right after itself. Everything from `end` on (clips, volume lines, markers)
// moves right by the section length * times. Clips crossing the borders are cut first.
export const repeatSection = (song, start, end, times) => {
  start = snapMarker(start); end = snapMarker(end);
  const len = end - start;
  if (len < 1 || !Number.isInteger(times) || times < 1 || times > 16) return null;
  return edit(song, (s) => {
    for (const tr of s.tracks) { splitAllAt(tr, start); splitAllAt(tr, end); }
    const repeatLine = (line) => {
      const pts = [];
      for (const p of line) {
        if (p.beat >= end) pts.push({ beat: p.beat + len * times, value: p.value });
        else {
          pts.push(p);
          if (p.beat >= start) for (let k = 1; k <= times; ++k) pts.push({ beat: p.beat + len * k, value: p.value });
        }
      }
      return pts.sort((a, b) => a.beat - b.beat);
    };
    for (const tr of s.tracks) {
      const copies = [];
      for (const c of tr.clips) {
        if (c.start >= end - EPS) c.start += len * times;
        else if (c.start >= start - EPS)
          for (let k = 1; k <= times; ++k) copies.push({ ...copyClip(c), start: c.start + len * k });
      }
      tr.clips.push(...copies);
      tr.volumeAuto = repeatLine(tr.volumeAuto);
      tr.laneAuto = tr.laneAuto.map(repeatLine);
      tidyTakes(tr);
    }
    let marks = [];
    for (const m of s.markers) {
      if (m.beat >= end) marks.push({ beat: m.beat + len * times, name: m.name });
      else {
        if (m.beat >= start) for (let k = 1; k <= times; ++k) marks.push({ beat: m.beat + len * k, name: m.name });
        marks.push(m);
      }
    }
    if (marks.length > MAX_MARKERS) marks = marks.slice(0, MAX_MARKERS);
    s.markers = marks.sort((a, b) => a.beat - b.beat);
    return true;
  });
};

// Removes the time range [start, end) from the song: clips are cut at the borders, what lies inside goes away, everything after moves
// left by the length of the range (clips, volume lines, markers, sections).
export const removeRange = (song, start, end) => {
  const len = end - start;
  if (len < 1e-6 || start < 0) return null;
  return edit(song, (s) => {
    for (const tr of s.tracks) { splitAllAt(tr, start); splitAllAt(tr, end); }
    const fixLine = (line) => {
      const pts = [];
      for (const p of line) {
        if (p.beat >= end) pts.push({ beat: p.beat - len, value: p.value });
        else if (p.beat < start) pts.push(p);
      }
      return pts;
    };
    for (const tr of s.tracks) {
      tr.clips = tr.clips.filter((c) => !(c.start >= start - EPS && c.start + c.length <= end + EPS));
      for (const c of tr.clips) if (c.start >= end - EPS) c.start -= len;
      tr.volumeAuto = fixLine(tr.volumeAuto);
      tr.laneAuto = tr.laneAuto.map(fixLine);
      tidyTakes(tr);
    }
    const marks = [];
    for (const m of s.markers) {
      if (m.beat >= end - EPS) marks.push({ beat: m.beat - len, name: m.name });
      else if (m.beat <= start + EPS) marks.push(m);   // (a marker inside the range goes with it)
    }
    s.markers = marks;
    const secs = [];
    for (const sc of s.sections) {
      if (sc.start >= end - EPS) { sc.start -= len; sc.end -= len; }
      else if (sc.end > start + EPS) {   // overlaps the range: it shrinks by what was removed from it
        sc.start = Math.min(sc.start, start);
        sc.end = sc.end > end ? sc.end - len : start;
      }
      if (sc.end - sc.start > 0.5) secs.push(sc);
    }
    s.sections = secs;
    return true;
  });
};

// ---- sections (named rectangles over the timeline) --------------------------------------------------------------

// The rectangle around the highlighted clips; it may only become a section when every clip inside is highlighted. null if not.
export function sectionArea(song, sel) {
  if (!sel.length) return null;
  let s0 = 1e18, e0 = -1, t0 = 1 << 20, t1 = -1;
  for (const [t, i] of sel) {
    if (!validClip(song, t, i)) return null;
    const c = song.tracks[t].clips[i];
    s0 = Math.min(s0, c.start); e0 = Math.max(e0, c.start + c.length); t0 = Math.min(t0, t); t1 = Math.max(t1, t);
  }
  for (let t = t0; t <= t1; ++t)
    for (let i = 0; i < song.tracks[t].clips.length; ++i) {
      const c = song.tracks[t].clips[i];
      if (c.start < e0 - EPS && c.start + c.length > s0 + EPS && !sel.some(([st, si]) => st === t && si === i)) return null;
    }
  return { start: s0, end: e0, firstTrack: t0, lastTrack: t1 };
}

function freeSectionName(song) {
  for (let n = 0; ; ++n) {
    const name = String.fromCharCode(65 + (n % 26)) + (n >= 26 ? String(Math.trunc(n / 26) + 1) : '');
    if (!song.sections.some((o) => o.name === name)) return name;
  }
}

// The clips inside a section's rectangle (all that overlap it in time, on its tracks): [[track, clip], ...].
export function clipsInSection(song, sec) {
  const out = [];
  for (let t = Math.max(0, sec.firstTrack); t <= sec.lastTrack && t < song.tracks.length; ++t)
    song.tracks[t].clips.forEach((c, i) => { if (c.start < sec.end - EPS && c.start + c.length > sec.start + EPS) out.push([t, i]); });
  return out;
}

// The section whose clips are exactly these (in any order), else -1: with them highlighted, Loop repeats the section.
export function sectionOfClips(song, sel) {
  if (!sel.length) return -1;
  const want = new Set(sel.map(([t, i]) => t + ':' + i));
  return song.sections.findIndex((sec) => {
    const inside = clipsInSection(song, sec);
    return inside.length === want.size && inside.every(([t, i]) => want.has(t + ':' + i));
  });
}

// Makes a section of the highlighted clips (named with the first free letter). Result: { song, section } or null.
export function createSection(song, sel) {
  if (song.sections.length >= MAX_SECTIONS) return null;
  const area = sectionArea(song, sel);
  if (!area) return null;
  const s = structuredClone(song);
  s.sections.push({ ...area, name: freeSectionName(s), collapsed: false });
  return { song: s, section: s.sections.length - 1 };
}

// Copies a section and its clips right behind it, as a new section with the next free name. Result: { song, section } or null.
export function duplicateSection(song, k) {
  if (!(k >= 0 && k < song.sections.length) || song.sections.length >= MAX_SECTIONS) return null;
  const s = structuredClone(song);
  const sec = { ...s.sections[k] };
  const len = sec.end - sec.start;
  const copies = clipsInSection(s, sec).map(([t, i]) => [t, copyClip(s.tracks[t].clips[i])]);
  for (const [t, c] of copies) { c.start += len; s.tracks[t].clips.push(c); }
  sec.start += len; sec.end += len; sec.collapsed = false; sec.name = freeSectionName(s);
  s.sections.push(sec);
  return { song: s, section: s.sections.length - 1 };
}

export const deleteSection = (song, i) => !(i >= 0 && i < song.sections.length) ? null : edit(song, (s) => { s.sections.splice(i, 1); return true; });
export const renameSection = (song, i, name) => !(i >= 0 && i < song.sections.length) || song.sections[i].name === name ? null
  : edit(song, (s) => { s.sections[i].name = name; return true; });

// Moves a section and all its clips sideways (never before the song start).
export function moveSection(song, k, delta) {
  if (!(k >= 0 && k < song.sections.length)) return null;
  const sel = clipsInSection(song, song.sections[k]);
  let minStart = song.sections[k].start;
  for (const [t, i] of sel) minStart = Math.min(minStart, song.tracks[t].clips[i].start);
  delta = Math.max(delta, -minStart);
  if (delta === 0) return null;
  return edit(song, (s) => {
    for (const [t, i] of sel) s.tracks[t].clips[i].start = Math.max(0, s.tracks[t].clips[i].start + delta);
    s.sections[k].start += delta; s.sections[k].end += delta;
    return true;
  });
}

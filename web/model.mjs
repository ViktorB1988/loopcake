// Song model, edits, undo and .dawproj load/save for the web app.
// Port of Source/Song.h, Source/SongEdit.h and Source/ProjectFile.cpp: the file format stays compatible both ways.
// All times are in beats. Floats that are C++ `float` there are rounded with Math.fround so values match bit for bit.
//
// A song is plain data (JSON-like), safe to structuredClone:
//   { bpm, master, tracks: [ track ] }
//   track = { name, instrument (index into INSTRUMENTS), vstId, vstName, vstState, cutoff, resonance, volume, pan, mute,
//             effects: [ { type (index into EFFECTS), bypass, p: [3], vstId, vstName, vstState } ],
//             clips: [ { start, length, loop (pattern length, 0 = no loop), lane, notes: [ { start, length, pitch, velocity } ] } ],
//             volumeAuto: [ { beat, value } ], arp: { on, pattern, rate, octaves, gate }, collapsed, colour,
//             env: { custom, attack, decay, sustain, release }, envStash: [ { instrument, env } ] }
// Edits take a song and return a NEW song (or null when nothing was done); the old one stays untouched (that is the undo).

export const INSTRUMENTS = ['synth', 'drums', 'piano', 'vst', 'bass', 'organ', 'pluck', 'strings', 'bell', 'lead',
  'sub bass', 'acid bass', 'brass', 'saw lead', 'chip lead', 'warm pad', 'vibraphone', 'marimba', 'kalimba', 'harp', 'flute',
  'drone', 'glass pad', 'choir pad', 'shimmer', 'dark pad', 'air pad', 'bowed pad', 'crystal',
  'acid square', 'acid lead', 'squelch', 'acid stab', 'rave stab', 'acid pluck',
  'aurora', 'tape pad', 'cathedral', 'frozen', 'nebula', 'music box',
  'white noise', 'pink noise', 'brown noise', 'wind', 'waves', 'steam', 'crackle'];
export const INSTRUMENT_VST = 3;
export const EFFECTS = ['none', 'delay', 'reverb', 'chorus', 'distortion', 'compressor', 'plugin'];   // EffectType order; the file says "plugin" for a VST
export const EFFECT_VST = 6;
export const MAX_TRACKS = 16, MAX_EFFECTS = 4;
export const ARP_PATTERNS = 10, ARP_RATES = 11;

const f = Math.fround;
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const num = (v, d) => (typeof v === 'number' && Number.isFinite(v) ? v : d);
const unit = (v, d) => f(clamp(num(v, d), 0, 1));
const str = (v) => (typeof v === 'string' ? v : v == null ? '' : String(v));

// ---- construction -----------------------------------------------------------------------------------------------

export const newEnv = () => ({ custom: false, attack: f(0.01), decay: f(0.2), sustain: f(0.7), release: f(0.3) });
export const newTrack = (name = 'Track 1') => ({
  name, instrument: 0, vstId: '', vstName: '', vstState: '', cutoff: f(0.65), resonance: f(0.1), volume: f(0.8), pan: 0, mute: false,
  effects: [], clips: [], volumeAuto: [], arp: { on: false, pattern: 0, rate: 2, octaves: 1, gate: f(0.6) },
  collapsed: false, colour: -1, env: newEnv(), envStash: [],
});
export const MAX_MARKERS = 64;
export const newSong = () => ({ bpm: 120, master: 1, tracks: [newTrack()], markers: [] });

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

// Keeps the lanes consistent: clips on one lane never overlap; empty lanes are closed up (in place).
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
  const remap = new Array(placed.length).fill(0);
  let next = 0;
  placed.forEach((l, k) => { if (l.length) remap[k] = next++; });
  for (const c of clips) c.lane = remap[c.lane];
}

export const laneCountOf = (track) => track.clips.reduce((n, c) => Math.max(n, c.lane + 1), 1);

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

// Accepts the parsed JSON of a .dawproj; returns a song, or null when it is not a project.
export function parseProject(root) {
  if (!root || typeof root !== 'object' || Array.isArray(root) || !('tracks' in root)) return null;
  const song = { bpm: num(root.bpm, 0) > 0 ? clamp(root.bpm, 40, 240) : 120, master: 1, tracks: [], markers: [] };
  if ('master' in root) song.master = f(clamp(num(root.master, 1), 0, 1));
  const legacyCutoff = unit(root.cutoff, 0.65), legacyRes = unit(root.resonance, 0.1);   // version 1: one filter for the whole song
  const readEnv = (e) => ({ custom: true, attack: f(clamp(num(e.a, 0.01), 0.001, 8)), decay: f(clamp(num(e.d, 0.2), 0.001, 8)),
    sustain: f(clamp(num(e.s, 0.7), 0, 1)), release: f(clamp(num(e.r, 0.3), 0.001, 8)) });
  const isObj = (v) => v && typeof v === 'object' && !Array.isArray(v);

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
    tr.volume = unit(tvv.volume, 0.8);
    tr.pan = 'pan' in tvv ? f(clamp(num(tvv.pan, 0), -1, 1)) : 0;
    tr.mute = !!tvv.mute;
    tr.collapsed = !!tvv.collapsed;
    tr.colour = clamp(Math.trunc(num(tvv.colour, -1)), -1, 7);
    if (isObj(tvv.arp)) {
      const a = tvv.arp;
      tr.arp = { on: !!a.on, pattern: clamp(Math.trunc(num(a.pattern, 0)), 0, ARP_PATTERNS - 1), rate: clamp(Math.trunc(num(a.rate, 2)), 0, ARP_RATES - 1),
        octaves: clamp(Math.trunc(num(a.octaves, 1)), 1, 3), gate: f(clamp(num(a.gate, 0.6), 0.1, 1)) };
    }
    if (isObj(tvv.env)) tr.env = readEnv(tvv.env);
    for (const ev of Array.isArray(tvv.envStash) ? tvv.envStash : []) {
      const name = str(ev?.instrument);
      const k = INSTRUMENTS.indexOf(name);
      if (k >= 0) tr.envStash.push({ instrument: k, env: readEnv(ev) });
    }
    for (const pv of Array.isArray(tvv.volumeAuto) ? tvv.volumeAuto : [])
      if (Array.isArray(pv) && pv.length >= 2) tr.volumeAuto.push({ beat: num(pv[0], 0), value: f(clamp(num(pv[1], 1), 0, 1)) });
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
      const c = { start: Math.max(0, num(cv?.start, 0)), length: Math.max(1, num(cv?.length, 4)), loop: Math.max(0, num(cv?.loop, 0)), lane: 0, notes: [] };
      for (const nv of Array.isArray(cv?.notes) ? cv.notes : [])
        if (Array.isArray(nv) && nv.length >= 4)
          c.notes.push({ start: Math.max(0, num(nv[0], 0)), length: Math.max(0.0625, num(nv[1], 0)),
            pitch: clamp(Math.trunc(num(nv[2], 0)), 0, 127), velocity: f(clamp(num(nv[3], 0), 0, 1)) });
      tr.clips.push(c);
    }
    tidyTakes(tr);
    song.tracks.push(tr);
  }
  if (song.tracks.length === 0) song.tracks.push(newTrack());
  if (Array.isArray(root.markers))
    for (const mv of root.markers)
      if (song.markers.length < MAX_MARKERS && Array.isArray(mv) && mv.length >= 2) song.markers.push({ beat: Math.max(0, num(mv[0], 0)), name: str(mv[1]) });
  song.markers.sort((a, b) => a.beat - b.beat);   // stable
  return song;
}

// Song -> the object that is written as .dawproj JSON (same keys and omissions as ProjectFile::toJson).
export function projectToObject(song) {
  const envObj = (e) => ({ a: e.attack, d: e.decay, s: e.sustain, r: e.release });
  return {
    version: 2, bpm: song.bpm, master: song.master,
    tracks: song.tracks.map((t) => {
      const o = { name: t.name, instrument: fileInstrumentName(t.instrument) };
      if (t.instrument === INSTRUMENT_VST) { o.vstId = t.vstId; o.vstName = t.vstName; o.vstState = t.vstState; }
      Object.assign(o, { cutoff: t.cutoff, resonance: t.resonance, volume: t.volume, pan: t.pan, mute: t.mute });
      if (t.collapsed) o.collapsed = true;
      if (t.colour >= 0) o.colour = t.colour;
      if (t.env.custom) o.env = envObj(t.env);
      if (t.envStash.length) o.envStash = t.envStash.map((s) => ({ instrument: fileInstrumentName(s.instrument), ...envObj(s.env) }));
      const a = t.arp;
      if (a.on || a.pattern !== 0 || a.rate !== 2 || a.octaves !== 1 || a.gate !== f(0.6))
        o.arp = { on: a.on, pattern: a.pattern, rate: a.rate, octaves: a.octaves, gate: a.gate };
      if (t.volumeAuto.length) o.volumeAuto = t.volumeAuto.map((p) => [p.beat, p.value]);
      o.effects = t.effects.map((e) => {
        const eo = { type: EFFECTS[e.type] };
        if (e.type === EFFECT_VST) { eo.vstId = e.vstId; eo.vstName = e.vstName; eo.vstState = e.vstState; }
        eo.bypass = e.bypass; eo.p = [...e.p];
        return eo;
      });
      o.clips = t.clips.map((c) => {
        const co = { start: c.start, length: c.length };
        if (c.loop > 0) co.loop = c.loop;
        co.notes = c.notes.map((n) => [n.start, n.length, n.pitch, n.velocity]);
        return co;
      });
      return o;
    }),
    ...(song.markers.length ? { markers: song.markers.map((m) => [m.beat, m.name]) } : {}),
  };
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

export const moveClip = (song, from, clip, to, newStart, lane = -1) => !validClip(song, from, clip) || !validTrack(song, to) ? null : edit(song, (s) => {
  const [moved] = s.tracks[from].clips.splice(clip, 1);
  const target = s.tracks[to].clips;
  if (lane >= 0) moved.lane = lane;
  else if (from !== to) moved.lane = 0;
  moved.start = freeClipStart(target, Math.max(0, newStart), moved.length, -1, false, moved.lane);
  target.push(moved);
  return done(s, to, target.length - 1);
});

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
  const copy = structuredClone(clips[i]);
  copy.start = freeClipStart(clips, copy.start + copy.length, copy.length, -1, true, copy.lane);
  clips.push(copy);
  return done(s, t, clips.length - 1);
});

// Puts a copy of `clip` on a track at `beat` (rounded to a quarter), after an existing clip, never on top of one.
export const pasteClip = (song, clip, track, beat) => !validTrack(song, track) ? null : edit(song, (s) => {
  const copy = structuredClone(clip);
  copy.lane = 0;
  copy.start = Math.max(0, Math.round(beat * 4) / 4);
  const clips = s.tracks[track].clips;
  copy.start = freeClipStart(clips, copy.start, copy.length, -1, true, 0);
  clips.push(copy);
  return done(s, track, clips.length - 1);
});

// The clip of a track under `beat` (the one on the lowest lane if several overlap), or -1.
export function clipAt(song, t, beat) {
  if (!validTrack(song, t)) return -1;
  const clips = song.tracks[t].clips;
  let best = -1;
  clips.forEach((c, k) => { if (beat > c.start && beat < c.start + c.length && (best < 0 || c.lane < clips[best].lane)) best = k; });
  return best;
}

// Splits a clip at `beat` (rounded to a quarter). A looped clip is baked first. The left half keeps the index, the right is appended.
// Cuts clips[i] at `beat` in place (see splitClip). Returns false when the cut is not inside the clip.
function splitInPlace(clips, i, beat) {
  bakeLoop(clips[i]);
  const orig = clips[i];
  const cut = Math.round((beat - orig.start) * 4) / 4;
  if (cut <= 0 || cut >= orig.length) return false;
  const left = { start: orig.start, length: cut, loop: 0, lane: orig.lane, notes: [] };
  const right = { start: orig.start + cut, length: orig.length - cut, loop: 0, lane: orig.lane, notes: [] };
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

export const deleteClips = (song, sel) => !sel.some(([t, i]) => validClip(song, t, i)) ? null : edit(song, (s) => {
  const order = [...sel].sort((a, b) => (a[0] !== b[0] ? a[0] - b[0] : b[1] - a[1]));   // highest clip numbers first
  for (const [t, i] of order) if (validClip(s, t, i)) s.tracks[t].clips.splice(i, 1);
  return true;
});

export const transposeTrack = (song, t, semitones) => !validTrack(song, t) || !semitones ? null : edit(song, (s) => {
  for (const c of s.tracks[t].clips) for (const n of c.notes) n.pitch = clamp(n.pitch + semitones, 0, 127);
  return true;
});

export const addTrack = (song) => song.tracks.length >= MAX_TRACKS ? null : edit(song, (s) => {
  s.tracks.push(newTrack('Track ' + (s.tracks.length + 1)));
  return done(s, s.tracks.length - 1);
});

export const removeTrack = (song, t) => song.tracks.length <= 1 || !validTrack(song, t) ? null : edit(song, (s) => { s.tracks.splice(t, 1); return true; });

// Generic property change on a track / the song (cutoff, volume, name, mute, effects, ...). `change(trackCopy)` mutates a copy.
export const changeTrack = (song, t, change) => !validTrack(song, t) ? null : edit(song, (s) => { change(s.tracks[t]); return done(s, t); });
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

// Repeats the section [start, end) `times` more times right after itself; everything from `end` on moves right.
export const repeatSection = (song, start, end, times) => {
  start = snapMarker(start); end = snapMarker(end);
  const len = end - start;
  if (len < 1 || !Number.isInteger(times) || times < 1 || times > 16) return null;
  return edit(song, (s) => {
    s.tracks.forEach((tr, t) => {
      for (const beat of [start, end])
        for (let i = 0; i < tr.clips.length; ++i) {
          const c = tr.clips[i];
          if (beat > c.start + EPS && beat < c.start + c.length - EPS) splitInPlace(tr.clips, i, beat);
        }
    });
    for (const tr of s.tracks) {
      const copies = [];
      for (const c of tr.clips) {
        if (c.start >= end - EPS) c.start += len * times;
        else if (c.start >= start - EPS)
          for (let k = 1; k <= times; ++k) copies.push({ ...structuredClone(c), start: c.start + len * k });
      }
      tr.clips.push(...copies);
      const pts = [];
      for (const p of tr.volumeAuto) {
        if (p.beat >= end) pts.push({ beat: p.beat + len * times, value: p.value });
        else {
          pts.push(p);
          if (p.beat >= start) for (let k = 1; k <= times; ++k) pts.push({ beat: p.beat + len * k, value: p.value });
        }
      }
      tr.volumeAuto = pts.sort((a, b) => a.beat - b.beat);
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

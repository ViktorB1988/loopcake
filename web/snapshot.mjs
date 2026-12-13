// Project file (.dawproj JSON) -> playback model -> flat snapshot for the wasm engine.
// This mirrors ProjectFile::fromJson (Source/ProjectFile.cpp) for the fields the sound engine needs, and
// engine/SongSnapshot.cpp for the layout. Float fields are rounded with Math.fround exactly like the C++ floats.

export const INSTRUMENTS = ['synth', 'drums', 'piano', 'vst', 'bass', 'organ', 'pluck', 'strings', 'bell', 'lead',
  'sub bass', 'acid bass', 'brass', 'saw lead', 'chip lead', 'warm pad', 'vibraphone', 'marimba', 'kalimba', 'harp', 'flute',
  'drone', 'glass pad', 'choir pad', 'shimmer', 'dark pad', 'air pad', 'bowed pad', 'crystal',
  'acid square', 'acid lead', 'squelch', 'acid stab', 'rave stab', 'acid pluck',
  'aurora', 'tape pad', 'cathedral', 'frozen', 'nebula', 'music box',
  'white noise', 'pink noise', 'brown noise', 'wind', 'waves', 'steam', 'crackle'];
const EFFECTS = ['none', 'delay', 'reverb', 'chorus', 'distortion', 'compressor', 'plugin'];   // EffectType order; the file says "plugin" for a VST
export const MAX_TRACKS = 8, MAX_EFFECTS = 4;
const f = Math.fround;
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const num = (v, d) => (typeof v === 'number' && Number.isFinite(v) ? v : d);
const unit = (v, d) => f(clamp(num(v, d), 0, 1));

export function projectToSong(root) {
  if (!root || typeof root !== 'object' || !('tracks' in root)) return null;
  const song = { bpm: num(root.bpm, 0) > 0 ? clamp(root.bpm, 40, 240) : 120, master: 1, tracks: [] };
  if ('master' in root) song.master = f(clamp(num(root.master, 1), 0, 1));
  const legacyCutoff = unit(root.cutoff, 0.65), legacyRes = unit(root.resonance, 0.1);
  for (const tv of Array.isArray(root.tracks) ? root.tracks : []) {
    if (song.tracks.length >= MAX_TRACKS) break;
    const t = { instrument: 0, cutoff: 0, resonance: 0, volume: 0, pan: 0, mute: false, env: { custom: false, a: f(0.01), d: f(0.2), s: f(0.7), r: f(0.3) },
      arp: { on: false, pattern: 0, rate: 2, octaves: 1, gate: f(0.6) }, effects: [], auto: [], clips: [] };
    const iname = String(tv.instrument ?? 'synth');
    const idx = INSTRUMENTS.indexOf(iname === 'drum machine' ? 'drums' : iname);
    t.instrument = idx >= 0 ? idx : 0;
    if (t.instrument === 3 && !String(tv.vstId ?? '')) t.instrument = 0;
    t.cutoff = 'cutoff' in tv ? unit(tv.cutoff, legacyCutoff) : legacyCutoff;
    t.resonance = 'resonance' in tv ? unit(tv.resonance, legacyRes) : legacyRes;
    t.volume = unit(tv.volume, 0.8);
    t.pan = 'pan' in tv ? f(clamp(num(tv.pan, 0), -1, 1)) : 0;
    t.mute = !!tv.mute;
    if (tv.arp && typeof tv.arp === 'object') {
      t.arp.on = !!tv.arp.on;
      t.arp.pattern = clamp(Math.trunc(num(tv.arp.pattern, 0)), 0, 9);
      t.arp.rate = clamp(Math.trunc(num(tv.arp.rate, 2)), 0, 10);
      t.arp.octaves = clamp(Math.trunc(num(tv.arp.octaves, 1)), 1, 3);
      t.arp.gate = f(clamp(num(tv.arp.gate, 0.6), 0.1, 1));
    }
    if (tv.env && typeof tv.env === 'object') {
      t.env = { custom: true, a: f(clamp(num(tv.env.a, 0.01), 0.001, 8)), d: f(clamp(num(tv.env.d, 0.2), 0.001, 8)),
        s: f(clamp(num(tv.env.s, 0.7), 0, 1)), r: f(clamp(num(tv.env.r, 0.3), 0.001, 8)) };
    }
    for (const pv of Array.isArray(tv.volumeAuto) ? tv.volumeAuto : [])
      if (Array.isArray(pv) && pv.length >= 2) t.auto.push([num(pv[0], 0), f(clamp(num(pv[1], 1), 0, 1))]);
    for (const ev of Array.isArray(tv.effects) ? tv.effects : []) {
      if (t.effects.length >= MAX_EFFECTS) break;
      const type = EFFECTS.indexOf(String(ev.type ?? ''));
      if (type <= 0) continue;
      if (type === 6 && !String(ev.vstId ?? '')) continue;
      const p = [f(0.5), f(0.5), f(0.5)];
      if (Array.isArray(ev.p)) for (let k = 0; k < 3 && k < ev.p.length; ++k) p[k] = f(clamp(num(ev.p[k], 0), 0, 1));
      t.effects.push({ type, bypass: !!ev.bypass, p });
    }
    for (const cv of Array.isArray(tv.clips) ? tv.clips : []) {
      const c = { start: Math.max(0, num(cv.start, 0)), length: Math.max(1, num(cv.length, 4)), loop: Math.max(0, num(cv.loop, 0)), notes: [] };
      for (const nv of Array.isArray(cv.notes) ? cv.notes : [])
        if (Array.isArray(nv) && nv.length >= 4)
          c.notes.push([Math.max(0, num(nv[0], 0)), Math.max(0.0625, num(nv[1], 0)), clamp(Math.trunc(num(nv[2], 0)), 0, 127), f(clamp(num(nv[3], 0), 0, 1))]);
      t.clips.push(c);
    }
    song.tracks.push(t);
  }
  if (song.tracks.length === 0) song.tracks.push(projectToSong({ tracks: [{}] }).tracks[0]);
  return song;
}

// Flat snapshot, see engine/SongSnapshot.h.
export function writeSnapshot(song) {
  const o = [1, song.bpm, song.master, song.tracks.length];
  for (const t of song.tracks) {
    o.push(t.instrument, t.cutoff, t.resonance, t.volume, t.pan, t.mute ? 1 : 0,
      t.env.custom ? 1 : 0, t.env.a, t.env.d, t.env.s, t.env.r,
      t.arp.on ? 1 : 0, t.arp.pattern, t.arp.rate, t.arp.octaves, t.arp.gate);
    o.push(t.effects.length);
    for (const e of t.effects) o.push(e.type, e.bypass ? 1 : 0, ...e.p);
    o.push(t.auto.length);
    for (const p of t.auto) o.push(p[0], p[1]);
    o.push(t.clips.length);
    for (const c of t.clips) { o.push(c.start, c.length, c.loop, c.notes.length); for (const n of c.notes) o.push(...n); }
  }
  return Float64Array.from(o);
}

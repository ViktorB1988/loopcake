// Song model (web/model.mjs) -> flat snapshot for the wasm engine. Layout: engine/SongSnapshot.h (version 5).
// Float fields are already Math.fround-ed by the model, exactly like the C++ floats.

import { PATCH_KEYS, newEq } from './model.mjs';

const LANES = 16;   // the engine plays at most this many take lanes with settings or a volume line of their own

function pushEffects(o, effects) {
  o.push(effects.length);
  for (const e of effects) o.push(e.type, e.bypass ? 1 : 0, ...e.p);
}

function pushLane(o, ls) {
  o.push(ls.muted ? 1 : 0, ls.volume ?? 1, ls.ownSound ? 1 : 0, ls.cutoff, ls.resonance, ls.env.custom ? 1 : 0, ls.env.attack, ls.env.decay, ls.env.sustain, ls.env.release,
    ls.ownPan ? 1 : 0, ls.pan, ls.ownArp ? 1 : 0, ls.arp.on ? 1 : 0, ls.arp.pattern, ls.arp.rate, ls.arp.octaves, ls.arp.gate, ls.ownFx ? 1 : 0);
  pushEffects(o, ls.effects);
}

function pushLine(o, line) {
  o.push(line.length);
  for (const p of line) o.push(p.beat, p.value);
}

export function writeSnapshot(song) {
  const o = [5, song.bpm, song.master, song.timeSigNum, song.timeSigDen, song.tracks.length];
  for (const t of song.tracks) {
    o.push(t.instrument, t.cutoff, t.resonance, t.volume, t.pan, t.mute ? 1 : 0,
      t.env.custom ? 1 : 0, t.env.attack, t.env.decay, t.env.sustain, t.env.release,
      t.arp.on ? 1 : 0, t.arp.pattern, t.arp.rate, t.arp.octaves, t.arp.gate);
    for (const key of PATCH_KEYS) o.push(t.patch[key]);
    for (const key of ['extraFor', 'extra0', 'extra1', 'extra2', 'extra3', 'extra4']) o.push(t.patch[key]);
    const eq = t.eq ?? newEq();
    o.push(eq.on ? 1 : 0, ...eq.freq, ...eq.gain);
    pushEffects(o, t.effects);
    pushLine(o, t.volumeAuto);
    const sets = t.laneSet.slice(0, LANES);
    o.push(sets.length);
    for (const ls of sets) pushLane(o, ls);
    const lines = t.laneAuto.slice(0, LANES);
    o.push(lines.length);
    for (const line of lines) pushLine(o, line);
    o.push(t.clips.length);
    for (const c of t.clips) {
      o.push(c.start, c.length, c.loop, c.lane, c.muted ? 1 : 0, c.arp ? 1 : 0);
      pushLane(o, { ...c.over, muted: false });
      o.push(c.notes.length);
      for (const n of c.notes) o.push(n.start, n.length, n.pitch, n.velocity, (n.tone || 0) * 2 + (n.muted ? 1 : 0));
    }
  }
  return Float64Array.from(o);
}

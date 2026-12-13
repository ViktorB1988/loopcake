// Song model (web/model.mjs) -> flat snapshot for the wasm engine. Layout: engine/SongSnapshot.h.
// Float fields are already Math.fround-ed by the model, exactly like the C++ floats.

export function writeSnapshot(song) {
  const o = [1, song.bpm, song.master, song.tracks.length];
  for (const t of song.tracks) {
    o.push(t.instrument, t.cutoff, t.resonance, t.volume, t.pan, t.mute ? 1 : 0,
      t.env.custom ? 1 : 0, t.env.attack, t.env.decay, t.env.sustain, t.env.release,
      t.arp.on ? 1 : 0, t.arp.pattern, t.arp.rate, t.arp.octaves, t.arp.gate);
    o.push(t.effects.length);
    for (const e of t.effects) o.push(e.type, e.bypass ? 1 : 0, ...e.p);
    o.push(t.volumeAuto.length);
    for (const p of t.volumeAuto) o.push(p.beat, p.value);
    o.push(t.clips.length);
    for (const c of t.clips) {
      o.push(c.start, c.length, c.loop, c.notes.length);
      for (const n of c.notes) o.push(n.start, n.length, n.pitch, n.velocity);
    }
  }
  return Float64Array.from(o);
}

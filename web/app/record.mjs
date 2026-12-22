// Recording: turns the events the engine captured into notes and a clip (port of MainComponent::collectRecordedNotes and the stop logic).
import * as M from '../model.mjs';
const f32 = Math.fround;

// events: flat array of 4 numbers per event (samplePos, status, d1, d2); samplePos is the transport position in samples.
// offsetSeconds: how much later than the player's key press the engine stamped the event (output latency + the live queue latency + manual offset).
// Returns notes in absolute beats. Keys let go during the count-in are dropped; keys still down at the take's start begin there; keys still down at the
// end are closed at endBeat.
export function notesFromEvents(events, { bpm, sampleRate, offsetSeconds = 0, startBeat, endBeat }) {
  if (!Number.isFinite(offsetSeconds)) offsetSeconds = 0;
  const spb = 60 / bpm * sampleRate, off = offsetSeconds * bpm / 60;
  const held = new Map(), notes = [];
  for (let i = 0; i + 3 < events.length; i += 4) {
    const beat = events[i] / spb - off, status = events[i + 1] & 0xf0, pitch = events[i + 2], vel = events[i + 3];
    const on = status === 0x90 && vel > 0, offEv = status === 0x80 || (status === 0x90 && vel === 0);
    if (!on && !offEv) continue;
    if (beat < startBeat) {
      if (on) held.set(pitch, { start: startBeat, velocity: vel });
      else held.delete(pitch);
      continue;
    }
    if (on) held.set(pitch, { start: beat, velocity: vel });
    else if (held.has(pitch)) {
      const h = held.get(pitch); held.delete(pitch);
      notes.push({ start: h.start, length: Math.max(0.0625, beat - h.start), pitch, velocity: h.velocity / 127 });
    }
  }
  for (const [pitch, h] of held) notes.push({ start: h.start, length: Math.max(0.0625, endBeat - h.start), pitch, velocity: h.velocity / 127 });
  return notes.filter((n) => Number.isFinite(n.start) && Number.isFinite(n.length)).sort((a, b) => a.start - b.start || a.pitch - b.pitch);
}

// Puts the notes into a new clip on `track`: it starts at the take's start (or at the first note when a clip already covers that spot),
// covers everything played, and goes to a new take lane when the track already has clips. Returns { song, track, clip } or null.
export function addRecordedClip(song, track, notes, { startBeat, endBeat, quantize = 0 }) {
  if (!notes.length || !(track >= 0 && track < song.tracks.length)) return null;
  const ns = notes.map((n) => ({ ...n }));
  if (quantize > 0) for (const n of ns) { n.start = Math.max(0, Math.round(n.start / quantize) * quantize); n.length = Math.max(quantize, Math.round(n.length / quantize) * quantize); }
  const tr = song.tracks[track];
  let first = ns[0].start, last = 0;
  for (const n of ns) { first = Math.min(first, n.start); last = Math.max(last, n.start + n.length); }
  const covered = tr.clips.some((c) => startBeat >= c.start - 1e-9 && startBeat < c.start + c.length - 1e-9);
  const clip = M.newClip(Math.max(0, covered ? first : Math.min(startBeat, first)), 1);
  clip.length = Math.max(1, Math.max(last, endBeat) - clip.start);
  clip.notes = ns.map((n) => M.newNote(n.start - clip.start, n.length, n.pitch, f32(n.velocity)));
  clip.lane = tr.clips.length ? M.newTakeLane(tr) : 0;
  const r = M.changeTrack(song, track, (t) => { t.clips.push(clip); return true; });
  return { song: r.song, track, clip: r.song.tracks[track].clips.length - 1 };
}

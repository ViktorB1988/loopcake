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

// The take as it is being played, for the timeline (TimelineComponent's "take being recorded"): one block per take, its notes
// in absolute beats, held ones growing up to `beat`. Over a loop the finished passes stand on the lanes above the running one.
// `rec`: { events, bpm, startBeat, loop }; `passes`: loop wraps so far. Returns [{ lane, from, to, notes }] ([] during the count-in).
export function liveTakes(rec, track, { beat, passes = 0, sampleRate, offsetSeconds = 0 }) {
  if (!track) return [];
  const [lo, hi] = rec.loop ?? [0, 0], length = hi - lo, done = rec.loop ? passes : 0;
  if (!done && beat < rec.startBeat) return [];
  const notes = notesFromEvents(rec.events, { bpm: rec.bpm, sampleRate, offsetSeconds, startBeat: rec.startBeat, endBeat: beat + done * length });
  const split = rec.loop ? splitIntoPasses(notes, lo, length, done) : [notes];
  const clips = [...track.clips], takes = [];
  split.forEach((pass, k) => {
    const running = k === done, from = k ? lo : rec.startBeat, to = running ? beat : hi;
    if (running ? to < from : !pass.length) return;
    const lane = clips.length ? M.newTakeLane({ ...track, clips }) : 0;
    clips.push({ lane });
    takes.push({ lane, from, to, notes: pass });
  });
  return takes;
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

// What the Loop button repeats: a section whose clips are the given ones (from its start to its end), else the given clips, else the whole song
// (rounded up to whole bars; an empty song: 4 bars). [lo, hi] or null.
// `scoped`: Loop is set on a track or lane, so it goes by its clips alone (no section, nothing when it has none).
export function loopRange(song, sel, scoped = false) {
  if (scoped && !sel.length) return null;
  const sec = scoped ? undefined : song.sections?.[M.sectionOfClips(song, sel)];
  if (sec) return sec.end > sec.start + 0.25 ? [sec.start, sec.end] : null;
  const clips = sel.map(([t, i]) => song.tracks[t]?.clips[i]).filter(Boolean);
  let lo = 0, hi = 0;
  if (clips.length) { lo = Math.min(...clips.map((c) => c.start)); hi = Math.max(...clips.map((c) => c.start + c.length)); }
  else {
    const bar = song.timeSigNum * 4 / song.timeSigDen;
    const end = Math.max(0, ...song.tracks.flatMap((tr) => tr.clips.map((c) => c.start + c.length)));
    hi = Math.ceil((end || 4 * bar) / bar - 1e-9) * bar;
  }
  return hi > lo + 0.25 ? [lo, hi] : null;
}

// Loop recording: the notes count on over all passes. Cuts them into one list per pass, folded back into the loop
// (a note held across the loop end continues at the start of the next pass).
export function splitIntoPasses(notes, lo, length, passes) {
  const result = Array.from({ length: passes + 1 }, () => []);
  for (const n of notes) {
    const s = n.start, e = n.start + n.length;
    for (let k = 0; k <= passes; ++k) {
      const ws = lo + k * length, we = ws + length, from = Math.max(s, ws), to = Math.min(e, we);
      if ((to - from < 1e-6 && !(s >= ws && s < we)) || from >= we - 1e-9) continue;
      result[k].push({ ...n, start: from - k * length, length: Math.max(0.0625, to - from) });
    }
  }
  return result;
}

// Every pass becomes its own take: a clip on its own lane. `notes` in beats counted over all passes; `endBeat` is the
// position in the loop where recording stopped. Returns { song, track, clip, takes } or null.
export function addLoopTakes(song, track, notes, { lo, length, passes, endBeat, quantize = 0 }) {
  if (!notes.length || !(track >= 0 && track < song.tracks.length)) return null;
  const ns = notes.map((n) => ({ ...n }));
  if (quantize > 0) for (const n of ns) { n.start = Math.max(0, Math.round(n.start / quantize) * quantize); n.length = Math.max(quantize, Math.round(n.length / quantize) * quantize); }
  let takes = 0;
  const r = M.changeTrack(song, track, (tr) => {
    splitIntoPasses(ns, lo, length, passes).forEach((pass, k) => {
      if (!pass.length) return;
      const clip = M.newClip(lo, 1);
      clip.notes = pass.map((n) => M.newNote(n.start - lo, n.length, n.pitch, f32(n.velocity)));
      clip.length = k < passes ? length   // the pass that was running at the stop: only as long as it was played
        : Math.min(length, Math.max(1, ...clip.notes.map((n) => n.start + n.length), endBeat - lo));
      clip.lane = tr.clips.length ? M.newTakeLane(tr) : 0;
      tr.clips.push(clip); ++takes;
    });
    return takes > 0;
  });
  return r && takes ? { song: r.song, track, clip: r.song.tracks[track].clips.length - 1, takes } : null;
}

// The note tools of the Notes view (port of the editing functions of Source/PianoRollComponent.cpp). Pure functions, node-testable: they
// change the given clip copy in place. `sel` is a list of note indices; where a tool works on "all notes", an empty list means all.
import { clampClipExtent } from '../model.mjs';
import { arpPick } from './arp-pick.mjs';
import { detectTrackKey, scaleMask } from './chords.mjs';

const EPS = 1e-6, f = Math.fround;

export const CHORDS = [['Major', [0, 4, 7]], ['Minor', [0, 3, 7]], ['Dominant 7th', [0, 4, 7, 10]], ['Major 7th', [0, 4, 7, 11]],
  ['Minor 7th', [0, 3, 7, 10]], ['Sus2', [0, 2, 7]], ['Sus4', [0, 5, 7]], ['Diminished', [0, 3, 6]], ['Augmented', [0, 4, 8]]];

export const targets = (c, sel) => (sel.length ? sel.filter((k) => k < c.notes.length) : c.notes.map((_n, k) => k));
const byStart = (c, list) => [...list].sort((a, b) => c.notes[a].start - c.notes[b].start);
const hidden = (c, n) => n.start < -EPS || n.start >= c.length - EPS;
const noteAt = (c, pitch, start) => c.notes.some((n) => n.pitch === pitch && Math.abs(n.start - start) < EPS);
const append = (c, notes) => notes.map((n) => c.notes.push(n) - 1);

// A clip only grows when something ends past it, and then in whole bars (never into the next clip on the lane; looped clips keep
// their length). A clip ending inside a bar (a cut take) otherwise stays as it is: rounded up it would run into its neighbour.
export function growClip(clips, i, end, bar) {
  const c = clips[i];
  if (c.loop > 0 || end <= c.length + EPS) return;
  const wanted = Math.ceil(end / bar - 1e-9) * bar;
  const [, e] = clampClipExtent(clips, i, c.start, c.start + wanted);
  c.length = Math.max(c.length, e - c.start);
}
export const notesEnd = (c) => c.notes.reduce((end, n) => (hidden(c, n) ? end : Math.max(end, n.start + n.length)), 0);

export function transpose(c, sel, semitones) {
  const list = targets(c, sel);
  if (!list.length) return sel;
  const pitches = list.map((k) => c.notes[k].pitch), d = Math.max(-Math.min(...pitches), Math.min(127 - Math.max(...pitches), semitones));
  for (const k of list) c.notes[k].pitch += d;
  return sel;
}

export function ramp(c, sel, crescendo) {
  const list = targets(c, sel);
  const starts = list.map((k) => c.notes[k].start), lo = Math.min(...starts), hi = Math.max(...starts);
  for (const k of list) {
    const t = hi > lo ? (c.notes[k].start - lo) / (hi - lo) : 1;
    c.notes[k].velocity = f(crescendo ? 0.25 + 0.75 * t : 1 - 0.75 * t);
  }
  return sel;
}

// Each selected note becomes `parts` notes in a row (0 = one per grid step). The pieces are selected afterwards.
export function split(c, sel, parts, step) {
  const chosen = new Set(sel), kept = [], pieces = [];
  c.notes.forEach((n, k) => {
    if (!chosen.has(k)) return kept.push(n);
    const count = parts > 0 ? parts : Math.max(1, Math.round(n.length / step));
    if (count < 2 || n.length < 0.05) return pieces.push(n);
    for (let j = 0; j < count; ++j) pieces.push({ ...n, start: n.start + j * n.length / count, length: n.length / count });
  });
  c.notes = kept;
  return append(c, pieces);
}

// Chords (two or more notes starting together) are written out as a run of grid-step notes.
export function arpeggiate(c, sel, pattern, step, rng = (n) => Math.floor(Math.random() * n)) {
  const list = byStart(c, targets(c, sel).filter((k) => !hidden(c, c.notes[k])));
  const gone = new Set(), created = [];
  for (let g = 0, e; g < list.length; g = e) {
    const start = c.notes[list[g]].start;
    for (e = g + 1; e < list.length && Math.abs(c.notes[list[e]].start - start) < EPS; ++e);
    if (e - g < 2) continue;
    const chord = list.slice(g, e), pitches = [...new Set(chord.map((k) => c.notes[k].pitch))].sort((a, b) => a - b);
    const length = Math.max(...chord.map((k) => c.notes[k].length)), steps = Math.max(1, Math.floor(length / step + EPS));
    for (const k of chord) gone.add(k);
    for (let j = 0; j < steps; ++j)
      created.push({ ...c.notes[list[g]], muted: false, start: start + j * step, length: step, pitch: pitches[arpPick(pattern, j, pitches.length, rng)] });
  }
  if (!created.length) return null;
  c.notes = c.notes.filter((_n, k) => !gone.has(k));
  return append(c, created);
}

// A further chord note: it does not join a note loop.
const another = ({ looped, ...n }, pitch) => ({ ...n, pitch });

export function addChord(c, sel, intervals) {
  const added = [];
  for (const k of sel) {
    const base = c.notes[k];
    for (const iv of intervals) {
      const pitch = base.pitch + iv;
      if (iv === 0 || pitch > 127 || noteAt(c, pitch, base.start)) continue;
      added.push(c.notes.push(another(base, pitch)) - 1);
    }
  }
  return [...sel, ...added];
}

// A triad on each selected note that fits the key the clip's notes suggest.
export function suitableChord(c, sel) {
  const mask = scaleMask(detectTrackKey({ clips: [c] }) ?? 0);
  const next = (from) => { for (let d = 3; d <= 4; ++d) if ((mask >> ((from + d) % 12)) & 1) return from + d; return -1; };
  const added = [];
  for (const k of sel) {
    const base = c.notes[k];
    let third = next(base.pitch); if (third < 0) third = base.pitch + 4;
    let fifth = next(third); if (fifth < 0) fifth = third + 3;
    for (const pitch of [third, fifth]) if (pitch <= 127 && !noteAt(c, pitch, base.start)) added.push(c.notes.push(another(base, pitch)) - 1);
  }
  return [...sel, ...added];
}

// Every note gets the length of a template note; with `ripple` the later notes move along.
export function equalLength(c, sel, length, ripple) {
  for (const i of byStart(c, targets(c, sel))) {
    const n = c.notes[i], oldEnd = n.start + n.length, delta = length - n.length;
    n.length = length;
    if (ripple && delta !== 0) c.notes.forEach((m, j) => { if (j !== i && m.start >= oldEnd - EPS) m.start += delta; });
  }
  return sel;
}

// The first note (or chord) stays; every following one starts `gap` after the previous one has ended.
export function evenGaps(c, sel, gap) {
  const list = byStart(c, targets(c, sel));
  if (list.length < 2) return sel;
  let prevEnd = null;
  for (let k = 0, j; k < list.length; k = j) {
    const group = c.notes[list[k]].start;
    for (j = k + 1; j < list.length && Math.abs(c.notes[list[j]].start - group) < EPS; ++j);
    const start = prevEnd === null ? group : prevEnd + gap;
    let end = 0;
    for (const i of list.slice(k, j)) { c.notes[i].start = start; end = Math.max(end, start + c.notes[i].length); }
    prevEnd = end;
  }
  return [];
}

// Deletes notes; with `ripple` the later notes move back by the deleted note's length plus the pause after it.
export function remove(c, sel, ripple) {
  const chosen = new Set(sel), removed = c.notes.filter((_n, k) => chosen.has(k)).sort((a, b) => b.start - a.start);
  c.notes = c.notes.filter((_n, k) => !chosen.has(k));
  if (ripple) for (const d of removed) {
    const later = c.notes.filter((n) => n.start >= d.start + d.length - EPS);
    if (!later.length) continue;
    const shift = Math.min(...later.map((n) => n.start)) - d.start;
    for (const n of later) n.start = Math.max(d.start, n.start - shift);
  }
  return [];
}

// Takes one beat (from = its start inside the clip) out of the clip; later notes move left. Null when the clip is too short.
export function removeBeat(c, from) {
  const end = from + 1;
  if (c.length < 2 - EPS || from < -EPS || end > c.length + EPS) return null;
  c.notes = c.notes.filter((n) => !(n.start >= from - EPS && n.start < end - EPS));
  for (const n of c.notes) {
    if (n.start >= end - EPS) n.start -= 1;
    else if (n.start + n.length > from + EPS && n.start < from) n.length = from - n.start;
  }
  c.length -= 1;
  return [];
}

// The note clipboard: the selected notes relative to the first one, and where they came from.
export function copy(c, sel, from) {
  const notes = sel.map((k) => { const { looped, ...n } = c.notes[k]; return n; }), first = Math.min(...notes.map((n) => n.start));
  const end = Math.max(...notes.map((n) => n.start + n.length));
  for (const n of notes) n.start -= first;
  return { notes, from, songStart: c.start + first, end, last: null };
}

// Same clip: behind the copied notes; another clip: at the same song position; again: behind the previous paste.
export function paste(clips, i, clip, at, bar) {
  const c = clips[i], same = clip.from === at;
  const start = clip.last?.at === at ? clip.last.end : same ? clip.end : Math.max(0, clip.songStart - c.start);
  const end = Math.max(...clip.notes.map((n) => start + n.start + n.length));
  growClip(clips, i, end, bar);
  clip.last = { at, end };
  // (`src`, the owner among several edited clips, only means something in the group it was copied from)
  return append(c, clip.notes.map(({ src, ...n }) => ({ ...n, ...(same && src !== undefined && { src }), start: n.start + start })));
}

// Ctrl + drag (PianoRollComponent): the starts of the selected notes move apart or together around the earliest one (grabbing
// in the later half) or the latest one; lengths stay. Returns the new starts.
export function stretchStarts(starts, anchor, target, snap, extent) {
  const first = Math.min(...starts), last = Math.max(...starts);
  const fromEnd = anchor < (first + last) / 2 - 1e-9, pivot = fromEnd ? last : first, ref = anchor - pivot;
  if (Math.abs(ref) <= 1e-6) return starts.slice();
  let factor = Math.max(0.05, (target - pivot) / ref);
  const sorted = [...starts].sort((a, b) => a - b);
  let gap = Infinity;
  for (let k = 1; k < sorted.length; ++k) if (sorted[k] - sorted[k - 1] > 1e-6) gap = Math.min(gap, sorted[k] - sorted[k - 1]);
  if (gap < Infinity) factor = Math.max(factor, Math.min(1, snap / gap));   // never onto each other: they could not be pulled apart again
  if (last - first > 1e-6) factor = Math.min(factor, fromEnd ? pivot / (last - first) : Math.max(0.05, (extent - 0.05 - pivot) / (last - first)));
  return starts.map((s) => pivot + (s - pivot) * factor);
}

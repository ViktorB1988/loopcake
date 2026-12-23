// Several highlighted clips edited together in the Notes view (port of Source/ClipGroup.h): their notes are put into one temporary
// clip that spans them all; edits happen there and writeGroup puts the notes back into the real clips. `src` of a merged note is the
// index (in refs) of the clip it came from. Pure functions, node-testable.
import { growClip } from './note-ops.mjs';

const EPS = 1e-9;
const clipOf = (song, [t, i]) => song.tracks[t]?.clips[i];
const outside = (c, n) => n.start < -EPS || n.start >= c.length - EPS;   // cut off by the clip's end: kept, but not shown

export const validRefs = (song, refs) => refs.filter((r) => clipOf(song, r));

function spans(clips, lo) {
  return clips.map((c) => [c.start - lo, c.start + c.length - lo]).sort((a, b) => a[0] - b[0]);
}

// The merged clip of the members (refs: [[track, clip], ...], at least two valid ones).
export function buildGroup(song, refs) {
  const clips = refs.map((r) => clipOf(song, r)), lo = Math.min(...clips.map((c) => c.start)), hi = Math.max(...clips.map((c) => c.start + c.length));
  const notes = [], hidden = clips.map((c) => c.notes.filter((n) => outside(c, n)));
  clips.forEach((c, k) => { for (const n of c.notes) if (!outside(c, n)) notes.push({ ...n, start: n.start + c.start - lo, src: k }); });
  return { start: lo, length: hi - lo, loop: 0, name: '', notes, hidden, spans: spans(clips, lo) };
}

// True between the member clips: there nothing can be added or dropped.
export const inGap = (merged, rel) => !merged.spans.some(([a, b]) => rel >= a - EPS && rel < b - EPS);

export function gaps(merged) {
  const out = [];
  let reach = 0;
  for (const [a, b] of merged.spans) { if (a > reach + EPS) out.push([reach, a]); reach = Math.max(reach, b); }
  return out;
}

// Writes the merged notes into the member clips of `song` (a draft that may be changed). A note that now lies in another member moves
// over to it; clips grow in whole bars to hold their notes. Updates `merged` (owners and clip extents) so it can be edited further.
export function writeGroup(song, refs, merged, bar) {
  const clips = refs.map((r) => clipOf(song, r));
  const out = clips.map(() => []);
  const holds = (c, at) => at >= c.start - EPS && at < c.start + c.length - EPS;
  for (const n of merged.notes) {
    const at = merged.start + n.start;
    let k = clips[n.src] && holds(clips[n.src], at) ? n.src : clips.findIndex((c) => holds(c, at));
    if (k < 0) {   // in a gap or outside: stays with its own clip, else the nearest one
      const far = clips.map((c) => (at < c.start ? c.start - at : at - (c.start + c.length)));
      k = clips[n.src] ? n.src : far.indexOf(Math.min(...far));
    }
    n.src = k;
    const { src, ...note } = n;
    out[k].push({ ...note, start: at - clips[k].start });
  }
  refs.forEach(([t, i], k) => {
    const c = clips[k], end = out[k].reduce((e, n) => (n.start >= -EPS ? Math.max(e, n.start + n.length) : e), 0);
    c.notes = [...out[k], ...merged.hidden[k].map((n) => ({ ...n }))];   // (not looked for again: an edited note may now lie outside its clip)
    if (end > c.length + EPS) growClip(song.tracks[t].clips, i, end, bar);
  });
  merged.spans = spans(clips, merged.start);
  merged.length = Math.max(...merged.spans.map(([, b]) => b));
}

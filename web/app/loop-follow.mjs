// The loop range of the beat-number menu, looping single notes, and "Follow clip" (as in Source/MainClips.cpp). No DOM: tested by
// web/test_features.mjs.
//
// Looped notes carry a transient `looped` mark in the song. The project file and the engine snapshot never contain it, and copies of
// clips and notes drop it.
import { loopRange } from './record.mjs';

export const noMarks = () => ({ from: -1, to: -1 });

// "Loop starts here" ('from'), "Loop ends here" ('to', the clicked beat included) or "Clear loop range" ('clear'): the new range.
export function markLoop(marks, beat, what) {
  if (what === 'from') return { from: beat, to: marks.to <= beat ? -1 : marks.to };
  if (what === 'to') return { from: marks.from >= beat + 1 ? -1 : marks.from, to: beat + 1 };
  return noMarks();
}
export const marksSet = (m) => m.from >= 0 && m.to > m.from;

const allClips = (song) => song.tracks.flatMap((tr) => tr.clips);

export function clearLooped(song) {
  for (const c of allClips(song)) for (const n of c.notes) delete n.looped;
}
// From the first looped note's start to the last one's end: [lo, hi], or null when none is left (deleted).
export function noteRange(song) {
  let lo = Infinity, hi = -1;
  for (const c of allClips(song))
    for (const n of c.notes)
      if (n.looped) { lo = Math.min(lo, c.start + n.start); hi = Math.max(hi, c.start + n.start + n.length); }
  return hi < 0 ? null : [lo, Math.max(hi, lo + 0.25)];
}
// What the engine plays while notes are looped: a copy with every other note muted. The song itself stays as it is.
export function onlyLooped(song) {
  return { ...song, tracks: song.tracks.map((tr) => ({ ...tr, clips: tr.clips.map((c) => ({ ...c,
    muted: c.notes.some((n) => n.looped) ? false : c.muted, notes: c.notes.map((n) => ({ ...n, muted: !n.looped })) })) })) };
}

// What Loop repeats: looped notes first, then a range set by hand, then the highlighted clips (record.mjs).
export function chosenRange(song, sel, noteLoop, marks) {
  return (noteLoop && noteRange(song)) || (marksSet(marks) ? [marks.from, marks.to] : loopRange(song, sel));
}

// "Follow clip": the clip of track t under `head`, or -1 (a gap, muted clips). Takes overlap: the one already followed, else the one
// shown, while it is still playing; otherwise the one on the lowest lane.
export function playingClip(song, t, head, followed, shown) {
  const tr = song.tracks[t];
  if (!tr) return -1;
  const covers = (i) => {
    const c = tr.clips[i];
    return !!c && head >= c.start && head < c.start + c.length && !c.muted && !tr.laneSet[c.lane]?.muted;
  };
  if (covers(followed)) return followed;
  if (covers(shown)) return shown;
  return tr.clips.reduce((best, c, i) => (covers(i) && (best < 0 || c.lane < tr.clips[best].lane) ? i : best), -1);
}

// The loop range in a ruler: x0..x1 are its ends on screen. With only one end set, one faint beat with its edge.
export function drawLoopBar(ctx, marks, beatToX, top, height, fill, edge) {
  const { from, to } = marks;
  if (from < 0 && to < 0) return;
  const x0 = beatToX(from >= 0 ? from : to - 1), x1 = beatToX(to >= 0 ? to : from + 1), both = from >= 0 && to >= 0;
  ctx.fillStyle = fill(both ? 0.22 : 0.12); ctx.fillRect(x0, top, x1 - x0, height);
  ctx.fillStyle = edge;
  if (both) ctx.fillRect(x0, top + height - 4, x1 - x0, 4);
  if (from >= 0) ctx.fillRect(x0, top, 2, height);
  if (to >= 0) ctx.fillRect(x1 - 2, top, 2, height);
}

// Copy and paste of clips (as copySelectedClip / pasteClip in Source/MainClips.cpp). The clipboard lives outside the songs, so
// clips can be pasted into another tab. No DOM: tested by web/test_clipboard.mjs.
import * as M from '../model.mjs';

// What Ctrl+C keeps of a selection [[t, i], ...]: copies of the clips with their tracks, or null when there is none.
export function copyClips(song, sel) {
  const group = sel.filter(([t, i]) => song.tracks[t]?.clips[i]).map(([t, i]) => [t, M.copyClip(song.tracks[t].clips[i])]);
  return group.length ? group : null;
}

// The tracks of the song copied from, without their clips: what a paste into another project needs for tracks it lacks.
export const copyTracks = (song) => song.tracks.map((tr) => structuredClone({ ...tr, clips: [] }));

// Ctrl+V in another project than the one copied in: the same bar positions, the topmost clip on track `onto` (the highlighted one,
// -1 = none: the same track numbers). Result: { song, placed: [[t, i], ...] } or null.
export function pasteForeign(song, group, sources, onto) {
  const r = group && M.pasteFromProject(song, group, sources, onto);
  if (r) for (const t of new Set(r.placed.map(([t]) => t))) M.tidyTakes(r.song.tracks[t]);   // (the track limit may merge tracks)
  return r;
}

// The status message after a paste.
export function pastedText(song, placed) {
  const [t, i] = placed[0];
  const what = placed.length === 1 ? 'Clip' : placed.length + ' clips';
  return `${what} pasted at bar ${Math.floor(song.tracks[t].clips[i].start / M.barBeats(song) + 1e-9) + 1}`;
}

// Pastes right behind the copied clips (their tracks and lanes), or at `at` = { track, beat, lane } (a right-click on a lane).
// Result: { song, placed: [[t, i], ...] } or null.
export function pasteCopied(song, group, at = null) {
  if (!group) return null;
  if (at) {
    const first = Math.min(...group.map(([t]) => t)), lo = Math.min(...group.map(([, c]) => c.start));
    let s = song; const placed = [];
    for (const [t, c] of group) {
      const track = Math.min(song.tracks.length - 1, at.track + t - first);
      const r = M.pasteClip(s, c, track, at.beat + c.start - lo, group.length > 1 ? c.lane : at.lane);
      if (r) { s = r.song; placed.push([r.track, r.clip]); }
    }
    return placed.length ? { song: s, placed } : null;
  }
  const inSong = group.map(([t, c]) => [Math.min(t, song.tracks.length - 1), c]);   // (the copied track may be gone)
  if (inSong.length === 1) {
    const [t, c] = inSong[0];
    const r = M.pasteClip(song, c, t, c.start + c.length, c.lane);
    return r ? { song: r.song, placed: [[r.track, r.clip]] } : null;
  }
  const r = M.pasteClips(song, inSong, Math.max(...inSong.map(([, c]) => c.start + c.length)));
  if (r) for (const t of new Set(r.placed.map(([t]) => t))) M.tidyTakes(r.song.tracks[t]);   // (tracks merged above may collide on a lane)
  return r;
}

// Ctrl+V while the position bar is held: the clips land where it is, the topmost one on track `armed` (-1: none highlighted),
// and the clips that are there give way. `sources`: the other project's tracks, null when the clips were copied in this one.
// Result: { song, placed } or null.
export function pasteAtHeld(song, group, beat, armed, sources = null) {
  if (!group) return null;
  beat = Math.max(0, Math.round(beat * 4) / 4);
  const top = Math.min(...group.map(([t]) => t)), lo = Math.min(...group.map(([, c]) => c.start)), valid = (t) => t >= 0 && t < song.tracks.length;
  if (sources) {
    const moved = group.map(([t, c]) => [t, { ...c, start: c.start + beat - lo }]);
    const room = M.makeRoom(song, moved.map(([t, c]) => [t + (valid(armed) ? armed - top : 0), c]));
    return pasteForeign(room, moved, sources, armed);
  }
  const single = group.length === 1, lane = group[0][1].lane;
  const track = valid(armed) ? armed : valid(top) ? top : 0, at = { track, beat, lane: track === top ? lane : 0 };
  const room = M.makeRoom(song, group.map(([t, c]) => [Math.min(song.tracks.length - 1, track + t - top), { ...c, start: beat + c.start - lo, lane: single ? at.lane : c.lane }]));
  return pasteCopied(room, group, at);
}

// The other clips of the track that play at the same time as clip i ("keep only this take" removes them).
export function otherTakes(song, t, i) {
  const clips = song.tracks[t]?.clips ?? [], c = clips[i];
  return c ? clips.flatMap((o, j) => (j !== i && M.clipsOverlap(o, c) ? [[t, j]] : [])) : [];
}

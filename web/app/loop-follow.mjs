// The loop range of the beat-number menu, looping single notes, and "Follow clip" (as in Source/MainClips.cpp). No DOM: tested by
// web/test_features.mjs.
//
// Looped notes carry a transient `looped` mark in the song. The project file and the engine snapshot never contain it, and copies of
// clips and notes drop it.
import { loopRange } from './record.mjs';
import * as M from '../model.mjs';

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
export function chosenRange(song, sel, noteLoop, marks, scoped = false) {
  return (noteLoop && noteRange(song)) || (marksSet(marks) ? [marks.from, marks.to] : loopRange(song, sel, scoped));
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

// ---- which clips the Loop button holds (MainClips.cpp: followLoopClips, trackForLoop, toggleLoop, loopButtonLit).
// With Loop on it keeps its clips when the highlight changes and follows them through edits. Set on a whole track (lane -1) or
// one take lane it repeats whatever that holds; the track is marked with `loopTag` (not saved) in every state of its history.
// `ui` = { sel: highlighted clips, armed: highlighted track (-1: none), headerPicked: the last click was on a track's header,
// pickedLane: the take lane last clicked }.
const byClip = (a, b) => a[0] - b[0] || a[1] - b[1];
const sorted = (song, sel) => sel.filter(([t, i]) => song.tracks[t]?.clips[i]).map((p) => [...p]).sort(byClip);
const sameList = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const has = (list, [t, i]) => list.some(([a, b]) => a === t && b === i);

export class LoopClips {
  on = false;
  clips = [];   // what Loop repeats (without Loop: the highlighted clips)
  tag = 0; lane = -1; lastTag = 0;   // set on a whole track or lane (tag 0: not)
  marks = []; marked = null; tab = null;

  trackOf(song) { return this.tag ? song.tracks.findIndex((t) => t.loopTag === this.tag) : -1; }

  // Keeps `clips` on the same clips while Loop is on, whatever happens to their numbers. `tab`: the open project.
  follow(song, tab, sel) {
    if (!this.on) this.clips = sorted(song, sel);
    if (this.tag) {
      const t = this.trackOf(song);
      if (this.on && t >= 0) {
        this.clips = M.clipsOfLane(song, t, this.lane);
        this.marks = []; this.marked = null; this.tab = tab;
        return;
      }
      this.tag = 0;
      if (this.on && this.tab === tab) { this.on = false; this.clips = []; }   // the looped track is gone
    }
    if (!this.on || this.tab !== tab) {
      if (this.on && this.tab) this.clips = sorted(song, sel);   // (another project: its own clips)
      this.marks = []; this.marked = null;
      this.tab = this.on ? tab : null;
      if (!this.on) return;
    }
    if (!sameList(this.clips, this.marked))   // switched on just now, or other clips were chosen
      this.marks = sorted(song, this.clips).map(([t, i]) => ({ track: t, clip: i, was: song.tracks[t].clips[i] }));
    this.marks = this.marks.filter((m) => M.followClip(song, m));
    this.clips = this.marks.map((m) => [m.track, m.clip]);
    this.marked = this.clips.map((p) => [...p]);
  }

  // Sets these clips (a section's, or the highlighted ones); no longer a whole track or lane.
  choose(clips) { this.tag = 0; this.clips = clips.map((p) => [...p]).sort(byClip); }

  // The track the Loop button means as a whole (-1: none, it goes by the highlighted clips) and the lane of it that is meant.
  trackFor(song, ui) {
    const sel = sorted(song, ui.sel);
    if (ui.armed >= 0 && song.tracks[ui.armed]?.clips.length && (ui.headerPicked || !sel.length)) return ui.armed;
    if (sel.length >= 2 && sameList(sel, M.clipsOfLane(song, sel[0][0]))) return sel[0][0];
    return -1;
  }
  laneFor(song, t, ui) {
    const picked = t === ui.armed && (ui.headerPicked || !sorted(song, ui.sel).length);
    return picked && ui.pickedLane >= 1 && M.clipsOfLane(song, t, ui.pickedLane).length ? ui.pickedLane : -1;
  }

  // "Loop track" / "Loop lane" and the LOOP chip: on for that track or lane, or off when it is on already.
  // `states`: every state of the song's history. Returns 'on', 'off' or null (nothing there to loop).
  toggleScope(song, t, lane, states) {
    if (!song.tracks[t]) return null;
    if (this.on && this.trackOf(song) === t && this.lane === lane) { this.on = false; this.tag = 0; return 'off'; }
    const clips = M.clipsOfLane(song, t, lane);
    if (!clips.length) return null;
    this.tag = ++this.lastTag; this.lane = lane; this.on = true; this.clips = clips;
    const name = song.tracks[t].name;
    for (const s of states) if (s.tracks[t]?.name === name) s.tracks[t].loopTag = this.tag;
    return 'on';
  }

  // The Loop button. `marksOn`: a range set by hand is there. Returns { scope: [t, lane] } when it means a track or lane (the
  // caller then uses toggleScope), else null after changing the state itself.
  press(song, ui, marksOn, noteLoop = false) {
    const whole = this.trackFor(song, ui), lane = whole >= 0 ? this.laneFor(song, whole, ui) : -1;
    const wholeLooped = whole >= 0 && this.on && this.trackOf(song) === whole && this.lane === lane;
    if (lane >= 0 && this.on && this.trackOf(song) === whole && this.lane < 0) {   // a lane of a looped track: only it loses the flag
      const mine = M.clipsOfLane(song, whole, lane);
      this.choose(M.clipsOfLane(song, whole).filter((p) => !has(mine, p)));
      this.on = this.clips.length > 0;
      return null;
    }
    if (whole >= 0 && !wholeLooped && (this.on || !marksOn)) return { scope: [whole, lane] };
    // With Loop on, highlighted clips that have it lose it, and the others keep it. A clip without it gets the loop instead.
    if (!wholeLooped && this.on && !noteLoop && !marksOn && this.clips.length) {
      const wanted = sorted(song, ui.sel), looped = sorted(song, this.clips);
      if (wanted.length && !sameList(wanted, looped)) {
        this.choose(wanted.every((p) => has(looped, p)) ? looped.filter((p) => !has(wanted, p)) : wanted);
        return null;
      }
    }
    this.on = !this.on;
    if (this.on) this.clips = sorted(song, ui.sel);
    else this.tag = 0;
    return null;
  }

  // The Loop button is lit when what is selected has the LOOP flag (or when the loop is not taken from clips at all).
  lit(song, ui, shown) {
    if (!this.on || !shown) return this.on;
    const sel = sorted(song, ui.sel);
    if (ui.armed >= 0 && song.tracks[ui.armed] && (ui.headerPicked || !sel.length))
      return this.trackOf(song) === ui.armed && (this.lane < 0 || this.lane === ui.pickedLane);
    return sel.every((p) => has(this.clips, p));
  }
}

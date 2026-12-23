// Volume lines (automation), as in Source/TimelineComponent.cpp: a track with one lane has one line over its whole height,
// a track with several lanes one per lane. The button in the track header cycles hidden -> shown -> editable.
import * as M from '../model.mjs';
import { C, trackColour } from './palette.mjs';

export const HIDDEN = 0, SHOWN = 1, EDIT = 2;
export const perLane = (v, t) => v.laneCount(t) > 1;
export const lineAt = (v, t, y) => (perLane(v, t) ? v.laneAt(t, y) : -1);   // -1 = the track's own line
export const points = (tr, lane) => (lane < 0 ? tr.volumeAuto : tr.laneAuto[lane] ?? []);
const span = (v, t, lane) => {
  const top = (lane < 0 ? v.trackTop(t) : v.clipTop(t, lane)) + 9;
  return [top, (lane < 0 ? v.trackTop(t) + v.blockH(t) : v.clipTop(t, lane) + v.laneH(t)) - 14];
};
export const yOf = (v, t, lane, value) => { const [top, bot] = span(v, t, lane); return bot - value * (bot - top); };
export const valueAt = (v, t, lane, y) => { const [top, bot] = span(v, t, lane); return Math.min(1, Math.max(0, (bot - y) / Math.max(1, bot - top))); };
export const hitPoint = (v, t, lane, pts, x, y) => pts.findIndex((p) => Math.abs(v.beatToX(p.beat) - x) <= 8 && Math.abs(yOf(v, t, lane, p.value) - y) <= 8);

// The song with the points of one line replaced (lane lines without points at the end are dropped).
export function setPoints(song, t, lane, pts) {
  return M.changeTrack(song, t, (tr) => {
    if (lane < 0) { tr.volumeAuto = pts; return; }
    while (tr.laneAuto.length <= lane) tr.laneAuto.push([]);
    tr.laneAuto[lane] = pts;
    while (tr.laneAuto.length && !tr.laneAuto[tr.laneAuto.length - 1].length) tr.laneAuto.pop();
  });
}

// A new point at beat / value: { pts, at }.
export function addPoint(pts, beat, value) {
  let at = 0;
  while (at < pts.length && pts[at].beat < beat) ++at;
  const out = pts.map((p) => ({ ...p }));
  out.splice(at, 0, { beat, value: Math.fround(value) });
  return { pts: out, at };
}
// Point `k` moved, kept between its neighbours.
export function movePoint(pts, k, beat, value) {
  const out = pts.map((p) => ({ ...p }));
  const lo = k > 0 ? out[k - 1].beat : 0, hi = k + 1 < out.length ? out[k + 1].beat : Infinity;
  out[k] = { beat: Math.min(hi, Math.max(lo, beat)), value: Math.fround(value) };
  return out;
}

export function drawLines(ctx, v, song, modes) {
  song.tracks.forEach((tr, t) => {
    const mode = modes[t] ?? HIDDEN;
    if (mode === HIDDEN || v.isCollapsed(t)) return;
    const col = trackColour(tr), x0 = v.headerW, x1 = v.width;
    const line = (lane, editable, a) => {
      const pts = points(tr, lane);
      ctx.beginPath();
      ctx.moveTo(x0, yOf(v, t, lane, pts.length ? pts[0].value : 1));
      for (const p of pts) ctx.lineTo(v.beatToX(p.beat), yOf(v, t, lane, p.value));
      ctx.lineTo(x1, yOf(v, t, lane, pts.length ? pts[pts.length - 1].value : 1));
      ctx.globalAlpha = editable ? 0.95 : a; ctx.strokeStyle = col; ctx.lineWidth = editable ? 2 : 1.6; ctx.stroke(); ctx.globalAlpha = 1;
      if (editable) for (const p of pts) {
        ctx.beginPath(); ctx.arc(v.beatToX(p.beat), yOf(v, t, lane, p.value), 4.5, 0, 7);
        ctx.fillStyle = col; ctx.fill(); ctx.strokeStyle = C.bg; ctx.lineWidth = 1; ctx.stroke();
      }
    };
    ctx.save(); ctx.beginPath(); ctx.rect(x0, v.trackTop(t), x1 - x0, v.blockH(t)); ctx.clip();
    if (perLane(v, t)) {
      if (tr.volumeAuto.length) line(-1, false, 0.3);
      for (let l = 0; l < v.laneCount(t); ++l) line(l, mode === EDIT, 0.6);
    } else line(-1, mode === EDIT, 0.6);
    ctx.restore();
  });
}

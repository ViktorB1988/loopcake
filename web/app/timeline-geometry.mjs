// Layout and hit testing of the timeline (port of the geometry helpers of Source/TimelineComponent.h). Pure functions of the view state and
// the song: no DOM, so everything here is testable in node. All sizes are CSS pixels.
import { laneCountOf } from '../model.mjs';

export const RULER_H = 28, COLL_H = 31, MIN_HEADER_W = 190, MAX_HEADER_W = 420, SCROLL_W = 12, EDGE_PX = 6;

export class View {
  constructor() {
    this.ppb = 40;            // pixels per beat
    this.viewStart = 0;       // beat at the left edge of the clip area
    this.scrollY = 0;
    this.trackH = 104;        // height of a lane (View > Track height on the desktop: 40..140)
    this.headerW = MIN_HEADER_W;
    this.width = 900; this.height = 420;
    this.song = null;
  }
  get barBeats() { return this.song.timeSigNum * 4 / this.song.timeSigDen; }

  // ---- time <-> x
  beatToX(b) { return this.headerW + (b - this.viewStart) * this.ppb; }
  xToBeat(x) { return this.viewStart + (x - this.headerW) / this.ppb; }
  visibleBeats() { return (this.width - this.headerW - SCROLL_W) / this.ppb; }
  zoomAt(factor, x) {   // keeps the beat under x where it is
    const anchor = this.xToBeat(x);
    this.ppb = Math.min(400, Math.max(1.5, this.ppb * factor));
    this.viewStart = Math.max(0, anchor - (x - this.headerW) / this.ppb);
  }
  // Snap step in beats: a quarter beat when zoomed in, coarser when zoomed out; `bar` (Alt) snaps to bars.
  snapStep(bar = false) { return bar ? this.barBeats : this.ppb >= 18 ? 0.25 : this.ppb >= 6 ? 1 : this.barBeats; }
  snap(beat, bar = false) { const s = this.snapStep(bar); return Math.max(0, Math.round(beat / s) * s); }

  // ---- rows
  isCollapsed(t) { return !!this.song.tracks[t]?.collapsed; }
  laneH(t) { return this.isCollapsed(t) ? COLL_H : this.trackH; }
  laneCount(t) { return this.isCollapsed(t) ? 1 : laneCountOf(this.song.tracks[t]); }
  blockH(t) { return this.laneH(t) * this.laneCount(t); }
  trackTop(t) { let y = RULER_H - this.scrollY; for (let k = 0; k < t; ++k) y += this.blockH(k); return y; }
  clipTop(t, lane) { return this.trackTop(t) + (this.isCollapsed(t) ? 0 : lane) * this.laneH(t); }
  contentHeight() { let h = 0; for (let t = 0; t < this.song.tracks.length; ++t) h += this.blockH(t); return h + 36; }   // (room for "+ Add track")
  maxScrollY() { return Math.max(0, this.contentHeight() - (this.height - RULER_H)); }
  clampScroll() {
    this.scrollY = Math.min(this.maxScrollY(), Math.max(0, this.scrollY));
    this.viewStart = Math.max(0, this.viewStart);
  }
  // Track under y (-1: ruler or below the last track). Returns -2 for the "+ Add track" row.
  trackAt(y) {
    if (y < RULER_H) return -1;
    let top = RULER_H - this.scrollY;
    for (let t = 0; t < this.song.tracks.length; ++t) {
      const h = this.blockH(t);
      if (y >= top && y < top + h) return t;
      top += h;
    }
    return y >= top && y < top + 30 ? -2 : -1;
  }
  laneAt(t, y) {
    if (this.isCollapsed(t)) return 0;
    return Math.max(0, Math.min(this.laneCount(t) - 1, Math.floor((y - this.trackTop(t)) / this.laneH(t))));
  }

  // ---- clips
  clipRect(t, i) {
    const c = this.song.tracks[t].clips[i];
    const x0 = this.beatToX(c.start), x1 = this.beatToX(c.start + c.length);
    const top = this.clipTop(t, c.lane);
    return { x: x0, y: top + 2, w: Math.max(2, x1 - x0), h: this.laneH(t) - 4 };
  }
  // The sliders of a track header: volume and pan side by side, tone and decay below. None on folded tracks.
  paramRects(t) {
    if (this.isCollapsed(t) || this.laneH(t) < 100) return [];
    const top = this.trackTop(t), full = this.headerW - 20;
    return [
      { key: 'volume', x: 10, y: top + 46, w: Math.round(full * 0.62), h: 10, min: 0, max: 1 },
      { key: 'pan', x: 10 + Math.round(full * 0.68), y: top + 46, w: full - Math.round(full * 0.68), h: 10, min: -1, max: 1 },
      { key: 'cutoff', x: 10, y: top + 62, w: full, h: 15, min: 0, max: 1 },
      { key: 'resonance', x: 10, y: top + 81, w: full, h: 15, min: 0, max: 1 },
    ];
  }
  hitParam(x, y) {
    const t = this.trackAt(y);
    const r = t < 0 ? null : this.paramRects(t).find((p) => x >= p.x - 3 && x <= p.x + p.w + 3 && y >= p.y - 2 && y <= p.y + p.h + 2);
    return r ? { t, ...r } : null;
  }
  paramValue(r, x) { return r.min + (r.max - r.min) * Math.min(1, Math.max(0, (x - r.x) / r.w)); }

  // Topmost clip at a point: { t, i } or null
  hitClip(x, y) {
    if (x < this.headerW) return null;
    const t = this.trackAt(y);
    if (t < 0) return null;
    const lane = this.laneAt(t, y);
    const clips = this.song.tracks[t].clips;
    for (let i = clips.length; --i >= 0;) {
      if (!this.isCollapsed(t) && clips[i].lane !== lane) continue;
      const r = this.clipRect(t, i);
      if (x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h) return { t, i };
    }
    return null;
  }
  // 'l' / 'r' when the point is at the clip's left / right edge (the right one wins on very short clips), else ''.
  edgeOf(t, i, x) {
    const r = this.clipRect(t, i);
    if (Math.abs(x - (r.x + r.w)) <= EDGE_PX) return 'r';
    if (Math.abs(x - r.x) <= EDGE_PX) return 'l';
    return '';
  }
  clipsIn(rect) {   // clips touching a rectangle { x0, y0, x1, y1 }: [[t, i], ...]
    const out = [];
    this.song.tracks.forEach((tr, t) => tr.clips.forEach((c, i) => {
      const r = this.clipRect(t, i);
      if (r.x < rect.x1 && r.x + r.w > rect.x0 && r.y < rect.y1 && r.y + r.h > rect.y0) out.push([t, i]);
    }));
    return out;
  }
}

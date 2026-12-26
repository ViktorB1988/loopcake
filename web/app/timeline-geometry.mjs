// Layout and hit testing of the timeline (port of the geometry helpers of Source/TimelineComponent.h). Pure functions of the view state and
// the song: no DOM, so everything here is testable in node. All sizes are CSS pixels.
import { laneCountOf } from '../model.mjs';

export const RULER_H = 40, COLL_H = 31, MIN_HEADER_W = 184, RAIL_W = 56, MAX_HEADER_W = 420, SCROLL_W = 12, EDGE_PX = 6;

export class View {
  constructor() {
    this.ppb = 40;            // pixels per beat
    this.viewStart = 0;       // beat at the left edge of the clip area
    this.scrollY = 0;
    this.baseH = 64;          // the chosen lane height (View > Track height)
    this.trackH = 64;         // height of a lane in use
    this.headerW = MIN_HEADER_W;
    this.width = 900; this.height = 420;
    this.song = null;
    this.rail = false;        // phone: the track headers are a narrow rail with mute and solo
    this.snapFixed = null;    // a chosen grid: beats, 'bar', or null (by zoom)
  }
  setRail(on) { this.rail = on; this.headerW = on ? RAIL_W : MIN_HEADER_W; this.trackH = on ? 76 : this.baseH; }
  get barBeats() { return this.song.timeSigNum * 4 / this.song.timeSigDen; }

  // ---- time <-> x
  // Collapsed sections are squeezed to a block of fixed width: time is "warped" there, and viewStart is in warped beats.
  squeezed() {
    const out = [];
    for (const s of (this.song.sections ?? []).filter((s) => s.collapsed).map((s) => ({ s: s.start, e: s.end })).sort((a, b) => a.s - b.s))
      if (out.length && s.s <= out[out.length - 1].e) out[out.length - 1].e = Math.max(out[out.length - 1].e, s.e); else out.push(s);
    return out;
  }
  blockBeats() { return Math.max(0.5, 70 / this.ppb); }
  warp(b) {
    let out = b; const lc = this.blockBeats();
    for (const r of this.squeezed()) {
      const len = r.e - r.s;
      if (b >= r.e) out -= len - lc;
      else { if (b > r.s) out -= (b - r.s) * (1 - lc / len); break; }
    }
    return out;
  }
  unwarp(w) {
    let removed = 0; const lc = this.blockBeats();
    for (const r of this.squeezed()) {
      const ws = r.s - removed;
      if (w < ws) break;
      if (w <= ws + lc) return r.s + (w - ws) / lc * (r.e - r.s);
      removed += r.e - r.s - lc;
    }
    return w + removed;
  }
  beatToX(b) { return this.headerW + (this.warp(b) - this.viewStart) * this.ppb; }
  xToBeat(x) { return this.unwarp(this.viewStart + (x - this.headerW) / this.ppb); }
  visibleBeats() { return (this.width - this.headerW - SCROLL_W) / this.ppb; }
  zoomAt(factor, x) {   // keeps the beat under x where it is
    const anchor = this.viewStart + (x - this.headerW) / this.ppb;
    this.ppb = Math.min(400, Math.max(1.5, this.ppb * factor));
    this.viewStart = Math.max(0, anchor - (x - this.headerW) / this.ppb);
  }
  // Snap step in beats: a quarter beat when zoomed in, coarser when zoomed out; `bar` (Alt) snaps to bars.
  snapStep(bar = false) {
    if (this.snapFixed !== null) return this.snapFixed === 'bar' || bar ? this.barBeats : this.snapFixed;
    if (bar || this.ppb < 6) return this.barBeats;
    if (this.ppb < 18) return 1;
    let s = 0.25; while (s > 1 / 32 && s * 0.5 * this.ppb >= 10) s *= 0.5;   // finer the closer the zoom, down to 1/32 beat
    return s;
  }
  snap(beat, bar = false) { const s = this.snapStep(bar); return Math.max(0, Math.round(beat / s) * s); }

  // ---- rows
  isCollapsed(t) { return !!this.song.tracks[t]?.collapsed; }
  laneH(t) { return this.isCollapsed(t) ? COLL_H : this.trackH; }
  // (`live` = { t, lanes }: the take being recorded needs a row that no clip has yet)
  laneCount(t) { return this.isCollapsed(t) ? 1 : Math.max(laneCountOf(this.song.tracks[t]), this.live?.t === t ? this.live.lanes : 0); }
  blockH(t) { return this.laneH(t) * this.laneCount(t); }
  // From this lane height on the header rows are spread out; lower lanes keep them close together.
  roomy(t) { return !this.rail && !this.isCollapsed(t) && this.laneH(t) >= 76; }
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
  // How many lanes a dragged clip (on lane `lane`; `group`: with others) moves when dropped on track `t` at y. A folded
  // track has no lanes to aim at: a group keeps its lanes, and so does a clip moved along its own track.
  dropLanes(t, y, lane, dT, group) {
    return this.isCollapsed(t) && (group || !dT) ? 0 : this.laneAt(t, y) - lane;
  }
  laneAt(t, y) {
    if (this.isCollapsed(t)) return 0;
    return Math.max(0, Math.min(this.laneCount(t) - 1, Math.floor((y - this.trackTop(t)) / this.laneH(t))));
  }

  // ---- sections and markers
  // Hidden inside a collapsed section (one block is shown instead).
  inCollapsedSection(t, c) {
    return (this.song.sections ?? []).some((s) => s.collapsed && t >= s.firstTrack && t <= s.lastTrack && c.start < s.end - 1e-9 && c.start + c.length > s.start + 1e-9);
  }
  sectionRect(s) {
    const n = this.song.tracks.length, t0 = Math.max(0, Math.min(n - 1, s.firstTrack)), t1 = Math.max(0, Math.min(n - 1, s.lastTrack));
    const x = this.beatToX(s.start), y = this.trackTop(t0);
    return { x, y, w: this.beatToX(s.end) - x, h: this.trackTop(t1) + this.blockH(t1) - y - 2 };
  }
  sectionLabelRect(s) { const r = this.sectionRect(s); return { x: r.x + 3, y: r.y + r.h - 19, w: 22 + 7 * s.name.length, h: 16 }; }
  // { k, toggle } for the section whose name tab (or collapsed block) is at the point, else null.
  hitSection(x, y) {
    if (x < this.headerW || y < RULER_H) return null;
    const inside = (r) => x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
    for (let k = (this.song.sections ?? []).length; --k >= 0;) {
      const s = this.song.sections[k], tab = this.sectionLabelRect(s);
      if (inside(tab)) return { k, toggle: x < tab.x + 14 };
      if (s.collapsed && inside(this.sectionRect(s))) return { k, toggle: false };
    }
    return null;
  }
  hitMarker(x, y) {   // the flag of a marker in the ruler: its index, or -1
    if (y >= RULER_H || x < this.headerW) return -1;
    return (this.song.markers ?? []).findIndex((m) => { const mx = this.beatToX(m.beat); return x >= mx - 2 && x <= mx + 12 + 7 * m.name.length && y < 20; });
  }

  // ---- clips
  clipRect(t, i) {
    const c = this.song.tracks[t].clips[i];
    const x0 = this.beatToX(c.start), x1 = this.beatToX(c.start + c.length);
    const top = this.clipTop(t, c.lane);
    return { x: x0, y: top, w: Math.max(2, x1 - x0), h: this.laneH(t) - 3 };
  }
  // The controls of a track header, at the places the desktop has them. Lanes below the first have their own button row.
  // `off` = not in the web version yet (drawn greyed out).
  headerRects(t) {
    const top = this.trackTop(t), w = this.headerW, out = [];
    const add = (key, x, y, width, h, more) => out.push({ key, x, y, w: width, h, ...more });
    if (this.rail) {
      if (this.isCollapsed(t)) { add('mute', 30, top + 16, 22, 13); add('solo', 7, top + 16, 20, 13); return out; }
      add('mute', 10, top + 23, 40, 23); add('solo', 10, top + 49, 40, 23);
      for (let l = 1; l < this.laneCount(t); ++l) { const y = this.clipTop(t, l); add('laneMute', 10, y + 20, 40, 24, { lane: l }); add('laneSolo', 10, y + 48, 40, 24, { lane: l }); }
      return out;
    }
    const row = (close, spread) => (this.roomy(t) ? spread : close), y1 = top + row(3, 6), y2 = top + row(21, 29);
    const right = w;   // (the faders lie along the bottom of their rows: the buttons go to the right edge)
    add('solo', right - 50, y1, 18, 16); add('mute', right - 30, y1, 22, 16);
    add('collapse', 2, y1, 18, 16);
    if (this.isCollapsed(t)) return out;
    add('auto', right - 70, y1, 18, 16);
    add('instrument', 10, y2, w - 104, 14);
    add('arp', right - 90, y2, 24, 14); add('arpMore', right - 65, y2, 11, 14);
    add('sound', right - 50, y2, 42, 14);   // opens the Sound view
    for (let l = 1; l < this.laneCount(t); ++l) {
      const y = this.clipTop(t, l);
      add('laneSolo', right - 50, y + row(3, 7), 18, 16, { lane: l }); add('laneMute', right - 30, y + row(3, 7), 22, 16, { lane: l });
      // five buttons from the lane's name to the right edge of M
      const step = w - 27;
      ['Tone', 'ENV', 'Pan', 'FX', 'ARP'].forEach((label, k) => {
        const x0 = 22 + Math.floor(k * step / 5), x1 = 22 + Math.floor((k + 1) * step / 5) - 3;
        add('lane' + label, x0, y + row(22, 32), x1 - x0, 14, { lane: l });
      });
    }
    return out;
  }
  hitHeader(x, y) {
    const t = this.trackAt(y);
    const r = t < 0 ? null : this.headerRects(t).find((p) => x >= p.x && x <= p.x + p.w && y >= p.y && y <= p.y + p.h);
    return r ? { t, ...r } : null;
  }
  // The faders lie along the bottom of their row: the track's and one per lane below the first (not on the phone's rail).
  paramRects(t) {
    if (this.rail || this.isCollapsed(t)) return [];
    const h = this.laneH(t), w = this.headerW, fader = (more) => ({ h: 14, min: 0, max: 1, ...more });
    // (on low rows the track's ends left of ARP, where the name would be)
    const out = [fader({ key: 'volume', x: 7, y: this.trackTop(t) + h - 20, w: h < 56 ? w - 105 : w - 15 })];
    for (let l = 1; l < this.laneCount(t); ++l) out.push(fader({ key: 'laneVolume', lane: l, x: 22, y: this.clipTop(t, l) + h - 20, w: w - 30 }));
    return out;
  }
  hitParam(x, y) {
    if (this.hitHeader(x, y)) return null;   // (a button wins over the margin around a fader)
    const t = this.trackAt(y);
    const r = t < 0 ? null : this.paramRects(t).find((p) => x >= p.x - 4 && x <= p.x + p.w + 4 && y >= p.y - 3 && y <= p.y + p.h + 3);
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
      if (this.inCollapsedSection(t, clips[i])) continue;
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
      if (this.inCollapsedSection(t, c)) return;
      const r = this.clipRect(t, i);
      if (r.x < rect.x1 && r.x + r.w > rect.x0 && r.y < rect.y1 && r.y + r.h > rect.y0) out.push([t, i]);
    }));
    return out;
  }
}

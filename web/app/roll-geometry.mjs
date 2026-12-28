// Layout and hit testing of the piano roll (Notes view). Pure functions of the view state: node-testable. Times are beats relative to the
// clip start; snapping works on song time (the grid is counted from the song's beat 0, like Source/PianoRollComponent.cpp snapAbs).
export const RULER_H = 24, KEY_W = 44, VEL_H = 56, SB = 12, EDGE_PX = 6, MIN_LEN = 1 / 32;
export const MIN_RESIZE = 0.0625;   // the shortest note a resized right edge can make
// Where the grabbed right edge lands (beats from the clip's start): on a grid line counted from the song's start, or on the end
// of another note within `near` beats (also one off the grid). `off`: no grid (Alt).
export function resizedEnd({ wanted, start, clipStart, step, near, ends, off = false }) {
  let end = off ? wanted : Math.round((clipStart + wanted) / step) * step - clipStart, best = near;
  if (!off) for (const other of ends) if (Math.abs(other - wanted) < best) { best = Math.abs(other - wanted); end = other; }
  if (end < start + MIN_RESIZE) end = off ? start + MIN_RESIZE : end + step;
  return end;
}
export const SNAPS = [1, 0.5, 0.25, 0.125], SNAP_NAMES = ['1/4', '1/8', '1/16', '1/32'];
export const isBlack = (p) => [1, 3, 6, 8, 10].includes(((p % 12) + 12) % 12);
const NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
export const pitchName = (p) => NAMES[((p % 12) + 12) % 12] + (Math.floor(p / 12) - 1);

export class RollView {
  constructor() {
    this.ppb = 60; this.viewStart = 0; this.topPitch = 84; this.rowH = 14;
    this.userPpb = null;   // the zoom once one was chosen: it then stays across clips (null: each clip is fitted)
    this.width = 800; this.height = 300; this.snapIndex = 2;
    this.clipStart = 0; this.clipLength = 4;
  }
  get snapStep() { return SNAPS[this.snapIndex]; }
  gridBottom() { return this.height - VEL_H - SB; }
  visibleRows() { return Math.ceil((this.gridBottom() - RULER_H) / this.rowH); }
  beatToX(b) { return KEY_W + (b - this.viewStart) * this.ppb; }
  xToBeat(x) { return this.viewStart + (x - KEY_W) / this.ppb; }
  pitchToY(p) { return RULER_H + (this.topPitch - p) * this.rowH; }
  yToPitch(y) { return this.topPitch - Math.floor((y - RULER_H) / this.rowH); }
  // nearest grid line (song time) for a clip-relative beat; never before the clip start
  snap(rel, off = false) {
    if (off) return rel;
    const s = this.snapStep, abs = Math.round((rel + this.clipStart) / s) * s;
    return abs - this.clipStart;
  }
  clamp() {
    this.topPitch = Math.max(this.visibleRows() - 1, Math.min(127, this.topPitch));
    this.viewStart = Math.max(-1, this.viewStart);
  }
  zoomAt(factor, x) {
    const anchor = this.xToBeat(x);
    this.ppb = Math.min(400, Math.max(8, this.ppb * factor));
    this.viewStart = anchor - (x - KEY_W) / this.ppb;
    this.userPpb = this.ppb;
  }
  noteRect(n) {
    const x = this.beatToX(n.start), y = this.pitchToY(n.pitch);
    return { x, y: y + 1, w: Math.max(3, n.length * this.ppb - 1), h: this.rowH - 2 };
  }
  hitNote(notes, x, y) {
    if (x < KEY_W || y < RULER_H || y > this.gridBottom()) return -1;
    for (let i = notes.length; --i >= 0;) {
      const r = this.noteRect(notes[i]);
      if (x >= r.x - 2 && x <= r.x + r.w + 2 && y >= r.y && y <= r.y + r.h) return i;
    }
    return -1;
  }
  edgeOf(n, x) {
    const r = this.noteRect(n);
    if (Math.abs(x - (r.x + r.w)) <= EDGE_PX) return 'r';
    if (Math.abs(x - r.x) <= EDGE_PX && r.w > 2 * EDGE_PX) return 'l';
    return '';
  }
  // velocity lane: bar rectangle of a note (height follows velocity)
  velBar(n) {
    const top = this.height - VEL_H - SB + 4, h = VEL_H - 8, x = this.beatToX(n.start);
    return { x: x - 3, w: 7, top, h, y: top + h * (1 - n.velocity) };
  }
  hitVel(notes, x, y) {
    if (y < this.height - VEL_H - SB || y > this.height - SB) return -1;
    for (let i = notes.length; --i >= 0;) { const b = this.velBar(notes[i]); if (x >= b.x && x <= b.x + b.w) return i; }
    return -1;
  }
  velAt(y) { const top = this.height - VEL_H - SB + 4, h = VEL_H - 8; return Math.fround(Math.min(1, Math.max(0.01, 1 - (y - top) / h))); }
  notesIn(notes, r) {   // r: { x0, y0, x1, y1 } -> indices
    const out = [];
    notes.forEach((n, i) => { const q = this.noteRect(n); if (q.x < r.x1 && q.x + q.w > r.x0 && q.y < r.y1 && q.y + q.h > r.y0) out.push(i); });
    return out;
  }
  ensureVisible(notes) {   // scroll so that the notes' pitch range is in view
    if (!notes.length) return;
    let hi = 0, lo = 127; for (const n of notes) { hi = Math.max(hi, n.pitch); lo = Math.min(lo, n.pitch); }
    const rows = this.visibleRows();
    if (hi > this.topPitch || lo < this.topPitch - rows + 1) this.topPitch = Math.min(127, Math.round((hi + lo) / 2 + rows / 2));
    this.clamp();
  }
}

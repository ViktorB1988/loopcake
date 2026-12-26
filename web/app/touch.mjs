// Finger input for the timeline and the note editor. The mouse handlers stay as they are; a touch is turned into the same
// drags, plus what a mouse does not have: swipe to scroll, two fingers to zoom, long press for the menu, double tap.
import * as M from '../model.mjs';
import { RULER_H } from './timeline-geometry.mjs';
import { RULER_H as ROLL_RULER, KEY_W, VEL_H, SB } from './roll-geometry.mjs';

export const HOLD_MS = 450;
const SLOP = 8, DOUBLE_MS = 350;
const fake = (e, more) => ({ pointerId: e.pointerId, clientX: e.clientX, clientY: e.clientY, button: 0, shiftKey: false, altKey: false, ...more });

// Fingers on a canvas: one finger is handed to start/drag/end, a second one turns the gesture into a pinch.
class Fingers {
  constructor(view) { this.owner = view; this.pts = new Map(); this.g = null; this.pinch = null; }
  down(e) {
    e.preventDefault();
    if (e.isPrimary) { this.pts.clear(); this.pinch = null; }   // no other finger is down: forget one whose release never came
    this.owner.canvas.setPointerCapture(e.pointerId);
    this.owner.canvas.focus();   // (preventDefault would leave a text field focused)
    this.pts.set(e.pointerId, this.owner.pos(e));
    if (this.pts.size === 2) { this.abort(); this.pinch = this.startPinch(...this.pts.values()); }
    else if (this.pts.size === 1) { const p = this.owner.pos(e); this.g = { id: e.pointerId, x0: p.x, y0: p.y, moved: false, held: false }; this.start(e, p, this.g); }
  }
  move(e) {
    if (!this.pts.has(e.pointerId)) return;
    const p = this.owner.pos(e); this.pts.set(e.pointerId, p);
    if (this.pinch) { if (this.pts.size >= 2) this.doPinch(this.pinch, ...this.pts.values()); return; }
    const g = this.g; if (!g || g.id !== e.pointerId) return;
    if (!g.moved) { if (Math.hypot(p.x - g.x0, p.y - g.y0) < SLOP) return; g.moved = true; clearTimeout(g.timer); }
    this.drag(e, p, g);
  }
  up(e) {
    if (!this.pts.delete(e.pointerId)) return;
    if (this.pinch) { if (!this.pts.size) this.pinch = null; return; }
    const g = this.g; if (!g || g.id !== e.pointerId) return;
    clearTimeout(g.timer); this.g = null; this.end(e, this.owner.pos(e), g);
  }
  cancel(e) { this.pts.delete(e.pointerId); if (!this.pts.size) this.pinch = null; this.abort(); }
  abort() { if (this.g) clearTimeout(this.g.timer); this.g = null; this.owner.cancel(); }
  hold(g, fn) { g.timer = setTimeout(() => { if (this.g !== g || g.moved) return; g.held = true; navigator.vibrate?.(15); fn(); }, HOLD_MS); }
}
const spread = (a, b) => ({ x: (a.x + b.x) / 2, y: (a.y + b.y) / 2, d: Math.max(20, Math.abs(a.x - b.x)) });

export class TimelineTouch extends Fingers {
  start(e, { x, y }, g) {
    const tl = this.owner, v = tl.view, song = tl.app.history.current;
    g.e = fake(e); g.view = v.viewStart; g.scroll = v.scrollY;
    const marker = v.hitMarker(x, y), sec = v.hitSection(x, y);
    const handle = y >= RULER_H ? this.handleAt(x, y) : null;
    if (handle) {
      const c = song.tracks[handle.t].clips[handle.i];
      g.on = 'handle';
      tl.drag = { kind: 'trim', edge: handle.edge, t: handle.t, i: handle.i, song, start: c.start, end: c.start + c.length, moved: false };
      return;
    }
    // an editable volume line takes the finger (add a point, drag it), as it takes the mouse
    if (marker < 0 && !sec && tl.autoDown(g.e, x, y)) { g.on = 'auto'; return; }
    if (marker >= 0) Object.assign(g, { on: 'marker', k: marker });
    else if (sec) Object.assign(g, { on: 'section', sec });
    else if (y < RULER_H) g.on = x < v.headerW ? 'add' : 'ruler';
    else if (x < v.headerW) Object.assign(g, { on: 'header', t: v.trackAt(y), param: v.hitParam(x, y) });
    else { const hit = v.hitClip(x, y); Object.assign(g, hit ? { on: 'clip', hit } : { on: 'empty', t: v.trackAt(y) }); }
    if (!g.param) this.hold(g, () => this.long(g, x, y));   // (a finger resting on the fader stays a fader drag)
  }
  // The large handles of the selected clips: an edge is grabbed from outside, or from just inside it.
  handleAt(x, y) {
    const tl = this.owner, v = tl.view, song = tl.app.history.current;
    for (const [t, i] of tl.sel) {
      if (!song.tracks[t]?.clips[i] || v.inCollapsedSection(t, song.tracks[t].clips[i])) continue;
      const r = v.clipRect(t, i), inside = Math.min(12, r.w / 4);
      if (y < r.y || y > r.y + r.h || x < v.headerW) continue;
      if (x >= r.x + r.w - inside && x <= r.x + r.w + 22) return { t, i, edge: 'r' };
      if (x >= r.x - 22 && x <= r.x + inside) return { t, i, edge: 'l' };
    }
    return null;
  }
  long(g, x, y) {
    const tl = this.owner, v = tl.view, menus = tl.menus, e = g.e;
    if (g.on === 'clip') {
      const { t, i } = g.hit;
      if (!tl.isSel(t, i)) tl.sel = [[t, i]];
      tl.app.selectionChanged?.(); tl.app.clipClicked(t, i); tl.redraw(); menus.clip(e, t, i);
    } else if (g.on === 'empty') { if (g.t >= 0) menus.lane(e, g.t, v.laneAt(g.t, y), v.xToBeat(x)); }
    else if (g.on === 'ruler') menus.ruler(e, v.xToBeat(x));
    else if (g.on === 'marker') menus.marker(e, g.k);
    else if (g.on === 'section') menus.section(e, g.sec.k);
    else if (g.on === 'header' && g.t >= 0) { tl.drag = { kind: 'track', t: g.t, y0: y, to: -1 }; tl.dropLine = v.trackTop(g.t); tl.redraw(); }
  }
  drag(e, { x, y }, g) {
    const tl = this.owner, v = tl.view, song = tl.app.history.current;
    if (!tl.drag) {
      if (g.held) return;   // a long press opened a menu
      if (g.on === 'clip' && tl.isSel(g.hit.t, g.hit.i)) {
        const { t, i } = g.hit;
        tl.drag = { kind: 'move', song, sel: tl.sel.map((p) => [...p]), x0: g.x0, y0: g.y0, beat0: v.xToBeat(g.x0), t, i, moved: false, track0: t };
      } else if (g.on === 'ruler') tl.drag = { kind: 'seek' };
      else if (g.on === 'marker') tl.drag = { kind: 'marker', k: g.k, song, moved: false, x0: g.x0 };
      else if (g.on === 'header' && g.param) tl.drag = { kind: 'param', p: g.param, id: ++tl.drags };
      else tl.drag = { kind: 'pan', x: g.x0, y: g.y0, start: g.view, sy: g.scroll };
    }
    tl.move(e);
  }
  end(e, { x, y }, g) {
    const tl = this.owner, v = tl.view, app = tl.app;
    if (tl.drag) {
      const menu = tl.drag.kind === 'track' && !g.moved;
      tl.up();
      if (menu) tl.menus.track(g.e, g.t);
      app.selectionChanged?.();
      return;
    }
    if (g.held || g.moved) return;
    if (g.on === 'ruler') return app.seek(v.snap(v.xToBeat(x)));
    if (g.on === 'marker') return app.seek(app.history.current.markers[g.k].beat);
    if (g.on === 'add') return app.addTrack();
    if (g.on === 'section') {
      if (g.sec.toggle) return tl.menus.toggleSection(g.sec.k);
      tl.sel = M.clipsInSection(app.history.current, app.history.current.sections[g.sec.k]);
    } else if (g.on === 'header') {
      if (g.t < 0) return;
      if (g.param) {   // a tap sets the level there, a double tap resets it
        const key = 'fader ' + g.param.t + ':' + (g.param.lane ?? 0);
        if (this.last?.key === key && e.timeStamp - this.last.at < DOUBLE_MS) { this.last = null; return tl.resetParam(g.param); }
        this.last = { key, at: e.timeStamp };
        return tl.setParamAt(g.param, x, ++tl.drags);
      }
      if (v.hitHeader(x, y)) return tl.headerDown(x, y);
      app.selectTrack(g.t); return app.trackTapped?.(g.t);
    } else if (g.on === 'clip') {
      const { t, i } = g.hit, key = t + ':' + i;
      if (this.last?.key === key && e.timeStamp - this.last.at < DOUBLE_MS) { this.last = null; tl.sel = [[t, i]]; app.selectionChanged?.(); return app.openRoll(t, i); }
      this.last = { key, at: e.timeStamp };
      // once something is selected, further taps add to the selection (or take a clip out of it)
      tl.sel = tl.isSel(t, i) ? tl.sel.filter(([a, b]) => !(a === t && b === i)) : [...tl.sel, [t, i]];
    } else if (!(g.on === 'empty' && g.t < 0)) tl.sel = [];   // (below the tracks the selection stays)
    app.selectionChanged?.(); tl.redraw();
    if (g.on === 'clip' && tl.isSel(g.hit.t, g.hit.i)) app.clipClicked(g.hit.t, g.hit.i);
  }
  startPinch(a, b) { const v = this.owner.view, s = spread(a, b); return { ...s, ppb: v.ppb, anchor: v.viewStart + (s.x - v.headerW) / v.ppb, scroll: v.scrollY }; }
  doPinch(p, a, b) {
    const tl = this.owner, v = tl.view, s = spread(a, b);
    v.ppb = Math.min(400, Math.max(1.5, p.ppb * s.d / p.d));
    v.viewStart = p.anchor - (s.x - v.headerW) / v.ppb; v.scrollY = p.scroll - (s.y - p.y);
    v.clampScroll(); tl.redraw();
  }
}

// The note editor. `mode` says what one finger does: 'draw', 'select' or 'erase'; two fingers always scroll and zoom.
export class RollTouch extends Fingers {
  constructor(roll) { super(roll); this.mode = 'draw'; }
  start(e, { x, y }, g) {
    const r = this.owner, v = r.view, c = r.clip(r.app.history.current);
    g.e = fake(e); g.pitch = v.topPitch; g.view = v.viewStart;
    if (!c) return;
    const long = () => this.hold(g, () => { r.cancel(); r.menu(x, y, g.e.clientX, g.e.clientY); });   // long press: the menu
    if (y < ROLL_RULER && x >= KEY_W) { g.on = 'seek'; long(); return r.down(g.e); }
    if (y > v.height - VEL_H - SB) { g.on = 'vel'; return r.down(g.e); }
    if (x < KEY_W) { g.on = 'keys'; return; }
    if (r.blank) { g.on = 'empty'; return; }   // (no clip yet: a tap starts one)
    g.k = v.hitNote(c.notes, x, y);
    g.on = this.mode === 'erase' && !r.tools.pick ? 'erase' : g.k >= 0 ? 'note' : 'empty';   // (picking a template erases nothing)
    if (g.on === 'erase') this.erase(x, y);
    else long();
  }
  drag(e, { x, y }, g) {
    const r = this.owner, v = r.view;
    if (!r.isOpen || g.held) return;   // closed by another finger, or a long press opened the menu
    if (g.on === 'seek' || g.on === 'vel') return r.move(e);
    if (g.on === 'erase') return this.erase(x, y);
    if (g.on === 'keys') { v.topPitch = g.pitch + Math.round((y - g.y0) / v.rowH); v.clamp(); return r.redraw(); }
    if (r.tools.pick || r.blank) return;   // a swipe while picking a template (or on a track without a clip) draws nothing
    if (!g.dragging) {
      g.dragging = true;
      if (g.on === 'note') {
        const n = r.clip(r.app.history.current).notes[g.k], box = v.noteRect(n);
        r.down(g.e);
        if (r.drag && g.x0 > box.x + box.w - Math.min(18, box.w / 3)) r.drag.kind = 'resize';   // a finger-sized right edge
      } else if (this.mode === 'select') r.down({ ...g.e, clientX: g.e.clientX, shiftKey: true });
      else {   // draw a note: it starts where the finger went down, dragging sets its length
        const k = r.addNote(g.x0, g.y0, false);
        if (k < 0) return;
        const song = r.preview, n = r.clip(song).notes[k];
        r.sel = [k];
        r.drag = { kind: 'resize', song, k, edge: 'r', x0: g.x0, y0: g.y0, beat0: v.xToBeat(g.x0), pitch0: n.pitch, start0: n.start, moved: true, orig: [{ ...n }], sel: [k] };
      }
    }
    r.move(e);
  }
  end(e, { x, y }, g) {
    const r = this.owner;
    if (g.held) return;
    if (g.on === 'seek' || g.on === 'vel') return r.up();
    if (g.on === 'erase') { const s = r.preview; r.preview = null; if (s) r.commit(s, 'Delete notes'); r.sel = []; return r.redraw(); }
    if (g.dragging) return r.up();
    if (g.moved) return;
    if (g.on === 'keys') return r.app.audition(r.ref.t, r.view.yToPitch(y));
    if (r.tools.pick) { r.tools.pickNote(g.on === 'note' ? g.k : -1); return; }
    if (g.on === 'note') {
      r.sel = this.mode === 'select' ? (r.sel.includes(g.k) ? r.sel.filter((q) => q !== g.k) : [...r.sel, g.k]) : [g.k];
      r.redraw();
    } else if (g.on === 'empty') {
      if (this.mode === 'select') { r.sel = []; r.redraw(); }
      else r.addNote(x, y, true);
    }
  }
  erase(x, y) {
    const r = this.owner, c = r.clip(), k = c ? r.view.hitNote(c.notes, x, y) : -1;
    if (k < 0) return;
    const s = r.withClip(r.song(), (cl) => { cl.notes.splice(k, 1); return true; });
    if (s) { r.preview = s; r.sel = []; r.redraw(); }
  }
  startPinch(a, b) { const v = this.owner.view, s = spread(a, b); return { ...s, ppb: v.ppb, beat: v.xToBeat(s.x), pitch: v.topPitch }; }
  doPinch(p, a, b) {
    const r = this.owner, v = r.view, s = spread(a, b);
    v.ppb = Math.min(400, Math.max(8, p.ppb * s.d / p.d));
    if (v.ppb !== p.ppb) v.userPpb = v.ppb;
    v.viewStart = p.beat - (s.x - KEY_W) / v.ppb; v.topPitch = p.pitch + Math.round((s.y - p.y) / v.rowH);
    v.clamp(); r.redraw();
  }
}

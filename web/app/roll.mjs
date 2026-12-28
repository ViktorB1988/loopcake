// The piano roll (Notes view) for one clip: canvas drawing and note editing. Notes are edited on a copy of the song
// (preview during a drag) and committed to the history on mouse up.
import { uiScale, local, pointIn } from './scale.mjs';
import * as M from '../model.mjs';
import { C, trackColour, pitchColour, alpha, blend } from './palette.mjs';
import { noteLevel } from './highlight.mjs';
import { RollView, RULER_H, KEY_W, VEL_H, SB, MIN_LEN, isBlack, pitchName, resizedEnd, MIN_RESIZE } from './roll-geometry.mjs';
import { RollTouch } from './touch.mjs';
import { RollTools } from './roll-tools.mjs';
import { buildGroup, writeGroup, validRefs, inGap, gaps } from './roll-group.mjs';
import { stretchStarts } from './note-ops.mjs';
import { drawLoopBar } from './loop-follow.mjs';

const ROUND = (ctx, x, y, w, h, r) => { ctx.beginPath(); ctx.roundRect(x, y, w, h, r); };
const f32 = Math.fround;

export class Roll {
  constructor(canvas, app) {
    this.canvas = canvas; this.app = app; this.view = new RollView();
    this.ref = null; this.sel = []; this.drag = null; this.preview = null; this.marquee = null; this.lastLen = 0; this.guides = [];
    this.touch = new RollTouch(this); this.touchUi = false;
    this.tools = new RollTools(this); this.others = 0;   // shown faintly behind: 0 nothing, 1 the track's other clips, 2 also other tracks
    this.attach();
  }
  get isOpen() { return !!this.ref; }
  // A track without any clip (ref.i = -1) shows the empty grid.
  get blank() { return !!this.ref && this.ref.i < 0; }
  // Neither a track nor a clip is selected: the view is empty.
  get nothing() { return !!this.app.nothingSelected?.(); }
  song() { return this.preview ?? this.app.history.current; }
  // The clip being edited. With several highlighted clips (`group`: their [track, clip] pairs) it is the temporary clip that holds all their
  // notes; it is kept per song, so that note numbers stay the same across the roll's own edits.
  clip(song = this.song()) {
    if (!this.ref) return null;
    if (this.blank) {   // stands for the clip a click would start
      if (!song.tracks[this.ref.t]) return undefined;
      const bar = M.barBeats(song);
      return { start: Math.floor(this.app.position() / bar) * bar, length: bar, loop: 0, notes: [] };
    }
    if (!this.group) return song.tracks[this.ref.t]?.clips[this.ref.i];
    let merged = this.merged.get(song);
    if (!merged && validRefs(song, this.group).length === this.group.length) this.merged.set(song, merged = buildGroup(song, this.group));
    return merged;
  }

  open(t, i, members = null, focus = true) {
    this.group = members?.length > 1 && members.some(([a, b]) => a === t && b === i) ? members.map((m) => [...m]) : null;
    this.merged = new WeakMap(); this.expected = null;
    this.ref = { t, i }; this.sel = []; this.preview = null; this.tools.reset(); this.showState();
    const c = this.clip(this.app.history.current); if (!c) return this.close();
    this.sync(true); if (focus) this.canvas.focus(); this.app.rollChanged?.();
  }
  close() { this.ref = null; this.drag = null; this.preview = null; this.tools.reset(); this.app.rollChanged?.(); }
  // call after the song changed (undo, edits elsewhere): closes when the clip is gone
  sync(fit = false) {
    const clips = this.blank && this.app.history.current.tracks[this.ref.t]?.clips;
    if (clips?.length) { this.ref.i = M.defaultClip(clips, this.app.position()); this.app.rollChanged?.(); }   // it has one now
    if (this.group) {
      if (validRefs(this.app.history.current, this.group).length < this.group.length) { this.group = null; this.sel = []; this.app.rollChanged?.(); }
      else if (!fit && this.app.history.current !== this.expected) this.sel = [];   // changed elsewhere (undo ...): the numbers may differ
    }
    if (this.tools.pick && this.app.history.current !== this.expected) this.tools.pick.first = -1;   // (the note picked first may be another one now)
    this.expected = this.app.history.current;
    const c = this.clip(this.app.history.current);
    if (!c) return this.close();
    this.sel = this.sel.filter((k) => k < c.notes.length);
    const v = this.view; v.clipStart = c.start; v.clipLength = c.length;
    if (fit) { v.viewStart = -0.25; v.ppb = v.userPpb ?? Math.max(20, Math.min(120, (v.width - KEY_W - 20) / Math.max(1, c.loop > 0 ? c.loop : c.length))); const main = this.group?.findIndex(([a, b]) => a === this.ref.t && b === this.ref.i); v.ensureVisible(this.group ? c.notes.filter((n) => n.src === main) : c.notes); }
    this.redraw();
  }
  resize() {
    const r = this.canvas.getBoundingClientRect(), dpr = (window.devicePixelRatio || 1) * uiScale;
    const width = local(r.width), height = local(r.height);
    this.canvas.width = Math.round(width * dpr); this.canvas.height = Math.round(height * dpr);
    this.view.width = width; this.view.height = height; this.dpr = dpr; this.view.clamp();
    if (this.ref) this.draw();   // at once: the resized canvas is empty until then
  }
  redraw() { if (!this.queued) { this.queued = true; requestAnimationFrame(() => { this.queued = false; if (this.ref) this.draw(); }); } }

  // "Follow line": scrolls so the position line is in the middle (while it is inside what is being edited), up to the clip's ends.
  followHead() {
    const c = this.ref && this.clip(this.app.history.current), v = this.view;
    if (!c || this.drag) return;
    const rel = this.app.heard() - c.start, visible = (v.width - KEY_W) / v.ppb;
    if (rel < 0 || rel > c.length) return;
    v.viewStart = Math.max(-0.25, Math.min(rel - visible / 2, c.length + 0.25 - visible));   // (the caller redraws)
  }

  // Commits a song made by this view.
  commit(song, label) { this.expected = song; this.app.commit(song, label, true); }

  // ---- drawing --------------------------------------------------------------------------------------------------
  draw() {
    const v = this.view, ctx = this.canvas.getContext('2d'), song = this.song(), c = this.clip(song);
    if (!c) return;
    if (this.nothing) return this.drawNothing(ctx);
    const tr = song.tracks[this.ref.t], col = trackColour(tr), gb = v.gridBottom();
    v.clipStart = c.start; v.clipLength = c.length;
    ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    ctx.fillStyle = C.rollBg; ctx.fillRect(0, 0, v.width, v.height);
    ctx.font = '11px system-ui, sans-serif'; ctx.textBaseline = 'middle';
    const extent = c.loop > 0 ? c.loop : c.length, x0 = v.beatToX(0), x1 = v.beatToX(extent);
    ctx.save(); ctx.beginPath(); ctx.rect(KEY_W, RULER_H, v.width - KEY_W, gb - RULER_H); ctx.clip();
    // rows
    for (let p = v.topPitch, y = RULER_H; y < gb; --p, y += v.rowH) {
      ctx.fillStyle = isBlack(p) ? C.rowBlack : C.rowWhite; ctx.fillRect(KEY_W, y, v.width, v.rowH);
      if (p % 12 === 0) { ctx.fillStyle = alpha(C.gridBar, 0.25); ctx.fillRect(KEY_W, y + v.rowH - 1, v.width, 1); }
    }
    // outside the clip (or the loop pattern): shaded
    ctx.fillStyle = alpha(C.rollBg, 0.6);
    ctx.fillRect(KEY_W, RULER_H, Math.max(0, x0 - KEY_W), gb - RULER_H); ctx.fillRect(x1, RULER_H, v.width, gb - RULER_H);
    if (this.group) { ctx.fillStyle = alpha(C.deep, 0.75); for (const [a, b] of gaps(c)) ctx.fillRect(v.beatToX(a), RULER_H, (b - a) * v.ppb, gb - RULER_H); }
    // grid
    const bb = M.barBeats(song), step = v.snapStep, first = Math.floor(v.viewStart), last = Math.ceil(v.xToBeat(v.width));
    for (let a = Math.floor((v.viewStart + c.start) / step) * step; a <= v.xToBeat(v.width) + c.start; a += step) {
      const rel = a - c.start, x = Math.round(v.beatToX(rel));
      const beat = Math.abs(a - Math.round(a)) < 1e-9, bar = beat && Math.round(a) % bb === 0;
      if (!beat && v.ppb * step < 10) continue;
      ctx.fillStyle = bar ? C.rollBar : beat ? C.control : C.rollSub; ctx.fillRect(x, RULER_H, 1, gb - RULER_H);
    }
    const mark = this.tools.beatMark;
    if (mark !== null) { ctx.fillStyle = alpha(C.accent, 0.25); ctx.fillRect(v.beatToX(mark), RULER_H, v.ppb, gb - RULER_H); }
    if (this.others) this.drawOthers(ctx, song, c);
    // notes (repeats of a looped clip dim)
    if (c.loop > 0) for (let r = 1; r * c.loop < c.length; ++r) for (const n of c.notes) this.drawNote(ctx, { ...n, start: n.start + r * c.loop }, col, false, true);
    const playing = this.app.isPlaying?.(), head = (this.app.heard?.() ?? this.app.position()) - c.start;
    c.notes.forEach((n, k) => {
      // lit while it sounds (with an arpeggiator: when the arpeggiator plays it, then fading)
      const [t, i] = this.group?.[n.src] ?? [this.ref.t, this.ref.i];
      const level = playing && !n.muted && !this.app.silenced?.(n) && song.tracks[t]?.clips[i] ? noteLevel(song, t, i, n.pitch, n.start, n.length, head, this.app.arpLevel) : 0;
      this.drawNote(ctx, n, col, this.sel.includes(k), false, level);
    });
    ctx.strokeStyle = C.playhead; ctx.setLineDash([4, 3]); ctx.lineWidth = 1;
    for (const g of this.guides) { const x = Math.round(v.beatToX(g)) + .5; ctx.beginPath(); ctx.moveTo(x, RULER_H); ctx.lineTo(x, gb); ctx.stroke(); }
    ctx.setLineDash([]);
    if (this.marquee) {
      const m = this.marquee; ctx.fillStyle = alpha(C.accent, 0.15); ctx.strokeStyle = C.accent;
      ctx.fillRect(m.x0, m.y0, m.x1 - m.x0, m.y1 - m.y0); ctx.strokeRect(m.x0 + .5, m.y0 + .5, m.x1 - m.x0, m.y1 - m.y0);
    }
    if (this.tools.pick?.first >= 0 && c.notes[this.tools.pick.first]) {
      const q = v.noteRect(c.notes[this.tools.pick.first]); ctx.strokeStyle = C.accent; ctx.lineWidth = 2; ctx.strokeRect(q.x - 2, q.y - 2, q.w + 4, q.h + 4);
    }
    if (this.tools.hint) { ctx.fillStyle = C.text; ctx.textAlign = 'center'; ctx.fillText(this.tools.hint, (v.width + KEY_W) / 2, RULER_H + 12); ctx.textAlign = 'left'; }
    ctx.restore();
    if (this.blank) {
      const text = 'No clip here yet: click to add a note, or press R to record';
      ctx.font = '13px system-ui, sans-serif';
      const room = v.width - KEY_W - 20, w = Math.min(room, ctx.measureText(text).width + 24), x = KEY_W + (v.width - KEY_W - w) / 2, y = (RULER_H + gb) / 2 - 15;
      ROUND(ctx, x, y, w, 30, 6); ctx.fillStyle = alpha(C.rollBg, 0.92); ctx.fill();
      ctx.fillStyle = C.dim; ctx.textAlign = 'center'; ctx.fillText(text, x + w / 2, y + 16, w - 16); ctx.textAlign = 'left';
      ctx.font = '11px system-ui, sans-serif';
    }
    this.drawKeys(ctx);
    this.drawRuler(ctx, c, bb);
    this.drawVelocity(ctx, c, col);
    // playhead
    const px = v.beatToX(head);
    if (px >= KEY_W && px <= v.width) { ctx.fillStyle = C.playhead; ctx.fillRect(Math.round(px), 0, 2, gb); }
    // horizontal scrollbar hint
    ctx.fillStyle = C.deep; ctx.fillRect(0, v.height - SB, v.width, SB);
    const total = Math.max(extent + 2, v.xToBeat(v.width) + 1), tw = (v.width - KEY_W) * Math.min(1, (v.width - KEY_W) / v.ppb / total);
    ROUND(ctx, KEY_W + (v.width - KEY_W - tw) * Math.max(0, v.viewStart + 1) / Math.max(1e-6, total), v.height - SB + 3, Math.max(20, tw), 6, 3);
    ctx.fillStyle = alpha(C.gridBar, 0.5); ctx.fill();
  }

  // Notes around the clip, faint, to line things up.
  drawOthers(ctx, song, c) {
    const draw = (clip, col) => {
      for (let base = 0; base < clip.length - 1e-9; base += clip.loop > 0 ? clip.loop : clip.length)
        for (const n of clip.notes) {
          const at = base + n.start;
          if (at >= -1e-9 && at < clip.length - 1e-9) this.drawNote(ctx, { ...n, start: clip.start + at - c.start }, col, false, true);
        }
    };
    if (this.others > 1) song.tracks.forEach((tr, t) => { if (t !== this.ref.t) tr.clips.forEach((o, i) => { if (!this.member(t, i)) draw(o, trackColour(tr)); }); });
    const own = song.tracks[this.ref.t];
    own.clips.forEach((o, i) => { if (!this.member(this.ref.t, i)) draw(o, trackColour(own)); });
  }
  member(t, i) { return this.group ? this.group.some(([a, b]) => a === t && b === i) : t === this.ref.t && i === this.ref.i; }
  showState() {   // the toolbar buttons follow the modes
    const $ = (id) => document.getElementById(id);
    $('requal').classList.toggle('on', this.tools.pick?.kind === 'length');
    $('rgaps').classList.toggle('on', this.tools.pick?.kind === 'gap');
    $('rripple').classList.toggle('on', this.tools.ripple);
    $('rothers').classList.toggle('on', this.others > 0);
    $('rothers').textContent = ['Show others: off', 'Show other clips', 'Show clips + tracks'][this.others];
  }

  drawNote(ctx, n, col, sel, ghost, level = 0) {
    const v = this.view, r = v.noteRect(n);
    if (r.x > v.width || r.x + r.w < KEY_W || r.y > v.gridBottom() || r.y + r.h < RULER_H) return;
    ROUND(ctx, r.x, r.y, r.w, r.h, 3);
    const base = pitchColour(n.pitch);
    ctx.fillStyle = blend(base, ghost ? 0.18 : n.muted ? 0.25 : 0.4 + 0.6 * n.velocity, C.playhead, level); ctx.fill();
    if (!ghost) { ctx.strokeStyle = sel ? C.text : alpha(base, 0.9); ctx.lineWidth = sel ? 2 : 1; ctx.stroke(); }
  }

  drawKeys(ctx) {
    const v = this.view, gb = v.gridBottom();
    ctx.save(); ctx.beginPath(); ctx.rect(0, RULER_H, KEY_W, gb - RULER_H); ctx.clip();
    for (let p = v.topPitch, y = RULER_H; y < gb; --p, y += v.rowH) {
      ctx.fillStyle = isBlack(p) ? C.deep : C.panel; ctx.fillRect(0, y, KEY_W, v.rowH - 1);
      // every key is named; the Cs stand out, to find the octaves
      const isC = p % 12 === 0;
      ctx.fillStyle = isC ? C.text : C.dim; ctx.textAlign = 'right';
      ctx.font = `${isC ? 'bold ' : ''}${Math.max(8, Math.min(11, v.rowH - 1))}px system-ui, sans-serif`;
      ctx.fillText(pitchName(p), KEY_W - 4, y + v.rowH / 2);
    }
    ctx.restore(); ctx.textAlign = 'left';
  }

  drawNothing(ctx) {
    const v = this.view;
    ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    ctx.fillStyle = C.rollBg; ctx.fillRect(0, 0, v.width, v.height);
    ctx.fillStyle = C.dim; ctx.font = '14px system-ui, sans-serif'; ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
    ctx.fillText('Select a track or a clip to see its notes', v.width / 2, v.height / 2); ctx.textAlign = 'left';
  }

  drawRuler(ctx, c, bb) {
    const v = this.view;
    ctx.fillStyle = C.rollBg; ctx.fillRect(0, 0, v.width, RULER_H);
    ctx.save(); ctx.beginPath(); ctx.rect(KEY_W, 0, v.width - KEY_W, RULER_H); ctx.clip();
    const first = Math.floor(v.viewStart + c.start), last = Math.ceil(v.xToBeat(v.width) + c.start);
    drawLoopBar(ctx, this.app.loopBar(), (b) => v.beatToX(b - c.start), 0, RULER_H, (a) => alpha(C.accent, a), C.accent);
    for (let b = first; b <= last; ++b) {
      const x = Math.round(v.beatToX(b - c.start)), bar = b % bb === 0;
      ctx.fillStyle = bar ? C.gridBar : C.gridBeat; ctx.fillRect(x, bar ? 4 : 12, 1, RULER_H);
      if (bar || v.ppb >= 36) { ctx.fillStyle = bar ? C.text : C.dim; ctx.fillText(bar ? String(b / bb + 1) : `${Math.floor(b / bb) + 1}.${(b % bb) + 1}`, x + 3, 12); }
    }
    ctx.restore(); ctx.fillStyle = C.edge; ctx.fillRect(0, RULER_H - 1, v.width, 1);
  }

  drawVelocity(ctx, c, col) {
    const v = this.view, top = v.height - VEL_H - SB;
    ctx.fillStyle = C.rollBg; ctx.fillRect(0, top, v.width, VEL_H);
    ctx.fillStyle = C.dim; ctx.textAlign = 'right'; ctx.fillText('velocity', KEY_W - 4, top + VEL_H / 2); ctx.textAlign = 'left';
    ctx.save(); ctx.beginPath(); ctx.rect(KEY_W, top, v.width - KEY_W, VEL_H); ctx.clip();
    c.notes.forEach((n, k) => {
      const b = v.velBar(n);
      ctx.fillStyle = this.sel.includes(k) ? C.text : alpha(pitchColour(n.pitch), n.muted ? 0.3 : 0.9);
      ctx.fillRect(b.x + 2, b.y, 3, b.top + b.h - b.y);
    });
    ctx.restore(); ctx.fillStyle = C.edge; ctx.fillRect(0, top, v.width, 1);
  }

  // ---- editing --------------------------------------------------------------------------------------------------
  // Applies fn(clip) to a copy of the song's clip; returns the new song (or null).
  withClip(song, fn) { return this.edit(song, fn); }
  // fn(clip, clips, index of the clip in clips) on a copy; with several clips the changed notes go back to their clips.
  edit(song, fn) {
    if (!this.group) return M.changeTrack(song, this.ref.t, (tr) => { fn(tr.clips[this.ref.i], tr.clips, this.ref.i); })?.song ?? null;
    const merged = structuredClone(this.clip(song));
    const r = M.changeSong(song, (s) => { fn(merged, [merged], 0); writeGroup(s, this.group, merged, M.barBeats(s)); });
    if (r) this.merged.set(r.song, merged);
    return r?.song ?? null;
  }
  pos(e) { return pointIn(this.canvas, e); }

  attach() {
    const c = this.canvas;
    const finger = (e) => e.pointerType === 'touch';
    c.addEventListener('pointerdown', (e) => { this.touchUi = finger(e); if (this.nothing) return; if (finger(e)) this.touch.down(e); else this.down(e); });
    c.addEventListener('pointermove', (e) => { if (this.nothing) return; if (finger(e)) this.touch.move(e); else this.move(e); });
    c.addEventListener('pointerup', (e) => (finger(e) ? this.touch.up(e) : this.up()));
    c.addEventListener('pointercancel', (e) => (finger(e) ? this.touch.cancel(e) : this.cancel()));
    c.addEventListener('dblclick', (e) => { if (!this.touchUi) this.dbl(e); });
    c.addEventListener('wheel', (e) => this.wheel(e), { passive: false });
    c.addEventListener('contextmenu', (e) => e.preventDefault());
    new ResizeObserver(() => this.resize()).observe(c);
  }

  down(e) {
    if (!this.ref) return;
    const { x, y } = this.pos(e), v = this.view, song = this.app.history.current, c = this.clip(song);
    this.canvas.focus();
    if (e.button === 2) return this.menu(x, y, e.clientX, e.clientY);
    this.canvas.setPointerCapture(e.pointerId);
    if (e.button === 1) {   // middle button: drag the view; a click on a note mutes it
      e.preventDefault();
      this.drag = { kind: 'pan', x0: x, y0: y, start: v.viewStart, top: v.topPitch, note: x >= KEY_W && y >= RULER_H ? v.hitNote(c.notes, x, y) : -1, moved: false };
      return;
    }
    if (y < RULER_H && x >= KEY_W) { this.drag = { kind: 'seek' }; return this.app.seek(c.start + v.snap(v.xToBeat(x), e.altKey)); }
    if (x < KEY_W && y >= RULER_H && y < v.gridBottom()) return this.app.audition(this.ref.t, v.yToPitch(y));   // the keys play the track
    if (this.blank) return this.addNote(x, y, true);
    const vk = v.hitVel(c.notes, x, y);
    if (vk >= 0 || (y > v.height - VEL_H - SB && y < v.height - SB && x >= KEY_W)) {
      if (vk < 0) return;
      if (!this.sel.includes(vk)) this.sel = [vk];
      this.drag = { kind: 'vel', song, k: vk, moved: false }; return this.redraw();
    }
    const k = v.hitNote(c.notes, x, y);
    if (this.tools.pick) return this.tools.pickNote(k);
    if (k < 0) {
      this.drag = { kind: 'marquee', x0: x, y0: y, base: e.shiftKey ? this.sel : [] };
      if (!e.shiftKey) this.sel = [];
      this.marquee = { x0: x, y0: y, x1: x, y1: y }; return this.redraw();
    }
    if (e.shiftKey) { this.sel = this.sel.includes(k) ? this.sel.filter((q) => q !== k) : [...this.sel, k]; return this.redraw(); }
    if (!this.sel.includes(k)) this.sel = [k];
    const edge = v.edgeOf(c.notes[k], x), n = c.notes[k];
    this.lastLen = n.length;
    const stretch = (e.ctrlKey || e.metaKey) && this.sel.length >= 2;
    this.drag = { kind: stretch ? 'stretch' : edge === 'r' ? 'resize' : edge === 'l' ? 'resizeStart' : 'move', song, k, edge, x0: x, y0: y, beat0: v.xToBeat(x), pitch0: n.pitch,
      start0: n.start, moved: false, orig: this.sel.map((q) => ({ ...c.notes[q] })), sel: [...this.sel] };
    this.redraw();
  }

  // Right click or long press at a point of the canvas (page position for the popup).
  menu(x, y, px, py) {
    const c = this.clip(this.app.history.current), v = this.view;
    if (!c || this.blank || this.tools.cancelPick()) return;
    if (y < RULER_H) { if (x >= KEY_W && !this.group) this.tools.rulerMenu(px, py, v.xToBeat(x)); return; }
    const k = v.hitNote(c.notes, x, y);
    if (k >= 0 && !this.sel.includes(k)) { this.sel = [k]; this.redraw(); }
    this.tools.menu(px, py);
  }

  move(e) {
    const { x, y } = this.pos(e), v = this.view, d = this.drag;
    if (!d) { const c = this.clip(); if (c) { const k = v.hitNote(c.notes, x, y); this.canvas.style.cursor = k >= 0 ? (v.edgeOf(c.notes[k], x) ? 'ew-resize' : 'grab') : 'default'; } return; }
    if (d.kind === 'pan') {
      if (!d.moved && Math.hypot(x - d.x0, y - d.y0) < 4) return;
      d.moved = true; v.viewStart = d.start - (x - d.x0) / v.ppb; v.topPitch = d.top + Math.round((y - d.y0) / v.rowH); v.clamp(); return this.redraw();
    }
    if (d.kind === 'seek') return this.app.seek(this.clip().start + v.snap(v.xToBeat(Math.max(KEY_W, x)), e.altKey));
    if (d.kind === 'marquee') {
      this.marquee = { x0: Math.min(d.x0, x), y0: Math.min(d.y0, y), x1: Math.max(d.x0, x), y1: Math.max(d.y0, y) };
      const inside = v.notesIn(this.clip().notes, this.marquee);
      this.sel = [...d.base, ...inside.filter((k) => !d.base.includes(k))]; return this.redraw();
    }
    if (d.kind === 'vel') {
      d.moved = true; const vel = v.velAt(y);
      const s = this.withClip(d.song, (cl) => { for (const k of this.sel) cl.notes[k].velocity = vel; return true; });
      if (s) this.preview = s; return this.redraw();
    }
    if (!d.moved && Math.hypot(x - d.x0, y - d.y0) < 3) return;
    d.moved = true;
    const off = e.altKey, c0 = this.clip(d.song), extent = c0.loop > 0 ? c0.loop : c0.length;
    this.guides = [];
    let s;
    if (d.kind === 'move') {
      let dt = v.snap(d.start0 + (v.xToBeat(x) - d.beat0), off) - d.start0;
      const dp = v.yToPitch(y) - d.pitch0 - (v.yToPitch(d.y0) - d.pitch0);
      const minStart = Math.min(...d.orig.map((n) => n.start)); dt = Math.max(dt, -minStart);
      if (this.group && inGap(c0, d.start0 + dt)) return;   // (nothing can be dropped between the clips)
      const maxPitch = Math.max(...d.orig.map((n) => n.pitch)), minPitch = Math.min(...d.orig.map((n) => n.pitch));
      const dpp = Math.max(-minPitch, Math.min(127 - maxPitch, dp));
      s = this.withClip(d.song, (cl) => { d.sel.forEach((k, j) => { cl.notes[k].start = d.orig[j].start + dt; cl.notes[k].pitch = d.orig[j].pitch + dpp; }); return true; });
      this.guidesFor(d, c0, d.sel.map((k, j) => d.orig[j].start + dt), d.sel.map((k, j) => d.orig[j].start + d.orig[j].length + dt));
    } else if (d.kind === 'stretch') {
      const target = v.snap(d.start0 + (v.xToBeat(x) - d.beat0), off);
      const starts = stretchStarts(d.orig.map((n) => n.start), d.start0, target, v.snapStep, extent);
      s = this.withClip(d.song, (cl) => { d.sel.forEach((k, j) => { cl.notes[k].start = starts[j]; }); return true; });
    } else if (d.kind === 'resize') {
      s = this.withClip(d.song, (cl) => {
        const end0 = d.start0 + d.orig[d.sel.indexOf(d.k)].length;
        const end = resizedEnd({ wanted: end0 + v.xToBeat(x) - d.beat0, start: d.start0, clipStart: c0.start, step: v.snapStep, near: 7 / v.ppb, off,
          ends: c0.notes.filter((_n, k) => !d.sel.includes(k)).map((n) => n.start + n.length) });
        const delta = end - end0;
        d.sel.forEach((k, j) => { cl.notes[k].length = Math.max(MIN_RESIZE, d.orig[j].length + delta); });
        if (this.tools.ripple) {   // the notes behind the one that starts last move along
          const last = d.orig.reduce((a, b) => (b.start > a.start ? b : a)), by = Math.max(MIN_RESIZE, last.length + delta) - last.length;
          cl.notes.forEach((n, k) => { if (!d.sel.includes(k) && c0.notes[k].start >= last.start + last.length - 1e-6) n.start = c0.notes[k].start + by; });
        }
        return true;
      });
    } else {   // resizeStart: the end stays
      s = this.withClip(d.song, (cl) => {
        const j0 = d.sel.indexOf(d.k), end0 = d.orig[j0].start + d.orig[j0].length;
        const ns = Math.min(end0 - MIN_LEN, Math.max(0, v.snap(v.xToBeat(x), off))), delta = ns - d.orig[j0].start;
        d.sel.forEach((k, j) => { const ne = d.orig[j].start + d.orig[j].length, st = Math.min(ne - MIN_LEN, Math.max(0, d.orig[j].start + delta)); cl.notes[k].start = st; cl.notes[k].length = ne - st; });
        return true;
      });
    }
    if (s) this.preview = s;
    this.redraw();
  }
  guidesFor(d, c, starts, ends) {   // dashed lines where a moved note lines up with another note's start or end
    const others = c.notes.filter((_n, k) => !d.sel.includes(k)), g = new Set();
    for (const a of [...starts, ...ends]) for (const o of others) for (const b of [o.start, o.start + o.length]) if (Math.abs(a - b) < 1e-6) g.add(b);
    this.guides = [...g];
  }

  up() {
    const d = this.drag; this.drag = null; this.guides = [];
    if (d?.kind === 'marquee') { this.marquee = null; return this.redraw(); }
    if (d?.kind === 'pan') { if (!d.moved && d.note >= 0) { this.sel = [d.note]; this.tools.mute(); } return this.redraw(); }
    if (d?.moved && this.preview) {
      const s = this.preview; this.preview = null;
      this.commit(s, d.kind === 'vel' ? 'Velocity' : d.kind === 'move' ? 'Move notes' : d.kind === 'stretch' ? 'Stretch notes' : 'Resize notes');
    } else this.preview = null;
    this.redraw();
  }
  cancel() {
    this.drag = null; this.marquee = null; this.preview = null; this.guides = [];
    const n = this.clip()?.notes.length ?? 0; this.sel = this.sel.filter((k) => k < n);   // (a note that was only in the preview)
    this.redraw();
  }

  dbl(e) {   // double click on empty space: a new note of the last used length
    if (e.button !== 0 || this.tools.pick || this.nothing) return;
    const { x, y } = this.pos(e), c = this.clip(this.app.history.current);
    if (c && this.view.hitNote(c.notes, x, y) < 0) this.addNote(x, y, true);
  }
  // A new note at a point; `commit` = at once, else only as the preview. Returns its index or -1.
  addNote(x, y, commit) {
    const v = this.view, c = this.clip(this.app.history.current);
    if (!c || x < KEY_W || y < RULER_H || y > v.gridBottom()) return -1;
    if (this.blank) return commit ? this.startClip(x, y) : -1;
    const extent = c.loop > 0 ? c.loop : c.length, start = Math.max(0, Math.floor((v.xToBeat(x) + c.start) / v.snapStep + 1e-9) * v.snapStep - c.start);
    if (start >= extent || (this.group && inGap(c, start))) return -1;
    const len = Math.min(this.lastLen || v.snapStep, extent - start), pitch = Math.max(0, Math.min(127, v.yToPitch(y)));
    const s = this.withClip(this.app.history.current, (cl) => { cl.notes.push(M.newNote(start, len, pitch, f32(0.8))); return true; });
    if (!s) return -1;
    const k = this.clip(s).notes.length - 1;
    if (commit) { this.commit(s, 'Add note'); this.sel = [k]; this.redraw(); } else this.preview = s;
    return k;
  }

  // The first note on a track without a clip: makes the clip too (one undo step). The view stays where the click was.
  startClip(x, y) {
    const v = this.view, t = this.ref.t, pitch = v.yToPitch(y);
    if (this.app.locked()) return -1;
    const r = M.startClipWithNote(this.app.history.current, t, this.app.position(), v.xToBeat(x), v.snapStep, pitch);
    if (!r) return -1;
    this.ref.i = r.clip;
    this.commit(r.song, 'Add note');
    this.sel = [0];
    this.app.clipStarted(t, r.clip);
    this.app.audition(t, pitch);
    this.redraw();
    return 0;
  }

  wheel(e) {
    e.preventDefault();
    const { x } = this.pos(e), v = this.view;
    if (e.ctrlKey || e.metaKey) v.zoomAt(Math.exp(-e.deltaY * 0.0025), x);
    else if (e.shiftKey || Math.abs(e.deltaX) > Math.abs(e.deltaY)) v.viewStart += (e.deltaX || e.deltaY) / v.ppb;
    else v.topPitch -= Math.sign(e.deltaY) * Math.max(1, Math.round(Math.abs(e.deltaY) / v.rowH));
    v.clamp(); this.redraw();
  }

  // Keyboard commands; true when used.
  key(e) {
    if (!this.ref) return false;
    const song = this.app.history.current, c = this.clip(song), k = e.key.toLowerCase(), ctrl = e.ctrlKey || e.metaKey, v = this.view;
    if (!c) return false;
    if (this.blank || this.nothing) { if (k === 'escape') this.close(); return k === 'escape'; }   // (nothing to work on: the keys go to the clips)
    const sel = this.sel.filter((q) => q < c.notes.length), all = ctrl && k === 'a';
    const apply = (label, fn) => { const s = this.withClip(song, fn); if (!s) return false; if (JSON.stringify(this.clip(s).notes) === JSON.stringify(c.notes)) return true; this.commit(s, label); return true; };
    if (k === 'escape') { if (!this.tools.cancelPick()) this.close(); return true; }
    if (ctrl && k === 'c') return this.tools.copy();
    if (ctrl && k === 'x') return this.tools.copy(true);
    if (ctrl && k === 'v') return this.tools.paste();
    if (!ctrl && k === 'g') { this.tools.startPick('gap'); return true; }
    if (!ctrl && k === 'l') { this.tools.startPick('length'); return true; }
    if (all) { this.sel = c.notes.map((_n, q) => q); this.redraw(); return true; }
    if (!sel.length && k !== 'q') return false;
    const extent = c.loop > 0 ? c.loop : c.length;
    if (k === 'delete' || k === 'backspace') return this.tools.remove();
    if (k === 'arrowup' || k === 'arrowdown') {
      const d = (k === 'arrowup' ? 1 : -1) * (e.shiftKey ? 12 : 1);
      if (sel.some((q) => c.notes[q].pitch + d < 0 || c.notes[q].pitch + d > 127)) return true;
      return apply('Transpose notes', (cl) => { for (const q of sel) cl.notes[q].pitch += d; return true; });
    }
    if (k === 'arrowleft' || k === 'arrowright') {
      const d = (k === 'arrowright' ? 1 : -1) * v.snapStep;
      if (sel.some((q) => c.notes[q].start + d < 0 || c.notes[q].start + d >= extent)) return true;
      return apply('Nudge notes', (cl) => { for (const q of sel) cl.notes[q].start += d; return true; });
    }
    if (k === '[' || k === ']') {
      const d = (k === ']' ? 1 : -1) * v.snapStep;
      return apply('Note length', (cl) => { for (const q of sel) cl.notes[q].length = Math.max(MIN_LEN, cl.notes[q].length + d); return true; });
    }
    if (k === 'm' && !ctrl) return this.tools.mute();
    if (k === 'q' && !ctrl) {   // quantize the selected notes, or all of them when none is selected
      const which = sel.length ? sel : c.notes.map((_n, q) => q);
      return apply('Quantize', (cl) => {
        for (const q of which) {
          const n = cl.notes[q], s = Math.min(Math.max(0, v.snap(n.start)), Math.max(0, extent - v.snapStep));
          n.start = s; n.length = Math.max(v.snapStep, Math.round(n.length / v.snapStep) * v.snapStep);
        }
        return true;
      });
    }
    return false;
  }
}

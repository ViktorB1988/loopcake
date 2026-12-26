// The step sequencer panel for one clip (as Source/StepSequencer.cpp): canvas drawing and mouse input. The rules are in
// steps-model.mjs. It edits the same notes as the piano roll. A drag works on a copy of the song, committed on release.
import { uiScale, local, pointIn, viewWidth, viewHeight } from './scale.mjs';
import * as M from '../model.mjs';
import * as S from './steps-model.mjs';
import { C, pitchColour, alpha, blend } from './palette.mjs';
import { noteLevel } from './highlight.mjs';

const LABEL_W = 92, RULER_H = 18, HOLD_MS = 350;
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

export class Steps {
  // app: { history, commit(), seek(beat), position(), isPlaying(), locked(), armed, selectedClip(t), selectClip(t, i), audition(t, pitch) }
  // els: { wrap, canvas, title, hint, grid, quantize, clear, less, more, close }
  constructor(els, app) {
    this.els = els; this.canvas = els.canvas; this.app = app;
    this.isOpen = false; this.ref = null; this.sig = '';
    this.gridIndex = 1; this.cellW = 26; this.rowH = 22; this.scrollStep = 0; this.scrollY = 0; this.centre = true;
    this.work = null; this.drag = null; this.selected = null; this.head = -1; this.menu = null;
    this.usedPitch = -1; this.rowUses = 0; this.reveal = false;   // the selected (highlighted) row
    this.attach();
  }
  get unit() { return S.UNITS[this.gridIndex]; }
  song() { return this.work ?? this.app.history.current; }
  track(song = this.song()) { return song.tracks[this.ref?.t]; }
  clip(song = this.song()) { return this.nothing ? null : this.track(song)?.clips[this.ref.i] ?? null; }
  // Neither a track nor a clip is selected: the view is empty.
  get nothing() { return !!this.app.nothingSelected?.(); }

  open() { this.isOpen = true; this.sig = ''; this.els.wrap.style.display = 'flex'; this.resize(); this.follow(); }
  close() { this.cancel(); this.closeMenu(); this.isOpen = false; this.els.wrap.style.display = 'none'; }
  // "Follow clip" moves on to clip i of the track shown; `highlighted`: the tracks' highlight went there too.
  show(t, i, highlighted) {
    this.cancel(); this.closeMenu();
    this.ref = { t, i }; if (highlighted) this.sig = `${t}:${i}`;
    this.selected = null; this.scrollStep = 0; this.centre = true;
    this.head = this.headStep(); this.redraw();
  }
  // Follows the armed track and the highlighted clip (else the clip at the position line). `clicked`: the highlight was set by hand.
  follow(clicked = false) {
    if (!this.isOpen) return;
    const song = this.app.history.current;
    // the song changed under a drag (undo, Delete ...) or an open menu: drop them, or they would act on the old notes
    if (this.work && song !== this.base) this.cancel();
    if (this.menu && song !== this.menuSong) this.closeMenu();
    const t = clamp(this.app.armed >= 0 ? this.app.armed : this.ref?.t ?? 0, 0, song.tracks.length - 1);
    const sel = this.app.selectedClip(t), sig = `${t}:${sel}`;
    const gone = this.ref && this.ref.i >= 0 && !song.tracks[this.ref.t]?.clips[this.ref.i];
    if (clicked && sel >= 0 && this.ref?.i !== sel) this.sig = '';   // (also back from a clip "Follow clip" went to)
    if (!gone && this.ref && this.ref.t === t && sel >= 0 && this.ref.i === sel) this.sig = sig;   // the clip already shown: keep the view
    if (sig !== this.sig || gone) {
      this.cancel(); this.closeMenu(); this.sig = sig;
      this.ref = { t, i: sel >= 0 ? sel : S.defaultClip(song.tracks[t].clips, this.app.position()) };
      this.selected = null; this.scrollStep = 0; this.centre = true;
    } else if (this.ref.i < 0) this.ref.i = S.defaultClip(song.tracks[t].clips, this.app.position());
    this.head = this.headStep();
    this.redraw();
  }

  // ---- geometry -------------------------------------------------------------------------------------------------
  rows() { return S.buildRows(this.song(), this.track(), this.clip()); }
  steps() { return S.stepCount(this.song(), this.clip(), this.unit); }
  stepX(step) { return LABEL_W + (step - this.scrollStep) * this.cellW; }
  rowAt(y) { if (y < RULER_H) return -1; const r = Math.floor((y - RULER_H + this.scrollY) / this.rowH); return r < this.rows().length ? r : -1; }
  stepAt(x) { const s = Math.floor(this.scrollStep + (x - LABEL_W) / this.cellW); return x >= LABEL_W && s >= 0 && s < this.steps() ? s : -1; }
  clampScroll() {
    this.scrollStep = clamp(this.scrollStep, 0, Math.max(0, this.steps() - (this.width - LABEL_W) / this.cellW));
    this.scrollY = clamp(this.scrollY, 0, Math.max(0, this.rows().length * this.rowH - (this.height - RULER_H)));
  }
  clipStart() {
    const c = this.clip(), bar = M.barBeats(this.song());
    return c ? c.start : Math.floor(this.app.position() / bar) * bar;
  }
  headBeat() {   // the playhead in the pattern (-1 = outside)
    if (!this.ref) return -1;
    const c = this.clip();
    let rel = (this.app.heard?.() ?? this.app.position()) - this.clipStart();
    if (c?.loop > 0 && rel >= 0 && rel < c.length) rel %= c.loop;
    return rel >= -1e-9 && rel < S.contentBeats(this.song(), c) - 1e-9 ? Math.max(0, rel) : -1;
  }
  headStep() {   // the column of the playhead (-1 = outside the pattern)
    const beat = this.headBeat();
    return beat < 0 ? -1 : Math.floor(beat / this.unit + 1e-6);
  }
  followHead() {   // "Follow line": the position stays in the middle, up to the ends of the pattern
    const beat = this.headBeat();
    if (beat < 0 || this.drag || !this.width) return;
    const before = this.scrollStep;
    this.scrollStep = Math.round((beat / this.unit - (this.width - LABEL_W) / this.cellW / 2) * this.cellW) / this.cellW;   // whole pixels
    this.clampScroll();
    if (this.scrollStep !== before) this.redraw();
  }
  tick() {   // the position or the transport changed: redraw only when what is shown differs
    if (!this.isOpen) return;
    if (this.app.followsLine()) this.followHead();
    const h = this.headStep();
    // With an arpeggiator a note lights up when the arpeggiator plays it, which can change between two steps.
    let lit = '';
    if (this.app.isPlaying() && this.ref?.i >= 0 && M.arpAffects(this.track(), this.ref.i))
      for (const [k, n] of (this.clip()?.notes ?? []).entries()) { const level = this.noteLevel(n, h); if (level > 0) lit += ` ${k}:${Math.round(level * 8)}`; }
    const shown = `${h}:${this.app.isPlaying()}:${this.clipStart()}:${lit}`;
    if (shown !== this.shown) { this.shown = shown; this.head = h; this.redraw(); }
  }
  // How brightly a note is lit (0..1) with the playhead in column `head`.
  noteLevel(n, head) {
    if (!this.app.isPlaying() || head < 0 || !this.clip() || this.app.silenced?.(n)) return 0;
    return noteLevel(this.song(), this.ref.t, this.ref.i, n.pitch, n.start, n.length, head * this.unit, this.app.arpLevel);
  }

  // ---- the selected row: the last one clicked or edited; the Launchkey's pads follow it, and move it -------------------
  use(pitch) { this.usedPitch = pitch; ++this.rowUses; this.redraw(); }
  showRow(pitch) { if (pitch !== this.usedPitch) { this.usedPitch = pitch; this.reveal = true; this.redraw(); } }

  // ---- drawing --------------------------------------------------------------------------------------------------
  resize() {
    const r = this.canvas.getBoundingClientRect(), dpr = (window.devicePixelRatio || 1) * uiScale;
    const width = local(r.width), height = local(r.height);
    this.canvas.width = Math.round(width * dpr); this.canvas.height = Math.round(height * dpr);
    this.width = width; this.height = height; this.dpr = dpr;
    if (this.isOpen && this.ref) this.draw();   // at once: the resized canvas is empty until then
  }
  redraw() { if (this.isOpen && !this.queued) { this.queued = true; requestAnimationFrame(() => { this.queued = false; if (this.isOpen && this.ref) this.draw(); }); } }

  draw() {
    const ctx = this.canvas.getContext('2d'), song = this.song(), c = this.clip(), tr = this.track();
    if (!tr) return;
    const nothing = this.nothing;
    for (const b of [this.els.quantize, this.els.clear, this.els.less, this.els.more]) b.disabled = nothing;
    if (nothing) return this.drawNothing(ctx);
    const rows = this.rows(), steps = this.steps(), unit = this.unit, W = this.width, H = this.height;
    const perBeat = Math.max(1, Math.round(1 / unit)), bar = M.barBeats(song), start = this.clipStart();
    if (this.centre) {   // on the notes of the clip, else on middle C / the first pads
      const used = (c?.notes ?? []).map((n) => rows.findIndex((r) => S.onRow(r, n.pitch))).filter((r) => r >= 0);
      const middle = used.length ? used.reduce((a, b) => a + b, 0) / used.length : S.isDrums(tr) ? rows.length : rows.findIndex((r) => r.pitch <= 62);
      this.scrollY = (middle + 0.5) * this.rowH - (H - RULER_H) / 2; this.centre = false;
    }
    const chosen = this.usedPitch < 0 ? -1 : rows.findIndex((r) => S.onRow(r, this.usedPitch));
    if (this.reveal && chosen >= 0) this.scrollY = clamp(this.scrollY, (chosen + 1) * this.rowH - (H - RULER_H), chosen * this.rowH);
    this.reveal = false;
    this.clampScroll();
    this.els.title.textContent = `Step sequencer \u00b7 ${tr.name}`;
    this.els.hint.textContent = !c ? 'No clip yet: hold a cell to start one' : c.loop > 0 ? 'looped pattern' : 'Hold a cell to add a step, drag to paint';
    // (shown whole or not at all: it must not crowd the title and the buttons)
    this.els.hint.style.visibility = this.els.hint.scrollWidth > this.els.hint.clientWidth ? 'hidden' : '';
    ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    ctx.fillStyle = C.rollBg; ctx.fillRect(0, 0, W, H);
    ctx.textBaseline = 'middle'; ctx.textAlign = 'left';

    // ruler: bar.beat numbers
    ctx.fillStyle = C.bg; ctx.fillRect(0, 0, W, RULER_H);
    ctx.save(); ctx.beginPath(); ctx.rect(LABEL_W, 0, W - LABEL_W, RULER_H); ctx.clip();
    ctx.font = '10px system-ui, sans-serif';
    for (let st = 0; st < steps; ++st) {
      const x = this.stepX(st), beat = start + st * unit, barNo = Math.floor(beat / bar + 1e-6);
      const isBar = Math.abs(beat - barNo * bar) < 1e-6;
      if (x < LABEL_W - 40 || x > W || (st % perBeat !== 0 && !isBar)) continue;
      ctx.fillStyle = isBar ? C.text : C.dim;
      ctx.fillText(`${barNo + 1}.${Math.floor(beat - barNo * bar + 1e-6) + 1}`, x + 3, RULER_H / 2);
    }
    ctx.restore();

    // grid
    ctx.save(); ctx.beginPath(); ctx.rect(LABEL_W, RULER_H, W - LABEL_W, H - RULER_H); ctx.clip();
    const rowY = (r) => RULER_H + r * this.rowH - this.scrollY;
    rows.forEach((row, r) => {
      const y = rowY(r); if (y + this.rowH < RULER_H || y > H) return;
      ctx.fillStyle = !row.drum && [1, 3, 6, 8, 10].includes(row.pitch % 12) ? C.rowBlack : C.rowWhite; ctx.fillRect(LABEL_W, y, W, this.rowH);
      if (r === chosen) { ctx.fillStyle = alpha(C.accent, 0.14); ctx.fillRect(LABEL_W, y, W, this.rowH); }
      ctx.fillStyle = alpha(C.rollSub, 0.6); ctx.fillRect(LABEL_W, y + this.rowH - 1, W, 1);
    });
    ctx.fillStyle = alpha(C.text, 0.06);   // every other beat is a little lighter
    for (let st = 0; st < steps; ++st) if (Math.floor(st / perBeat) % 2 === 1) ctx.fillRect(this.stepX(st), RULER_H, this.cellW, H - RULER_H);
    for (let st = 0; st <= steps; ++st) {
      const beat = (c ? c.start : 0) + st * unit, isBar = Math.abs(beat / bar - Math.round(beat / bar)) < 1e-6;
      ctx.fillStyle = isBar ? C.rollBar : st % perBeat === 0 ? C.gridBeat : alpha(C.text, 0.07);
      ctx.fillRect(Math.round(this.stepX(st)), RULER_H, 1, H - RULER_H);
    }
    if (this.head >= 0) { ctx.fillStyle = this.recording ? alpha(C.recording, 0.35) : alpha(C.accent, this.app.isPlaying() ? 0.2 : 0.12); ctx.fillRect(this.stepX(this.head), RULER_H, this.cellW, H - RULER_H); }

    const end = S.contentBeats(song, c);
    for (const n of c?.notes ?? []) {
      if (n.start < -1e-9 || n.start >= end - 1e-9) continue;
      const r = rows.findIndex((row) => S.onRow(row, n.pitch)); if (r < 0) continue;
      const x = this.stepX(n.start / unit), y = rowY(r), w = Math.max(this.cellW - 4, (n.length / unit) * this.cellW - 4);
      const inset = 2 + (1 - n.velocity) * 3;   // quieter steps are slimmer
      ctx.fillStyle = blend(pitchColour(n.pitch), n.muted ? 0.3 : 0.35 + 0.65 * n.velocity, C.text, this.noteLevel(n, this.head));
      ctx.beginPath(); ctx.roundRect(x + 2, y + inset, w, this.rowH - 2 * inset, 4); ctx.fill();
      if (this.isSelected(n)) { ctx.strokeStyle = C.text; ctx.lineWidth = 1.5; ctx.beginPath(); ctx.roundRect(x + 1, y + 1, w + 2, this.rowH - 2, 4); ctx.stroke(); }
    }
    ctx.restore();

    // row labels
    ctx.save(); ctx.beginPath(); ctx.rect(0, RULER_H, LABEL_W, H - RULER_H); ctx.clip();
    ctx.fillStyle = C.bg; ctx.fillRect(0, RULER_H, LABEL_W, H - RULER_H);
    ctx.font = '11.5px system-ui, sans-serif';
    rows.forEach((row, r) => {
      const y = rowY(r); if (y + this.rowH < RULER_H || y > H) return;
      if (r === chosen) {
        ctx.fillStyle = alpha(C.accent, 0.35); ctx.fillRect(0, y, LABEL_W, this.rowH);
        ctx.fillStyle = C.accent; ctx.fillRect(0, y, 3, this.rowH);
      }
      ctx.fillStyle = pitchColour(row.pitch); ctx.beginPath(); ctx.roundRect(8, y + 6, 8, this.rowH - 12, 2); ctx.fill();
      ctx.fillStyle = C.text; ctx.fillText(row.label, 22, y + this.rowH / 2);
    });
    ctx.fillStyle = C.edge; ctx.fillRect(LABEL_W - 1, RULER_H, 1, H - RULER_H);
    ctx.restore();
  }

  drawNothing(ctx) {
    this.els.title.textContent = 'Step sequencer'; this.els.hint.textContent = '';
    ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    ctx.fillStyle = C.rollBg; ctx.fillRect(0, 0, this.width, this.height);
    ctx.fillStyle = C.dim; ctx.font = '14px system-ui, sans-serif'; ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
    ctx.fillText('Select a track or a clip to see its steps', this.width / 2, this.height / 2); ctx.textAlign = 'left';
  }

  // ---- editing --------------------------------------------------------------------------------------------------
  isSelected(n) { return !!this.selected && n.pitch === this.selected.pitch && Math.abs(n.start - this.selected.start) < 1e-6; }
  select(n) { this.selected = n ? { pitch: n.pitch, start: n.start } : null; }
  selectedIndex() { return this.clip()?.notes.findIndex((n) => this.isSelected(n)) ?? -1; }
  // Runs fn(clip, song, track) on a copy of the song and commits it when fn says it changed something.
  edit(fn, label = 'Steps') {
    if (!this.ref || this.nothing || this.app.locked()) return false;
    const song = structuredClone(this.app.history.current), tr = song.tracks[this.ref.t], c = tr?.clips[this.ref.i];
    if (!c || !fn(c, song, tr)) return false;
    this.app.commit(song, label, true);
    return true;
  }
  // Adds a step to the working copy; a track without a clip gets a one-bar clip first.
  paint(row, step) {
    const song = this.work, tr = song.tracks[this.ref.t];
    if (this.ref.i < 0) {
      const bar = M.barBeats(song), wanted = Math.floor(this.app.position() / bar) * bar;
      tr.clips.push(M.newClip(M.freeClipStart(tr.clips, wanted, bar, -1, true, 0), bar));
      this.ref.i = tr.clips.length - 1; this.drag.newClip = true;
    }
    const c = tr.clips[this.ref.i];
    if (S.addNote(song, c, row, step, this.unit)) { this.drag.dirty = true; this.select(c.notes[c.notes.length - 1]); }
  }
  deleteSelected() {
    const i = this.selectedIndex();
    if (i < 0) return false;
    const ok = this.edit((c) => { c.notes.splice(i, 1); return true; }, 'Delete step');
    if (ok) this.selected = null;
    return ok;
  }
  key(e) { const k = e.key.toLowerCase(); return (k === 'delete' || k === 'backspace') && this.deleteSelected(); }

  // ---- input ----------------------------------------------------------------------------------------------------
  attach() {
    const c = this.canvas, els = this.els;
    c.addEventListener('pointerdown', (e) => this.down(e));
    c.addEventListener('pointermove', (e) => this.move(e));
    c.addEventListener('pointerup', () => this.up());
    c.addEventListener('pointercancel', () => this.cancel());
    c.addEventListener('dblclick', (e) => this.dbl(e));
    c.addEventListener('wheel', (e) => this.wheel(e), { passive: false });
    c.addEventListener('contextmenu', (e) => e.preventDefault());
    window.addEventListener('pointerdown', (e) => { if (this.menu && !this.menu.contains(e.target)) this.closeMenu(); }, true);
    els.grid.onclick = () => {
      const old = this.unit; this.gridIndex = (this.gridIndex + 1) % S.UNITS.length;
      this.scrollStep *= old / this.unit; this.selected = null; els.grid.textContent = 'Grid ' + S.UNIT_NAMES[this.gridIndex];
      this.head = this.headStep(); this.redraw();
    };
    els.quantize.onclick = () => this.edit((cl, song) => { if (!cl.notes.length) return false; S.quantize(song, cl, this.unit); return true; }, 'Quantize steps');
    els.clear.onclick = () => this.edit((cl) => { if (!cl.notes.length) return false; cl.notes = []; return true; }, 'Clear steps');
    els.less.onclick = () => this.edit((_c, song, tr) => S.changeBars(song, tr.clips, this.ref.i, -1), 'Clip length');
    els.more.onclick = () => this.edit((_c, song, tr) => S.changeBars(song, tr.clips, this.ref.i, 1), 'Clip length');
    new ResizeObserver(() => this.resize()).observe(c);
  }
  pos(e) { return pointIn(this.canvas, e); }

  down(e) {
    if (!this.ref || this.drag || this.nothing) return;
    const { x, y } = this.pos(e);
    this.canvas.setPointerCapture(e.pointerId); this.canvas.focus();
    if (e.button === 1) { e.preventDefault(); this.drag = { kind: 'pan', x, y, step: this.scrollStep, sy: this.scrollY }; return; }
    if (y < RULER_H) { if (x >= LABEL_W && e.button === 0) { this.drag = { kind: 'seek' }; this.seekTo(x); } return; }
    const rows = this.rows(), r = this.rowAt(y), row = rows[r];
    if (!row) return;
    this.use(row.pitch);
    if (x < LABEL_W) {   // a label: hear the pitch; drum pads can be dragged to another row
      if (e.button !== 0) return;
      this.app.audition(this.ref.t, row.pitch);
      if (row.drum && !this.app.locked()) { this.startWork(); this.drag = { kind: 'pad', row: r, y, moving: false }; }
      return;
    }
    const step = this.stepAt(x), c = this.clip();
    if (step < 0 || this.app.locked()) return;
    const hit = S.findNote(c, row, step, this.unit);
    if (e.button === 2) { if (hit >= 0) { this.select(c.notes[hit]); this.redraw(); this.showMenu(e); } return; }
    if (e.button !== 0) return;
    this.startWork();
    if (hit >= 0) {
      const n = c.notes[hit];
      this.select(n);
      this.drag = { kind: 'move', index: hit, row: r, step, grab: step - Math.round(n.start / this.unit), dirty: false };
      this.app.audition(this.ref.t, row.pitch);
    } else {   // a short click on an empty step does nothing: holding adds a step, dragging then paints more
      this.selected = null;
      const drag = this.drag = { kind: 'pending', row: r, step, dirty: false };
      drag.timer = setTimeout(() => {
        if (this.drag !== drag) return;
        drag.kind = 'paint'; this.paint(row, step);
        this.app.audition(this.ref.t, row.pitch); this.head = this.headStep(); this.redraw();
      }, HOLD_MS);
    }
    this.redraw();
  }
  startWork() { this.base = this.app.history.current; this.work = structuredClone(this.base); }
  seekTo(x) {
    const step = clamp(Math.round(this.scrollStep + (x - LABEL_W) / this.cellW), 0, this.steps());
    this.app.seek(this.clipStart() + step * this.unit); this.head = this.headStep(); this.redraw();
  }
  move(e) {
    const d = this.drag; if (!d) return;
    const { x, y } = this.pos(e);
    if (d.kind === 'pan') { this.scrollStep = d.step - (x - d.x) / this.cellW; this.scrollY = d.sy - (y - d.y); this.clampScroll(); return this.redraw(); }
    if (d.kind === 'seek') return this.seekTo(x);
    if (d.kind === 'pad') {
      if (!d.moving && Math.abs(y - d.y) <= 6) return;
      d.moving = true;
      const to = clamp(Math.floor((y - RULER_H + this.scrollY) / this.rowH), 0, S.DRUM_PADS - 1);
      if (S.movePad(this.work.tracks[this.ref.t], d.row, to)) { d.row = to; d.dirty = true; this.redraw(); }
      return;
    }
    const r = this.rowAt(y), step = this.stepAt(x);
    if (r === d.row && step === d.step) return;
    if (d.kind === 'pending') { clearTimeout(d.timer); d.kind = 'none'; return; }   // left the cell before the hold: nothing is added
    if (r < 0 || step < 0 || d.kind === 'none') return;
    const row = this.rows()[r];
    if (d.kind === 'paint') { d.row = r; d.step = step; if (S.findNote(this.clip(), row, step, this.unit) < 0) this.use(row.pitch); this.paint(row, step); }
    else if (d.kind === 'move') {
      const c = this.clip();
      if (!S.moveNote(this.work, c, d.index, row, step - d.grab, this.unit)) return;
      this.select(c.notes[d.index]);
      this.use(row.pitch);
      if (r !== d.row) this.app.audition(this.ref.t, row.pitch);
      d.row = r; d.step = step; d.dirty = true;
    }
    this.redraw();
  }
  up() {
    const d = this.drag, work = this.work;
    if (!d) return;
    clearTimeout(d.timer); this.drag = null; this.work = null;
    if (d.newClip && this.app.locked()) this.ref.i = -1;
    if (d.dirty && work && !this.app.locked()) {
      this.app.commit(work, d.kind === 'pad' ? 'Drum pad order' : 'Steps', true);
      if (d.newClip) this.app.selectClip(this.ref.t, this.ref.i);
    }
    this.redraw();
  }
  cancel() {
    if (this.drag) clearTimeout(this.drag.timer);
    if (this.drag?.newClip && this.ref) this.ref.i = -1;
    this.drag = null; this.work = null; this.redraw();
  }

  dbl(e) {   // double click on a step: cycle its loudness
    if (this.nothing) return;
    const { x, y } = this.pos(e), r = this.rowAt(y), step = this.stepAt(x);
    if (r < 0 || step < 0) return;
    const hit = S.findNote(this.clip(), this.rows()[r], step, this.unit);
    if (hit < 0) return;
    const pitch = this.clip().notes[hit].pitch;
    if (this.edit((c) => { c.notes[hit].velocity = S.nextVelocity(c.notes[hit].velocity); return true; }, 'Step loudness')) this.app.audition(this.ref.t, pitch);
  }
  showMenu(e) {
    this.closeMenu();
    const i = this.selectedIndex(); if (i < 0) return;
    const length = this.clip().notes[i].length, box = document.createElement('div');
    box.className = 'menu'; box.style.minWidth = '150px';
    const item = (label, action, enabled = true) => {
      const b = document.createElement('button'); b.type = 'button'; b.textContent = label; b.disabled = !enabled;
      b.onclick = () => { this.closeMenu(); action(); }; box.append(b);
    };
    const line = () => box.append(document.createElement('hr'));
    item('Delete', () => this.deleteSelected()); line();
    for (const [label, v] of [['Soft', S.VELOCITY.soft], ['Normal', S.VELOCITY.normal], ['Loud', S.VELOCITY.loud]])
      item(label, () => this.edit((c) => { c.notes[i].velocity = v; return true; }, 'Step loudness'));
    line();
    for (let parts = 2; parts <= 4; ++parts) item(`Split in ${parts} parts`, () => this.edit((c) => S.splitNote(c, i, parts), 'Split step'), length / parts >= 0.124);
    document.body.append(box); this.menu = box; this.menuSong = this.app.history.current;
    box.style.left = Math.min(local(e.clientX), viewWidth() - box.offsetWidth - 4) + 'px';
    box.style.top = Math.max(0, Math.min(local(e.clientY), viewHeight() - box.offsetHeight - 4)) + 'px';
  }
  closeMenu() { this.menu?.remove(); this.menu = null; }

  wheel(e) {
    e.preventDefault();
    const { x } = this.pos(e), ctrl = e.ctrlKey || e.metaKey;
    if (ctrl && e.shiftKey) {
      const old = this.rowH; this.rowH = clamp(Math.round(old * ((e.deltaY || e.deltaX) < 0 ? 1.15 : 1 / 1.15)), 12, 48);
      this.scrollY *= this.rowH / old;
    } else if (ctrl) {
      const at = this.scrollStep + (x - LABEL_W) / this.cellW;
      this.cellW = clamp(this.cellW * Math.exp(-e.deltaY * 0.0025), 8, 90);
      this.scrollStep = at - (x - LABEL_W) / this.cellW;   // what is under the mouse stays there
    } else if (e.shiftKey || Math.abs(e.deltaX) > Math.abs(e.deltaY)) this.scrollStep += (e.deltaX || e.deltaY) / this.cellW;
    else this.scrollY += e.deltaY;
    this.clampScroll(); this.redraw();
  }
}

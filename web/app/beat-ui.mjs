// The Beat builder (as Source/BeatBuilderPanel.h, DrumEditor.h and MainBeat.cpp): a popup with a drum loop as a grid of
// drums and 16ths and the 16 pads below it. It covers the window, so that the project cannot be touched by mouse while it is
// open, and plays on the second engine. The loop itself is beat-maker.mjs, the drum kit drum-kit.mjs.
import * as M from '../model.mjs';
import { writeSnapshot } from '../snapshot.mjs';
import { C, alpha } from './palette.mjs';
import { pointIn } from './scale.mjs';
import { popupMenu, closePopup, popupOpen } from './popup.mjs';
import { heardBeat } from './highlight.mjs';
import { drawDrumIcon } from './drum-icons.mjs';
import { drumLibrary as kit, SOUND_NAMES, FAMILIES, CONTROLS, plainSound, packTone, applyTone } from './drum-kit.mjs';
import { BEAT_BLUE } from './beat-colour.mjs';
import { BeatMaker, STARTERS, barsOf, putBack, MAX_EDIT_BARS } from './beat-maker.mjs';

const LABEL_W = 128, LANE_H = 46;

const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const button = (textContent, title, onclick, className = '') => el('button', { type: 'button', textContent, title, className, onclick: (e) => { const b = e.currentTarget; onclick(e); b.blur(); } });

export class BeatUi {
  // h: { app, timeline, box, status(text, err), engine() -> promise of the second engine, prepare() (stops what runs and
  //      closes what is open), sampleRate(), offset() (recording latency in s), clickStep(), midiLatency,
  //      keepBeat(sound, id) -> promise of the entry's id (null: not saved), drumsChanged() }
  constructor(h) {
    this.h = h; this.beat = null; this.opening = false; this.engine = null;
    this.playing = false; this.position = 0; this.selected = 0; this.clickOn = true; this.eraseHeld = false;
    this.flash = []; this.editor = null; this.drag = null; this.wheelAt = 0;
    this.build();
    // While the builder is open it has Esc and Ctrl+Z (Space: space-bar.mjs); only the computer keys as a piano work beside it.
    window.addEventListener('keydown', (e) => {
      if (!this.isOpen) return;
      e.stopImmediatePropagation();
      const k = e.key.toLowerCase();
      if (popupOpen()) { if (e.key === 'Escape') { e.preventDefault(); closePopup(); } return; }
      if (e.key === 'Escape') { e.preventDefault(); if (!this.cancelEditor()) this.close(); }
      else if (e.key === 'Enter' && e.target === this.nameInput) { e.preventDefault(); this.saveEditor(); }
      else if ((e.ctrlKey || e.metaKey) && ['z', 'y', 'o', 'l', 's'].includes(k)) { e.preventDefault(); if (k === 'z' && !e.shiftKey && e.target !== this.nameInput) this.undo(); }
    }, true);
  }
  get isOpen() { return !!this.beat; }

  // ---- opening
  // The active drum track's sound, else a new drum track's.
  async open() {
    const song = this.h.app.history.current, tr = song.tracks[this.h.app.armed];
    let sound = tr;
    if (!sound || M.INSTRUMENTS[sound.instrument] !== 'drums') {
      sound = M.newTrack('Drums'); sound.instrument = M.INSTRUMENTS.indexOf('drums');
      [sound.cutoff, sound.resonance] = M.startingTone(sound.instrument);
    }
    await this.show(sound, { title: 'Beat builder', addTip: 'Add to track' });
  }
  // A drum clip of the project: its notes go back into it.
  async editClip(t, i) {
    const song = this.h.app.history.current, tr = song.tracks[t], c = tr?.clips[i];
    if (!c || M.INSTRUMENTS[tr.instrument] !== 'drums') return;
    const bars = barsOf(c, M.barBeats(song));
    if (bars > MAX_EDIT_BARS) return this.h.status('The Beat builder takes up to 8 bars: edit this clip in the Steps view');
    await this.show(tr, { title: 'Edit clip', addTip: 'Put back into the clip', clip: c, bars, target: { t, i } });
  }
  // One of "Beats for inspiration".
  async editBeat(entry) {
    const song = this.h.app.history.current, bars = barsOf(entry.clip, M.barBeats(song));
    if (bars > MAX_EDIT_BARS) return this.h.status('The Beat builder takes up to 8 bars');
    await this.show(entry.sound, { title: 'Edit beat', addTip: 'Add to track', clip: entry.clip, bars, id: entry.id });
  }
  async show(sound, { title, addTip, clip = null, bars = 1, target = null, id = null }) {
    const app = this.h.app;
    if (app.locked()) return this.h.status("Can't open the Beat builder while recording or exporting");
    if (this.beat || this.opening) return;
    this.opening = true;
    try {
      this.h.prepare();
      const engine = await this.h.engine();
      if (!engine) return;
      const song = app.history.current;
      this.engine = engine;
      this.beat = new BeatMaker(sound, { bpm: song.bpm, num: song.timeSigNum, den: song.timeSigDen });
      if (clip) this.beat.load(clip, bars);
      this.target = target; this.editId = id; this.saved = this.beat.changes;
      this.selected = 0; this.drag = null; this.eraseHeld = false; this.clickOn = true; this.flash = [];
      this.titleEl.textContent = title; this.addButton.title = addTip; this.addButton.textContent = addTip;
      engine.onRecorded = (events) => {
        if (!this.beat || !this.playing) return;
        if (this.beat.record(events, { sampleRate: this.h.sampleRate(), offsetSeconds: this.h.offset() })) this.render();
      };
      engine.onStatus = (s) => this.onStatus(s);
      engine.stop(); engine.panic(); engine.setArmed(0); engine.setSoloTrack(-1); engine.setClickStep(this.h.clickStep()); engine.setMidiLatency(this.h.midiLatency);
      kit.apply();
      this.box.style.display = 'flex';
      this.start();
    } finally { this.opening = false; }
  }
  close(ask = true) {
    if (!this.beat) return;
    if (ask && !this.beat.isEmpty && this.beat.changes !== this.saved) {
      const r = this.panel.getBoundingClientRect();
      return popupMenu(r.left + r.width / 3, r.top + r.height / 3,
        ['Close without saving? What you changed will be lost.', ['Discard', () => this.close(false)], ['Keep', () => {}]]);
    }
    closePopup();
    this.keepHit(); this.cancelEditor();
    this.stop();
    const e = this.engine;
    e.onStatus = e.onRecorded = null; e.setLoop(false); e.panic(); e.setArmed(-1);
    this.beat = null; this.eraseHeld = false;
    this.box.style.display = 'none';
  }

  // ---- playing
  // The engine gets the loop, with what is already due of the hits played live.
  publish() { if (this.beat) this.engine.loadSong(writeSnapshot(this.beat.song()), true); }
  start() {
    const e = this.engine;
    this.stop();
    this.publish();
    e.setLoop(true, 0, this.beat.length); e.setMetronome(this.clickOn);
    e.beats = 0; this.position = 0; this.playing = true;
    e.startRecording(0, 0);   // (only so that what is played comes back with its position)
    this.render();
  }
  stop() {
    if (!this.engine) return;
    this.playing = false;
    this.engine.stop(); this.engine.panic();
    this.beat?.stopped();
    this.publish(); this.render();
  }
  togglePlay() { this.playing ? this.stop() : this.start(); }
  onStatus(s) {
    if (!this.beat || !this.playing) return;
    this.position = s.beats;
    if (this.beat.due((s.passes ?? 0) * this.beat.length + s.beats)) this.publish();
    this.drawGrid(); this.lightPads();
  }
  heard() {
    const len = this.beat.length;
    return (heardBeat(this.position, this.engine.outputLatency, this.beat.bpm) + len) % len;
  }
  // A change that is heard at once.
  changed() { this.publish(); this.render(); }
  restartWith(fn) { const was = this.playing; if (was) this.stop(); fn(); if (was) this.start(); else this.changed(); }
  undo() { this.keepHit(); this.beat.undo(); this.changed(); }

  // Live notes (MIDI, computer keys) while it is open.
  midi(status, pitch, velocity, time) {
    this.engine.midi(status, pitch, velocity, time);
    if ((status & 0xf0) === 0x90 && velocity > 0) { this.flashDrum(((pitch - 36) % 16 + 16) % 16); }
  }
  flashDrum(drum) { this.flash[drum] = performance.now() + 150; this.lightPads(); setTimeout(() => this.isOpen && this.lightPads(), 170); }
  // A note that is only heard (channel 16) or one that lands in the loop.
  hit(drum, velocity, channel = 0, tone = 0) {
    const v = Math.max(1, Math.min(127, Math.round(velocity * 127)));
    this.engine.midi(0x90 | channel, 36 + drum, v, performance.now(), tone);
    this.engine.midi(0x80 | channel, 36 + drum, 0);
    this.flashDrum(drum);
  }
  audition(drum, velocity = 0.8, tone = 0) { this.hit(drum, velocity, 15, tone); }
  // The drum the editor is open for (-1: closed). Its pad is blue and only tries it out: nothing goes into the loop.
  get editedDrum() { return this.editor ? this.editor.drum : -1; }
  // Pad `place`: plays the drum, or erases it while Func is held.
  pad(place, velocity = 0.8) {
    const drum = kit.drumAt(place);
    this.selected = drum;
    if (drum === this.editedDrum) this.audition(drum, velocity, this.editor.step !== null ? this.beat.tone(drum, this.editor.step) : 0);
    else if (this.eraseHeld) { this.beat.erase(drum); this.changed(); }
    else this.hit(drum, velocity);
    this.render();
  }
  sounding(drum) {
    if ((this.flash[drum] ?? 0) > performance.now()) return true;
    if (!this.playing) return false;
    const now = this.heard();
    return this.beat.hits.some((h) => { const at = this.beat.startOf(h); return h.drum === drum && !h.muted && now >= at && now < at + 0.25; });
  }
  setFeel(knob, v) { this.beat.setFeel(knob, v); this.changed(); }

  // ---- the popup
  build() {
    const box = this.box = this.h.box;
    this.titleEl = el('b');
    this.starterButtons = STARTERS.map((name, k) => button(name, `Start from: ${name}`, () => { this.beat.starter(k); this.changed(); }));
    this.barButtons = [1, 2, 4].map((n) => button(n === 1 ? '1 bar' : `${n} bars`, `A loop of ${n === 1 ? 'one bar' : n + ' bars'}`, () => this.restartWith(() => this.beat.setBars(n))));
    const close = button('\u00d7', 'Close (Esc)', () => this.close(), 'bb-close');
    this.canvas = el('canvas');
    this.editorBox = el('div', { className: 'bb-editor', hidden: true });
    this.wrap = el('div', { className: 'bb-grid' }, this.canvas, this.editorBox);
    this.pads = Array.from({ length: 16 }, (_, i) => {
      const icon = el('canvas', { width: 40, height: 40 }), name = el('span'), b = el('button', { type: 'button', className: 'bb-pad' }, icon, name);
      b.onpointerdown = (e) => this.padDown(i, e);
      b.oncontextmenu = (e) => { e.preventDefault(); this.drumMenu(kit.drumAt(i), e.clientX, e.clientY); };
      return { b, icon, name, shown: '' };
    });
    this.playButton = button('', 'Play (Space)', () => this.togglePlay());
    this.clickButton = button('Click', 'Metronome', () => { this.clickOn = !this.clickOn; this.engine.setMetronome(this.clickOn); this.render(); });
    this.undoButton = button('Undo', 'Undo (Ctrl+Z)', () => this.undo());
    this.sliders = [['Tempo', 40, 240, ' BPM'], ['Swing', 0, 100, ' %'], ['Feel', 0, 100, ' %'], ['Strength', 40, 130, ' %']].map(([name, min, max, unit], k) => {
      const input = el('input', { type: 'range', min, max, step: 1 }), out = el('output');
      input.oninput = () => {
        if (k === 0) { this.beat.bpm = +input.value; out.textContent = input.value + unit; }
        else this.setFeel(k - 1, k === 3 ? (+input.value - 40) / 90 : +input.value / 100);
      };
      input.onchange = () => { if (k === 0) this.restartWith(() => {}); input.blur(); };
      return { input, out, unit, label: el('label', {}, el('span', { textContent: name }), input, out) };
    });
    this.keepButton = button('Save', 'Save to Beats for inspiration', () => this.keep());
    this.addButton = button('Add to track', 'Add to track', () => this.add(), 'bb-add');
    this.panel = el('div', { className: 'bb-box' },
      el('div', { className: 'bb-top' }, this.titleEl, el('span', {}, ...this.starterButtons), el('span', {}, ...this.barButtons), close),
      this.wrap,
      el('small', { textContent: "Pads land in the loop. Volume: drag the bars or wheel on a hit. Right-click a hit for its own sound, a name or pad for the drum's. Drag those to re-order." }),
      el('div', { className: 'bb-pads' }, ...this.pads.map((p) => p.b)),
      el('div', { className: 'bb-bottom' }, this.playButton, this.clickButton, this.undoButton, ...this.sliders.map((s) => s.label), this.keepButton, this.addButton));
    box.replaceChildren(this.panel);
    this.canvas.onpointerdown = (e) => this.down(e);
    this.canvas.onpointermove = (e) => this.move(e);
    this.canvas.onpointerup = () => this.up();
    this.canvas.onpointercancel = () => { this.drag = null; this.drawGrid(); };
    this.canvas.oncontextmenu = (e) => e.preventDefault();
    this.canvas.addEventListener('wheel', (e) => this.wheel(e), { passive: false });
    new ResizeObserver(() => { if (this.isOpen) this.drawGrid(); }).observe(this.canvas);
  }

  render() {
    const b = this.beat;
    if (!b) return;
    if (this.editor && this.editor.step !== null && !b.has(this.editor.drum, this.editor.step)) this.keepHit();   // (the hit is gone)
    this.playButton.textContent = this.playing ? '\u25a0' : '\u25b6'; this.playButton.title = this.playing ? 'Stop (Space)' : 'Play (Space)';
    this.clickButton.classList.toggle('on', this.clickOn);
    this.undoButton.disabled = !b.canUndo;
    this.addButton.disabled = this.keepButton.disabled = b.isEmpty;
    this.barButtons.forEach((x, k) => x.classList.toggle('on', b.bars === [1, 2, 4][k]));
    [b.bpm, b.swing * 100, b.loose * 100, b.strength * 100].forEach((v, k) => {
      const s = this.sliders[k];
      s.input.value = Math.round(v); s.out.textContent = Math.round(v) + s.unit;
    });
    this.drawGrid(); this.lightPads();
  }
  lightPads() {
    if (!this.beat) return;
    this.pads.forEach((p, i) => {
      const drum = kit.drumAt(i), on = this.sounding(drum), edited = drum === this.editedDrum, used = this.beat.hasDrum(drum);
      p.b.classList.toggle('on', on); p.b.classList.toggle('used', used); p.b.classList.toggle('edited', edited);
      const name = kit.name(drum), ink = on || edited ? '#ffffff' : C.text, key = `${kit.sound(drum).base} ${ink}`;
      if (p.name.textContent !== name) p.name.textContent = name;
      if (p.shown !== key) {
        p.shown = key;
        const ctx = p.icon.getContext('2d');
        ctx.clearRect(0, 0, 40, 40); drawDrumIcon(ctx, kit.sound(drum).base, 0, 0, 40, ink);
      }
    });
  }

  // ---- the grid and the volume lane
  area() {
    const w = this.canvas.offsetWidth, h = this.canvas.offsetHeight;
    return { w, h, x: LABEL_W, width: Math.max(1, w - LABEL_W), gridH: Math.max(1, h - LANE_H - 4), lane: h - LANE_H };
  }
  rowAt(y) { return Math.min(15, Math.max(0, Math.floor(y / (this.area().gridH / 16)))); }
  stepAt(x) { const a = this.area(); return Math.min(this.beat.steps - 1, Math.max(0, Math.floor((x - a.x) / (a.width / this.beat.steps)))); }
  drawGrid() {
    const canvas = this.canvas, b = this.beat;
    if (!b || !canvas.offsetWidth) return;
    const a = this.area(), dpr = 2;
    if (canvas.width !== a.w * dpr || canvas.height !== a.h * dpr) { canvas.width = a.w * dpr; canvas.height = a.h * dpr; }
    const ctx = canvas.getContext('2d'), rowH = a.gridH / 16, stepW = a.width / b.steps, d = this.drag;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0); ctx.clearRect(0, 0, a.w, a.h);
    ctx.textBaseline = 'middle'; ctx.textAlign = 'left';
    const cell = (x, y, w, h, style) => { ctx.fillStyle = style; ctx.beginPath(); ctx.roundRect(x, y, Math.max(1, w), Math.max(1, h), 2.5); ctx.fill(); };
    for (let row = 0; row < 16; ++row) {
      const drum = kit.drumAt(row), y = row * rowH, has = b.hasDrum(drum);
      if (d?.kind === 'name' && d.moved && row === d.to) cell(0, y, LABEL_W - 4, rowH, alpha(BEAT_BLUE, 0.35));
      drawDrumIcon(ctx, kit.sound(drum).base, 2, y + 1, Math.min(18, rowH - 2), has ? C.text : C.dim);
      ctx.fillStyle = has ? C.text : C.dim; ctx.font = `${Math.max(9, Math.min(11, rowH - 3))}px system-ui, sans-serif`;
      ctx.save(); ctx.beginPath(); ctx.rect(24, y, LABEL_W - 40, rowH); ctx.clip(); ctx.fillText(kit.name(drum), 24, y + rowH / 2); ctx.restore();
      ctx.fillStyle = alpha(C.dim, 0.7);   // the grip: the names can be dragged into another order
      for (let k = 0; k < 6; ++k) ctx.fillRect(LABEL_W - 12 + (k % 2) * 4, y + rowH / 2 - 4 + Math.floor(k / 2) * 3.5, 2, 2);
      for (let s = 0; s < b.steps; ++s) {
        const x = a.x + s * stepW + 1, w = stepW - 2, v = b.velocity(drum, s), leaving = d?.kind === 'hit' && d.moved && d.drum === drum && d.step === s;
        cell(x, y + 1, w, rowH - 2, v >= 0 ? alpha(BEAT_BLUE, leaving ? 0.15 : 0.3) : C.bg);
        if (v < 0 && Math.floor(s / 4) % 2 === 0) cell(x, y + 1, w, rowH - 2, alpha(C.control, 0.35));
        if (v >= 0) {   // filled as high as it is loud
          cell(x, y + 1 + (rowH - 2) * (1 - v), w, (rowH - 2) * v, alpha(BEAT_BLUE, leaving ? 0.3 : 1));
          if (b.tone(drum, s)) { ctx.fillStyle = '#ffffff'; ctx.beginPath(); ctx.arc(x + w / 2, y + rowH / 2, 2, 0, 7); ctx.fill(); }   // its own sound
          if (this.editor?.drum === drum && this.editor.step === s) { ctx.strokeStyle = C.text; ctx.lineWidth = 2; ctx.strokeRect(x, y + 1, w, rowH - 2); }
        }
        if (d?.kind === 'hit' && d.moved && d.toDrum === drum && d.toStep === s) { cell(x, y + 1, w, rowH - 2, alpha(BEAT_BLUE, 0.6)); ctx.strokeStyle = C.text; ctx.lineWidth = 1.5; ctx.strokeRect(x, y + 1, w, rowH - 2); }
      }
    }
    ctx.fillStyle = C.gridBar;
    for (let s = b.stepsPerBar; s < b.steps; s += b.stepsPerBar) ctx.fillRect(a.x + s * stepW - 1, 0, 2, a.gridH);
    if (this.playing) { ctx.fillStyle = C.playhead; ctx.fillRect(a.x + this.heard() / b.length * a.width - 1, 0, 2, a.gridH); }
    // the volume of the hits of one drum, as bars to drag
    cell(a.x, a.lane, a.width, LANE_H, C.bg);
    ctx.font = '11px system-ui, sans-serif';
    ctx.fillStyle = C.text; ctx.fillText('Volume', 2, a.lane + 13);
    ctx.fillStyle = C.dim; ctx.fillText(kit.name(this.selected), 2, a.lane + 29);
    for (let s = 0; s < b.steps; ++s) {
      const v = b.velocity(this.selected, s);
      if (v >= 0) { ctx.fillStyle = BEAT_BLUE; ctx.fillRect(a.x + s * stepW + 1, a.h - v * (LANE_H - 4), Math.max(2, stepW - 2), v * (LANE_H - 4)); }
    }
  }
  down(e) {
    const { x, y } = pointIn(this.canvas, e), a = this.area(), b = this.beat;
    this.drag = null;
    if (y >= a.lane && x >= a.x) {
      if (e.button) return;
      this.canvas.setPointerCapture(e.pointerId);
      this.drag = { kind: 'volume' }; b.beginVolume(); return this.volumeAt(x, y);
    }
    if (y >= a.gridH) return;
    const row = this.rowAt(y), drum = kit.drumAt(row);
    this.selected = drum;
    if (x >= a.x) {   // a cell: an empty one gets a hit, a hit can be dragged or (let go in place) removed
      const s = this.stepAt(x);
      if (e.button === 2) { if (b.has(drum, s)) this.openHitEditor(drum, s); else this.render(); return; }
      if (e.button) return;
      this.canvas.setPointerCapture(e.pointerId);
      this.keepHit();
      if (!b.has(drum, s)) { b.toggle(drum, s); this.changed(); }
      else { this.drag = { kind: 'hit', drum, step: s, toDrum: drum, toStep: s, x, y, moved: false }; this.render(); }
    } else if (e.button === 2) this.drumMenu(drum, e.clientX, e.clientY);
    else { this.canvas.setPointerCapture(e.pointerId); this.drag = { kind: 'name', from: row, to: row, x, y, moved: false }; this.render(); }
  }
  move(e) {
    const d = this.drag;
    if (!d || !this.beat) return;
    const { x, y } = pointIn(this.canvas, e);
    if (d.kind === 'volume') return this.volumeAt(x, y);
    if (!d.moved && Math.hypot(x - d.x, y - d.y) < 5) return;
    d.moved = true;
    if (d.kind === 'hit') { d.toDrum = kit.drumAt(this.rowAt(y)); d.toStep = this.stepAt(x); }
    else d.to = this.rowAt(y);
    this.drawGrid();
  }
  // A hit pressed and let go without moving is taken away.
  up() {
    const d = this.drag; this.drag = null;
    if (!d || !this.beat) return;
    if (d.kind === 'name') { if (d.moved) this.reorder(d.from, d.to); else this.render(); }
    else if (d.kind === 'hit') {
      if (d.moved) this.beat.move(d.drum, d.step, d.toDrum, d.toStep);
      else if (this.beat.has(d.drum, d.step)) this.beat.toggle(d.drum, d.step);
      this.changed();
    }
  }
  volumeAt(x, y) {
    const a = this.area();
    this.beat.setVelocity(this.selected, this.stepAt(x), (a.h - y) / (LANE_H - 4));
    this.changed();
  }
  wheel(e) {
    const { x, y } = pointIn(this.canvas, e), a = this.area();
    if (x < a.x || y >= a.gridH || !e.deltaY) return;
    e.preventDefault();
    const drum = kit.drumAt(this.rowAt(y)), s = this.stepAt(x), v = this.beat.velocity(drum, s);
    if (v < 0) return;
    const now = performance.now();
    if (now - this.wheelAt > 600 || drum !== this.selected) this.beat.beginVolume();   // one undo step for one go at the wheel
    this.wheelAt = now; this.selected = drum;
    this.beat.setVelocity(drum, s, v + (e.deltaY < 0 ? 0.08 : -0.08));
    this.changed();
  }
  // Pads: pressed they play; dragged onto another pad they change places.
  padDown(i, e) {
    if (e.button) return;
    e.preventDefault();
    this.pad(i);
    const start = { x: e.clientX, y: e.clientY };
    let to = -1;
    const move = (ev) => {
      if (Math.hypot(ev.clientX - start.x, ev.clientY - start.y) < 6) return;
      const at = document.elementFromPoint(ev.clientX, ev.clientY)?.closest('.bb-pad');
      const k = this.pads.findIndex((p) => p.b === at);
      if (k >= 0) to = k;
      this.pads.forEach((p, j) => p.b.classList.toggle('drop', j === to && to !== i));
    };
    const done = (ev) => {
      window.removeEventListener('pointermove', move); window.removeEventListener('pointerup', done); window.removeEventListener('pointercancel', done);
      this.pads.forEach((p) => p.b.classList.remove('drop'));
      if (ev.type === 'pointerup' && to >= 0 && to !== i && this.beat) this.reorder(i, to);
    };
    window.addEventListener('pointermove', move); window.addEventListener('pointerup', done); window.addEventListener('pointercancel', done);
  }
  reorder(from, to) { kit.move(from, to); this.kitChanged(); }
  kitChanged() { this.render(); this.h.drumsChanged(); }

  drumMenu(drum, x, y) {
    this.keepHit(); this.cancelEditor();
    const own = kit.custom(kit.slot[drum]);
    const after = (fn) => () => { if (!this.beat) return; fn(); this.audition(drum); this.kitChanged(); };
    const custom = kit.drums.map((d) => [d.name, after(() => kit.assign(drum, d.id)), { checked: kit.slot[drum] === d.id }]);
    const families = FAMILIES.map(([title, sounds]) => [title, { sub: sounds.map((k) => [SOUND_NAMES[k], after(() => kit.assign(drum, 'b' + k)), { checked: !own && kit.sound(drum).base === k }]) }]);
    popupMenu(x, y, [kit.name(drum),
      ...(own ? [['Change this drum...', () => this.openEditor(drum, false)]] : []),
      ['New drum from this...', () => this.openEditor(drum, true)],
      ['Use another sound', { sub: [...custom, ...(custom.length ? [null] : []), ...families] }],
      [`Back to ${SOUND_NAMES[drum]}`, after(() => kit.assign(drum, '')), { enabled: kit.slot[drum] !== '' }],
      ...(own ? [['Delete this custom drum', after(() => kit.remove(own.id))]] : []),
      null,
      ['Erase from the loop', () => { this.beat.erase(drum); this.changed(); }, { enabled: this.beat.hasDrum(drum) }],
    ]);
  }

  // ---- the editor of a drum, or of one hit's own sound
  openEditor(drum, makeNew) {
    this.keepHit();
    const own = kit.custom(kit.slot[drum]), name = kit.name(drum), change = !!own && !makeNew;
    this.editor = { drum, step: null, asNew: makeNew && !!own };
    this.selected = drum;
    this.buildEditor(change ? 'Change ' + name : 'New drum from ' + name, kit.sound(drum), change ? name : 'My ' + name);
    this.render();
  }
  openHitEditor(drum, step) {
    this.keepHit(); this.cancelEditor();
    const bar = this.beat.stepsPerBar, sound = applyTone(this.beat.tone(drum, step), kit.sound(drum));
    this.editor = { drum, step, toneBefore: this.beat.tone(drum, step), changed: false, at: 0 };
    this.selected = drum;
    this.buildEditor(`${kit.name(drum)} at ${Math.floor(step / bar) + 1}.${Math.floor(step % bar / 4) + 1}.${step % 4 + 1}`, sound, null);
    this.render();
  }
  buildEditor(title, sound, name) {
    const ed = this.editor, hit = ed.step !== null;
    this.editorSound = { ...sound };
    this.editorSliders = CONTROLS.map(([key, label, min, max, factor, unit]) => {
      const input = el('input', { type: 'range', min, max, step: 1, value: Math.round(sound[key] * factor) }), out = el('output', { textContent: Math.round(sound[key] * factor) + unit });
      input.oninput = () => { out.textContent = input.value + unit; this.editorSound[key] = Math.fround(+input.value / factor); this.hear(); };
      input.onchange = () => { input.blur(); if (!hit) this.audition(ed.drum); };
      return { key, factor, unit, input, out, row: el('label', {}, el('span', { textContent: label }), input, out) };
    });
    this.nameInput = hit ? null : el('input', { type: 'text', maxLength: 24, value: name });
    this.editorBox.replaceChildren(el('b', { textContent: title }), ...this.editorSliders.map((s) => s.row),
      ...(hit ? [] : [el('label', {}, el('span', { textContent: 'Name' }), this.nameInput)]),
      el('div', {}, button(hit ? 'Done' : 'Save drum', '', () => this.saveEditor(), 'bb-add'), button('Cancel', '', () => this.cancelEditor()),
        ...(hit ? [button('Reset', 'Sound like the drum again', () => this.resetHit())] : [])));
    this.editorBox.classList.toggle('left', hit && ed.step >= this.beat.steps / 2);   // the side the hit is not on
    this.editorBox.hidden = false;
  }
  // The editor's sound, heard at once: on the hit, or on the pad (saved or not).
  hear() {
    const ed = this.editor;
    if (ed.step === null) return this.engine.setDrum(ed.drum, this.editorSound);
    if (!this.beat.has(ed.drum, ed.step)) return;
    if (!ed.changed) this.beat.beginVolume();   // one undo step for this hit
    ed.changed = true;
    const tone = packTone(this.editorSound);
    this.beat.setTone(ed.drum, ed.step, tone === packTone(kit.sound(ed.drum)) ? 0 : tone);
    ed.at = this.beat.changes;
    this.changed();
  }
  resetHit() {
    const plain = kit.sound(this.editor.drum);
    this.editorSound = { ...plain };
    for (const s of this.editorSliders) { s.input.value = Math.round(plain[s.key] * s.factor); s.out.textContent = s.input.value + s.unit; }
    this.hear();
  }
  saveEditor() {
    const ed = this.editor;
    if (!ed) return;
    if (ed.step !== null) return this.keepHit();
    const name = this.nameInput.value.trim() || 'My drum';
    if (ed.asNew) kit.assign(ed.drum, '');   // (the custom drum it came from stays as it was)
    kit.store(ed.drum, name, { ...plainSound(), ...this.editorSound });
    this.closeEditor();
    this.audition(ed.drum);
    this.kitChanged();
  }
  closeEditor() { this.editor = null; this.editorBox.hidden = true; this.editorBox.replaceChildren(); this.nameInput = null; }
  // Keeps what the editor did to a hit and closes it. A drum's editor is left alone.
  keepHit() { if (this.editor && this.editor.step !== null) { this.closeEditor(); this.render(); } }
  // Closes the editor without keeping anything. False: it was not open.
  cancelEditor() {
    const ed = this.editor;
    if (!ed) return false;
    this.closeEditor();
    if (ed.step !== null) {
      if (ed.changed && this.beat.changes === ed.at) this.beat.undo();   // nothing else happened since: as if never touched
      else if (ed.changed) this.beat.setTone(ed.drum, ed.step, ed.toneBefore);
      this.publish();
    } else kit.apply();
    this.render();
    return true;
  }

  // ---- what is made of the loop
  // An edited clip gets its notes back. Else: to the active track if it plays drums, else to a new one, at the bar of the
  // position line.
  add() {
    const app = this.h.app, b = this.beat;
    if (!b || b.isEmpty || app.locked()) return;
    const song = app.history.current;
    if (this.target) {
      const r = putBack(song, this.target.t, this.target.i, b);
      if (r.error) return this.h.status(r.error);
      this.close(false);
      app.commit(r.song, 'Beat', true);
      return this.h.status('Clip updated');
    }
    const bar = M.barBeats(song), at = Math.floor(app.position() / bar + 1e-6) * bar, armed = song.tracks[app.armed];
    let r, clip = b.clip();
    if (armed && M.INSTRUMENTS[armed.instrument] === 'drums') {
      const p = M.pasteClip(song, clip, app.armed, at, 0);
      r = p && { song: p.song, t: p.track, i: p.clip };
    } else {
      const n = song.tracks.length;
      if (n >= M.MAX_TRACKS) return this.h.status('No room for another track');
      const sources = []; sources[n] = b.sound;
      const p = M.pasteFromProject(song, [[n, { ...clip, start: at }]], sources);
      r = p?.placed.length ? { song: p.song, t: p.placed[0][0], i: p.placed[0][1] } : null;
    }
    if (!r) return;
    this.close(false);
    app.commit(r.song, 'Add beat', true);
    app.arm(r.t);
    this.h.timeline.setSelection([[r.t, r.i]]); this.h.timeline.reveal(r.t, r.i); app.selectionChanged();
    this.h.status('Beat added');
  }
  // Into "Beats for inspiration".
  async keep() {
    const b = this.beat;
    if (!b || b.isEmpty || this.saving) return;
    this.saving = true;
    const id = await this.h.keepBeat({ ...b.sound, clips: [b.clip()] }, this.editId);
    this.saving = false;
    if (!id || this.beat !== b) return;
    this.editId = id; this.saved = b.changes;
    if (!this.target) this.close(false);   // (an edited clip still waits to be put back)
    this.h.status('Saved to Beats for inspiration');
  }
}

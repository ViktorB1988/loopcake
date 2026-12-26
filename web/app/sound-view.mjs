// The Sound view (as Source/SoundPanel.h): the sound of the highlighted track in one place. The instrument part stands at the
// left (envelope, filter, glide, pitch LFO, second oscillator, unison, volume), its effect chain right of the divider. It floats
// next to the track (a click outside or Esc closes it) or is docked at the bottom of the window.
import { local, viewWidth, viewHeight } from './scale.mjs';
import * as M from '../model.mjs';
import * as S from './sound-model.mjs';
import * as K from './sound-knobs.mjs';
import { C, alpha } from './palette.mjs';

const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const button = (textContent, title, onclick) => el('button', { type: 'button', textContent, title, onclick: (e) => { const b = e.currentTarget; onclick(e); b.blur(); } });
const paint = (input, centred) => {   // the filled part of a bar: from the left, or from the middle for one with a plus and a minus side
  const at = (input.value - input.min) / (input.max - input.min) * 100, from = centred ? 50 : 0;
  input.style.setProperty('--from', Math.min(from, at) + '%'); input.style.setProperty('--to', Math.max(from, at) + '%');
};

export class SoundView {
  // app: { history, armed, soundEdit(song, mergeKey), locked() }; hooks: { anchor(t) -> y of the track's name, pinned(on), shown(open), phone(), resized() }
  constructor(box, app, hooks) {
    this.box = box; this.app = app; this.hooks = hooks;
    this.isOpen = false; this.pinned = false; this.docked = false; this.drags = 0; this.held = null; this.closedNow = -1; this.chainSig = null; this.flash = -1;
    this.build();
    // capture phase: seen before the timeline's own handler, so the "Sound" button of the same track closes instead of reopening
    window.addEventListener('pointerdown', (e) => {
      if (!this.isOpen || this.pinned || box.contains(e.target) || e.target.closest('#kbwrap, .menu')) return;
      this.closedNow = this.app.armed; this.close();
      window.addEventListener('pointerup', () => setTimeout(() => { this.closedNow = -1; }), { once: true, capture: true });   // (a finger acts on release)
    }, true);
  }
  // The highlighted track, or null (none, or recording: nothing can be changed).
  track() { return this.app.locked() ? null : this.app.history.current.tracks[this.app.armed] ?? null; }

  // The "Sound" button of track t (already highlighted). `same`: it was highlighted before.
  toggle(t, same) {
    if (this.closedNow === t) return;
    if (this.isOpen && !this.pinned && same) return this.close();
    this.open(t);
  }
  open(t) {
    this.pinned = this.docked && !this.hooks.phone();   // (no docking on a phone)
    this.isOpen = true; this.hooks.shown(true); this.box.style.display = 'flex'; this.box.classList.toggle('pinned', this.pinned);
    this.refresh(); this.place(t); this.hooks.resized();
  }
  close() {
    if (!this.isOpen) return;
    this.pinned = false; this.box.classList.remove('pinned');   // (`docked` stays: it reopens where it was)
    this.hooks.shown(false);
    this.isOpen = false; this.held = null; this.box.style.display = 'none'; this.hooks.resized();
  }
  // Closes it unless it is docked (the Notes view, the step sequencer or the mixer are being opened).
  dismiss() { if (!this.pinned) this.close(); }
  pin(on) {
    this.docked = on; this.hooks.pinned(on);
    this.open(this.app.armed);   // (undocked it floats on; a click outside closes it)
  }
  // Not docked, it floats next to the track it belongs to.
  place(t = this.app.armed) {
    const s = this.box.style;
    if (this.pinned || !this.isOpen) { s.left = s.top = s.width = ''; return; }
    s.left = '8px'; s.width = Math.min(viewWidth() - 16, 1700) + 'px';
    const h = this.box.offsetHeight, limit = viewHeight() - 60;
    let y = limit - h;
    if (this.app.history.current.tracks[t]) { const below = local(this.hooks.anchor(t)) + 6; y = below + h <= limit ? below : Math.max(8, below - h - 56); }
    s.top = Math.max(8, y) + 'px';
  }

  change(fn, key) {
    if (!this.track()) return;
    const r = M.changeTrack(this.app.history.current, this.app.armed, fn);
    if (r) this.app.soundEdit(r.song, key);
  }

  // ---- the parts that stay
  build() {
    this.revert = button('Revert to default', "Back to the instrument's own sound: envelope, tone, LFO, oscillators and volume reset; effects stay (Ctrl+Z undoes it)", () => {
      if (!this.track()) return;
      const r = M.revertSound(this.app.history.current, this.app.armed);
      if (r) this.app.soundEdit(r.song, null);
    });
    this.pinButton = button('', '', () => this.pin(!this.pinned));
    this.closeButton = button('\u00d7', 'Close', () => this.close());
    this.knobs = [];
    const rows = [el('div', { className: 'sv-row' }), el('div', { className: 'sv-row' })];
    this.groups = K.GROUPS.map((group) => {
      const title = el('h4'), list = el('div', { className: 'sv-list' });
      for (const knob of group.knobs) {
        const k = this.slider(knob.centred, (v, key) => this.change((tr) => knob.set(tr, v), key), () => { const tr = this.track(); return tr && knob.standard(tr); });
        k.knob = knob; list.append(k.row); this.knobs.push(k);
      }
      const body = el('div', { className: 'sv-body' }, list);
      if (group.graphic === 'curve') body.append(this.curve = this.makeCurve());
      if (group.graphic === 'pad') body.append(this.xy = this.makePad());
      const root = el('section', { className: 'sv-box' + (group.graphic ? ' wide' : '') }, title, body);
      rows[group.row].append(root);
      return { group, title, root };
    });
    this.pluginName = el('h4');
    this.pluginBody = el('div', { className: 'sv-list' });
    this.pluginBox = el('section', { className: 'sv-box sv-plugin' }, this.pluginName,
      el('p', { textContent: 'This plugin has its own sound controls. VST plugins only play in the desktop app.' }), this.pluginBody);
    this.rows = el('div', { className: 'sv-rows' }, ...rows);
    this.instrument = el('div', { className: 'sv-instrument' }, el('div', { className: 'sv-head' }, el('span', { textContent: 'Instrument' }), this.revert), this.rows, this.pluginBox);
    this.chainTitle = el('span');
    this.cards = el('div', { className: 'sv-cards' });
    const chain = el('div', { className: 'sv-chain' }, el('div', { className: 'sv-head' }, this.chainTitle, this.pinButton, this.closeButton), this.cards);
    this.box.replaceChildren(this.instrument, chain);
    new ResizeObserver(() => { if (this.isOpen) this.drawGraphics(); }).observe(this.box);
  }

  // One bar: name at the left, value at the right. One drag is one undo step; double-click resets.
  slider(centred, set, standard) {
    const input = el('input', { type: 'range', min: 0, max: 1, step: 0.001 }), name = el('span'), out = el('output');
    const k = { input, name, out, centred, row: el('label', { className: 'sv-knob' }, name, input, out) };
    input.oninput = () => { this.held = input; paint(input, centred); set(+input.value, 'sv' + this.drags); };
    input.onchange = () => { this.held = null; ++this.drags; input.blur(); this.refresh(); };
    input.ondblclick = () => { const v = standard(); if (v === null) return; ++this.drags; set(v, 'sv' + this.drags); ++this.drags; input.blur(); };
    return k;
  }
  show(k, value, text, enabled) {
    if (this.held !== k.input) k.input.value = value;
    k.input.disabled = !enabled; k.row.classList.toggle('off', !enabled);
    k.out.textContent = enabled ? text : '';
    paint(k.input, k.centred);
  }

  refresh() {
    if (!this.isOpen) return;
    const tr = this.track(), plugin = !!tr && K.isPlugin(tr);
    this.pinButton.textContent = this.pinned ? 'Undock' : 'Dock bottom';
    this.pinButton.title = this.pinned ? 'Let the sound view float next to the track again' : 'Keep the sound view at the bottom of the window';
    this.closeButton.hidden = !this.pinned;
    this.revert.disabled = !tr; this.revert.hidden = plugin;
    this.rows.hidden = plugin; this.pluginBox.hidden = !plugin;
    for (const g of this.groups) {
      g.title.textContent = K.groupTitle(g.group, tr);
      if (g.group.special) g.root.hidden = !K.extrasOf(tr).length;
    }
    for (const k of this.knobs) {
      const output = k.knob.id === 'volume';
      if (output) (plugin ? this.pluginBody : this.groups[this.groups.length - 1].root.querySelector('.sv-list')).append(k.row);
      k.name.textContent = K.knobName(k.knob, tr);
      if (k.knob.extra !== undefined) k.row.hidden = k.knob.extra >= K.extrasOf(tr).length;
      const on = !!tr && k.knob.works(tr), value = tr ? k.knob.get(tr) : 0;
      this.show(k, value, on ? k.knob.text(value, tr) : '', on);
    }
    if (plugin) this.pluginName.textContent = tr.vstName || 'Plugin';
    this.refreshChain(tr);
    this.drawGraphics();
    // (a floating view that grew stays inside the window)
    const over = this.pinned ? 0 : this.box.offsetTop + this.box.offsetHeight - (viewHeight() - 8);
    if (over > 0) this.box.style.top = Math.max(8, this.box.offsetTop - over) + 'px';
  }

  // ---- the effect chain: rebuilt only when effects come, go or change places, so a dragged bar stays the same element
  edit(fn, key) { this.change((tr) => fn(tr.effects), key); }
  refreshChain(tr) {
    const list = tr?.effects ?? [];
    this.chainTitle.textContent = tr ? `Effects on ${tr.name}` + (list.length > 1 ? '  -  drag a card to change the order' : '') : 'No track is highlighted';
    const sig = tr ? JSON.stringify([this.app.armed, list.map((e) => [e.type, e.bypass, e.vstName])]) : '';
    if (sig !== this.chainSig) {
      this.chainSig = sig; this.held = null;
      this.effects = list.map((slot, i) => this.card(slot, i));
      this.cards.replaceChildren(...this.effects.map((c) => c.root), ...(tr && list.length < M.MAX_EFFECTS ? [this.addCard()] : []));
      this.flash = -1;
    }
    list.forEach((slot, i) => this.effects[i].knobs.forEach((k, p) => this.show(k, slot.p[p], S.paramText(slot.type, p, slot.p[p]), true)));
  }
  // The last card: one button per effect, three in the first row and two in the second.
  addCard() {
    const buttons = S.EFFECT_INFO.slice(1).map((info, k) => button(info.name, `Add ${info.name} at the end of the chain`, () => {
      this.flash = this.track()?.effects.length ?? -1;
      this.edit((l) => { if (l.length < M.MAX_EFFECTS) l.push(S.newEffect(k + 1)); }, null);
    }));
    return el('div', { className: 'sv-add' }, el('span', { textContent: 'Add effect' }), el('div', {}, ...buttons));
  }
  card(slot, i) {
    const info = S.EFFECT_INFO[slot.type];
    const head = el('div', { className: 'sv-card-head' }, el('b', { textContent: info ? info.name : slot.vstName || 'Plugin' }),
      button(slot.bypass ? 'Off' : 'On', 'Bypass', () => this.edit((l) => { l[i].bypass = !l[i].bypass; }, null)),
      button('\u00d7', 'Remove', () => this.edit((l) => { l.splice(i, 1); }, null)));
    const root = el('div', { className: 'sv-card' + (slot.bypass ? ' off' : '') + (this.flash === i ? ' new' : '') }, head);
    const knobs = !info ? [] : info.params.map((name, p) => {
      const k = this.slider(false, (v, key) => this.edit((l) => { l[i].p[p] = Math.fround(v); }, key), () => info.defaults[p]);
      k.name.textContent = name; root.append(k.row);
      return k;
    });
    if (!info) root.append(el('small', { textContent: 'VST plugins only play in the desktop app.' }));
    this.reorderable(root, i);
    return { root, knobs };
  }
  // A card dragged onto another takes its place.
  reorderable(card, from) {
    card.addEventListener('pointerdown', (e) => {
      if (e.button || e.target.closest('input, button, label')) return;
      e.preventDefault(); card.setPointerCapture(e.pointerId);
      let to = from;
      const mark = () => this.effects.forEach((c, i) => c.root.classList.toggle('drop', i === to && to !== from));
      const move = (ev) => {
        const over = document.elementFromPoint(ev.clientX, ev.clientY)?.closest('.sv-card');
        const i = this.effects.findIndex((c) => c.root === over);
        if (i >= 0) { to = i; mark(); }
      };
      const done = (ev) => {
        card.removeEventListener('pointermove', move); card.removeEventListener('pointerup', done); card.removeEventListener('pointercancel', done);
        const target = ev.type === 'pointerup' ? to : from;
        to = from; mark();
        if (target !== from) this.edit((l) => { l.splice(target, 0, ...l.splice(from, 1)); }, null);
      };
      card.addEventListener('pointermove', move); card.addEventListener('pointerup', done); card.addEventListener('pointercancel', done);
    });
  }

  // ---- the envelope curve and the cutoff / resonance pad
  point(canvas, e) { const r = canvas.getBoundingClientRect(); return [local(e.clientX - r.left), local(e.clientY - r.top)]; }
  context(canvas) {
    const w = canvas.offsetWidth, h = canvas.offsetHeight, dpr = 2;
    if (canvas.width !== w * dpr || canvas.height !== h * dpr) { canvas.width = w * dpr; canvas.height = h * dpr; }
    const ctx = canvas.getContext('2d');
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0); ctx.clearRect(0, 0, w, h);
    return { ctx, w, h };
  }
  drawGraphics() { this.drawCurve(); this.drawPad(); }

  makeCurve() {
    const canvas = el('canvas', { className: 'sv-curve', title: 'Drag the points of the envelope' }), PAD = 7;
    let drag = null;
    const points = (tr) => K.curvePoints(K.envOf(tr), canvas.offsetWidth - 2 * PAD, canvas.offsetHeight - 2 * PAD).map(([x, y]) => [x + PAD, y + PAD]);
    const handle = (x, y) => {
      const tr = this.track();
      if (!tr || !K.enveloped(tr)) return -1;
      let best = -1, near = 14;
      points(tr).forEach(([px, py], i) => { const d = Math.hypot(px - x, py - y); if (d <= near) { near = d; best = i; } });
      return best;
    };
    canvas.onpointerdown = (e) => {
      const [x, y] = this.point(canvas, e), k = handle(x, y);
      if (k < 0) return;
      ++this.drags; drag = { k, x, y, start: { ...K.envOf(this.track()) } }; canvas.setPointerCapture(e.pointerId); this.drawCurve();
    };
    canvas.onpointermove = (e) => {
      const [x, y] = this.point(canvas, e);
      if (!drag) { canvas.style.cursor = handle(x, y) < 0 ? 'default' : 'grab'; return; }
      const changes = K.curveDrag(drag.start, drag.k, x - drag.x, y - drag.y, canvas.offsetWidth - 2 * PAD, canvas.offsetHeight - 2 * PAD);
      this.change((tr) => K.setEnv(tr, changes), 'sv' + this.drags);
    };
    canvas.onpointerup = canvas.onpointercancel = () => { if (drag) { drag = null; ++this.drags; } };
    return canvas;
  }
  drawCurve() {
    const canvas = this.curve, tr = this.track();
    if (!canvas.offsetWidth) return;
    const { ctx, w, h } = this.context(canvas), PAD = 7;
    if (!tr || !K.enveloped(tr)) return;
    const p = K.curvePoints(K.envOf(tr), w - 2 * PAD, h - 2 * PAD).map(([x, y]) => [x + PAD, y + PAD]);
    const line = new Path2D();
    line.moveTo(PAD, h - PAD); line.lineTo(...p[0]);
    line.quadraticCurveTo(p[0][0] + (p[1][0] - p[0][0]) * 0.25, p[1][1], ...p[1]);
    line.lineTo(...p[2]);
    line.quadraticCurveTo(p[2][0] + (p[3][0] - p[2][0]) * 0.25, p[3][1], ...p[3]);
    const filled = new Path2D(line); filled.closePath();
    ctx.fillStyle = alpha(C.accent, 0.18); ctx.fill(filled);
    ctx.strokeStyle = C.accent; ctx.lineWidth = 2; ctx.stroke(line);
    ctx.fillStyle = C.text;
    for (const [x, y] of p) { ctx.beginPath(); ctx.arc(x, y, 4.5, 0, 7); ctx.fill(); }
  }

  // Cutoff (left to right) and resonance (bottom to top) with one drag.
  makePad() {
    const canvas = el('canvas', { className: 'sv-pad' }), PAD = 6;
    let down = false;
    const set = (cutoff, resonance, key) => this.change((tr) => {
      if (!K.builtIn(tr)) return;
      tr.cutoff = Math.fround(Math.min(1, Math.max(0, cutoff))); tr.resonance = Math.fround(Math.min(1, Math.max(0, resonance)));
    }, key);
    const at = (e) => {
      const [x, y] = this.point(canvas, e);
      set((x - PAD) / (canvas.offsetWidth - 2 * PAD), (canvas.offsetHeight - PAD - y) / (canvas.offsetHeight - 2 * PAD), 'sv' + this.drags);
    };
    canvas.onpointerdown = (e) => { if (e.button) return; ++this.drags; down = true; canvas.setPointerCapture(e.pointerId); at(e); };
    canvas.onpointermove = (e) => { if (down) at(e); };
    canvas.onpointerup = canvas.onpointercancel = () => { if (down) { down = false; ++this.drags; } };
    canvas.ondblclick = () => { const d = M.newTrack(); ++this.drags; set(d.cutoff, d.resonance, 'sv' + this.drags); ++this.drags; };
    return canvas;
  }
  drawPad() {
    const canvas = this.xy, tr = this.track();
    if (!canvas.offsetWidth) return;
    const { ctx, w, h } = this.context(canvas), PAD = 6;
    if (!tr || !K.builtIn(tr)) return;
    const synth = M.INSTRUMENTS[tr.instrument] === 'synth', x = PAD + (w - 2 * PAD) * tr.cutoff, y = h - PAD - (h - 2 * PAD) * tr.resonance;
    ctx.fillStyle = C.dim; ctx.font = '10.5px system-ui, sans-serif';
    ctx.textBaseline = 'top'; ctx.textAlign = 'left'; ctx.fillText(synth ? 'Resonance ^' : 'Decay ^', PAD, PAD);
    ctx.textBaseline = 'bottom'; ctx.textAlign = 'right'; ctx.fillText(synth ? 'Cutoff >' : 'Tone >', w - PAD, h - PAD);
    ctx.fillStyle = alpha(C.accent, 0.45); ctx.fillRect(x, PAD, 1, h - 2 * PAD); ctx.fillRect(PAD, y, w - 2 * PAD, 1);
    ctx.fillStyle = C.accent; ctx.beginPath(); ctx.arc(x, y, 6.5, 0, 7); ctx.fill();
  }
}

// The Sound view (as Source/SoundPanel.h): the sound of the highlighted track in one place. The instrument part stands at the
// left (envelope, filter, glide, pitch LFO, second oscillator, unison, volume), its effect chain right of the divider. It floats
// next to the track (a click outside or Esc closes it) or is docked at the bottom of the window, or at its right side: a narrow
// column there, everything stacked, below the instrument list when that is docked too.
// A take lane's "Sound" button shows the same for that lane: its envelope, tone, volume and effects; the rest is the track's.
// While it is open it follows a clicked clip (to its track or lane) without changing the highlighted track.
import { local, viewWidth, viewHeight } from './scale.mjs';
import * as M from '../model.mjs';
import * as S from './sound-model.mjs';
import * as K from './sound-knobs.mjs';
import * as Q from './eq-model.mjs';
import { C, alpha } from './palette.mjs';
import { dockIcon } from './column.mjs';
import { instrumentLabel } from './melodies.mjs';

const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const button = (textContent, title, onclick) => el('button', { type: 'button', textContent, title, onclick: (e) => { const b = e.currentTarget; onclick(e); b.blur(); } });
// what a lane can have of its own
const laneHas = (knob) => knob.id.startsWith('env.') || ['cutoff', 'resonance', 'volume'].includes(knob.id);
const paint = (input, centred) => {   // the filled part of a bar: from the left, or from the middle for one with a plus and a minus side
  const at = (input.value - input.min) / (input.max - input.min) * 100, from = centred ? 50 : 0;
  input.style.setProperty('--from', Math.min(from, at) + '%'); input.style.setProperty('--to', Math.max(from, at) + '%');
};

export class SoundView {
  // app: { history, armed, soundEdit(song, mergeKey), locked() }; hooks: { onClip(e) (the press is on a clip), anchor(t, lane) -> y of the track's (lane's) name, pinned(on, side), shown(open), phone(), resized(), filled() (what it shows may need another height) }
  constructor(box, app, hooks) {
    this.box = box; this.app = app; this.hooks = hooks;
    this.isOpen = false; this.pinned = false; this.docked = false; this.side = false; this.drags = 0; this.held = null; this.closedNow = ''; this.lane = -1; this.laneTrack = -1; this.followed = -1; this.chainSig = null; this.flash = -1;
    this.build();
    // capture phase: seen before the timeline's own handler, so the "Sound" button of the same track closes instead of reopening
    window.addEventListener('pointerdown', (e) => {
      if (!this.isOpen || this.pinned || box.contains(e.target) || e.target.closest('#kbwrap, .menu') || this.hooks.onClip(e)) return;
      this.closedNow = this.shownTrack() + ':' + this.shownLane(); this.close();
      window.addEventListener('pointerup', () => setTimeout(() => { this.closedNow = ''; }), { once: true, capture: true });   // (a finger acts on release)
    }, true);
  }
  // The highlighted track (for a lane: a stand-in with the lane's values), or null (none, or recording: nothing can be changed).
  track() {
    const tr = this.app.locked() ? null : this.app.history.current.tracks[this.shownTrack()] ?? null, lane = this.shownLane();
    return tr && lane >= 0 ? S.laneStandIn(tr, lane) : tr;
  }
  // The track shown: the one of a clicked clip, else the highlighted one.
  shownTrack() { return this.app.history.current.tracks[this.followed] ? this.followed : this.app.armed; }
  // Shows the sound of a clicked clip (track t, its lane), or again the highlighted track (t = -1).
  follow(t, lane = -1) {
    this.followed = t; this.lane = lane >= 1 ? lane : -1; this.laneTrack = t; this.held = null;
    if (!this.isOpen) return;
    this.refresh(); this.place();   // (floating, it sits under its track or lane)
  }
  // The lane shown: only while its track is still the highlighted one and the lane is still there.
  shownLane() {
    const t = this.shownTrack(), tr = this.app.history.current.tracks[t];
    return tr && this.lane >= 1 && this.laneTrack === t && this.lane < M.laneCountOf(tr) ? this.lane : -1;
  }

  // Docked at the right (`side`: where it is docked, remembered like `docked`).
  get right() { return this.pinned && this.side; }

  // The "Sound" button of track t (already highlighted) or of its lane. `same`: this view of it was what it would show.
  toggle(t, same, lane = -1) {
    if (this.closedNow === t + ':' + lane) return;
    this.followed = -1; this.lane = lane; this.laneTrack = t;
    if (this.isOpen && !this.pinned && same) return this.close();
    this.open(t);
  }
  open(t) {
    this.pinned = this.docked && !this.hooks.phone();   // (no docking on a phone)
    this.isOpen = true; this.hooks.shown(true); this.box.style.display = 'flex'; this.box.classList.toggle('pinned', this.pinned);
    this.box.classList.toggle('side', this.right);
    this.refresh(); this.place(t); this.hooks.resized();
  }
  close() {
    if (!this.isOpen) return;
    this.pinned = false; this.box.classList.remove('pinned', 'side');   // (`docked` and `side` stay: it reopens where it was)
    this.followed = -1; this.lane = -1;
    this.hooks.shown(false);
    this.isOpen = false; this.held = null; this.box.style.display = 'none'; this.hooks.resized();
  }
  // Closes it unless it is docked (the Notes view, the step sequencer or the mixer are being opened).
  dismiss() { if (!this.pinned) this.close(); }
  pin(on, side = false) {
    this.docked = on; this.side = on && side; this.hooks.pinned(on, this.side);
    this.open(this.shownTrack());   // (undocked it floats on; a click outside closes it)
  }
  // Not docked, it floats next to the track it belongs to.
  place(t = this.shownTrack()) {
    const s = this.box.style;
    if (this.right) { s.left = s.width = ''; return; }   // (the window decides where it is and how high)
    s.height = '';
    if (this.pinned || !this.isOpen) { s.left = s.top = s.width = ''; return; }
    s.left = '8px'; s.width = Math.min(viewWidth() - 16, 1700) + 'px';
    const h = this.box.offsetHeight, limit = viewHeight() - 60;
    let y = limit - h;
    if (this.app.history.current.tracks[t]) { const below = local(this.hooks.anchor(t, this.shownLane())) + 6; y = below + h <= limit ? below : Math.max(8, below - h - 56); }
    s.top = Math.max(8, y) + 'px';
  }

  change(fn, key) {
    if (!this.track()) return;
    const song = this.app.history.current, t = this.shownTrack(), lane = this.shownLane();
    const next = lane >= 0 ? S.editLane(song, t, lane, fn) : M.changeTrack(song, t, fn)?.song;
    if (next) this.app.soundEdit(next, key, true);   // (what is sounding plays on)
  }

  // ---- the parts that stay
  build() {
    this.revert = button('Revert to default', "Back to the instrument's own sound: envelope, tone, LFO, oscillators and volume reset; effects stay (Ctrl+Z undoes it)", () => {
      if (!this.track()) return;
      const song = this.app.history.current, t = this.shownTrack(), lane = this.shownLane();
      const next = lane >= 0 ? S.followTrack(song, t, lane) : M.revertSound(song, t)?.song;
      if (next) this.app.soundEdit(next, null, true);
    });
    // (at the right, the bottom button moves it down; each button undocks it from where it is)
    this.pinButton = button('', '', () => this.pin(!this.pinned || this.side));
    this.sideButton = button('', '', () => this.pin(!this.right, true));
    this.pinButton.className = this.sideButton.className = 'sv-icon';
    this.closeButton = button('\u00d7', 'Close', () => this.close());
    this.closeButton.className = 'sv-icon';
    this.knobs = [];
    const rows = [el('div', { className: 'sv-row' }), el('div', { className: 'sv-row' })];
    this.groups = K.GROUPS.map((group) => {
      const title = el('h4'), list = el('div', { className: 'sv-list' });
      for (const knob of group.knobs) {
        const k = this.slider(knob.centred, (v, key) => this.change((tr) => knob.set(tr, v), key), () => {
          const tr = this.track();
          return tr && (this.shownLane() >= 0 && knob.id === 'volume' ? M.gainToFader(1) : knob.standard(tr));
        });
        k.knob = knob; k.group = group; list.append(k.row); this.knobs.push(k);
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
    this.partTitle = el('span');
    this.head = el('div', { className: 'sv-head' }, this.partTitle, this.revert);
    this.instrument = el('div', { className: 'sv-instrument' }, this.head, this.rows, this.pluginBox);
    this.chainTitle = el('span');
    this.cards = el('div', { className: 'sv-cards' });
    this.chainHead = el('div', { className: 'sv-head' }, this.chainTitle, this.pinButton, this.sideButton, this.closeButton);
    const chain = el('div', { className: 'sv-chain' }, this.chainHead, this.cards);
    this.box.replaceChildren(this.instrument, this.makeEq(), chain);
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
  show(k, value, text, enabled, idle = false) {
    if (this.held !== k.input) k.input.value = value;
    k.input.disabled = !enabled; k.row.classList.toggle('off', !enabled); k.row.classList.toggle('idle', enabled && idle);
    k.out.textContent = enabled ? text : '';
    paint(k.input, k.centred);
  }

  refresh() {
    if (!this.isOpen) return;
    const tr = this.track(), plugin = !!tr && K.isPlugin(tr), lane = this.shownLane();
    // the name of the instrument heads the view (of a lane: with its number)
    this.partTitle.textContent = (lane >= 0 ? `Lane ${lane + 1}:  ` : '') + (!tr ? 'Sound settings' : plugin ? tr.vstName || 'Plugin' : instrumentLabel(tr.instrument));
    this.revert.textContent = lane >= 0 ? 'Follow track' : this.right ? 'Revert' : 'Revert to default';
    this.revert.title = lane >= 0 ? "The lane plays the track's sound, effects and volume again (Ctrl+Z undoes it)"
      : "Back to the instrument's own sound: envelope, tone, LFO, oscillators and volume reset; effects stay (Ctrl+Z undoes it)";
    this.dockButton(this.pinButton, this.pinned && !this.side, 'bottom', 'Dock bottom: keep the sound view at the bottom of the window');
    this.dockButton(this.sideButton, this.right, 'right', 'Dock right: keep the sound view at the right side of the window');
    // one row at the top when it is a column, else the buttons stand at the top right
    const head = this.right ? this.head : this.chainHead;
    if (this.pinButton.parentNode !== head) head.append(this.pinButton, this.sideButton, this.closeButton);
    this.closeButton.hidden = !this.pinned;
    this.revert.disabled = !tr; this.revert.hidden = plugin && lane < 0;
    this.rows.hidden = plugin; this.pluginBox.hidden = !plugin;
    // Without an envelope (drums, piano) its block is left out, and the drums' Tone and Decay get no picture.
    const drums = !!tr && M.INSTRUMENTS[tr.instrument] === 'drums';
    for (const g of this.groups) {
      g.title.textContent = K.groupTitle(g.group, tr);
      g.root.hidden = !K.groupShown(g.group, tr);
    }
    this.xy.hidden = drums; this.xy.closest('.sv-box').classList.toggle('wide', !drums);
    for (const k of this.knobs) {
      const output = k.knob.id === 'volume';
      if (output) (plugin ? this.pluginBody : this.groups[this.groups.length - 1].root.querySelector('.sv-list')).append(k.row);
      k.name.textContent = K.knobName(k.knob, tr);
      if (k.knob.extra !== undefined) k.row.hidden = k.knob.extra >= K.extrasOf(tr).length;
      else k.row.hidden = !K.knobShown(k.knob, tr);
      const on = !!tr && (lane < 0 || laneHas(k.knob)) && k.knob.works(tr), value = tr ? k.knob.get(tr) : 0;
      this.show(k, value, on ? k.knob.text(value, tr) : '', on, !!tr && K.idle(k.group, k.knob, tr));
    }
    if (plugin) this.pluginName.textContent = tr.vstName || 'Plugin';
    this.refreshChain(tr);
    if (this.right && !this.held) this.hooks.filled?.();
    this.drawGraphics();
    // (a floating view that grew stays inside the window)
    const over = this.pinned ? 0 : this.box.offsetTop + this.box.offsetHeight - (viewHeight() - 8);
    if (over > 0) this.box.style.top = Math.max(8, this.box.offsetTop - over) + 'px';
  }

  dockButton(b, undocks, picture, words) {
    const kind = undocks ? 'undock' : picture;
    if (b.dataset.kind === kind) return;   // (not while a press is on it: the picture must stay the same element)
    b.dataset.kind = kind; b.innerHTML = dockIcon(kind);
    b.title = undocks ? 'Undock: let the sound view float next to the track again' : words; b.setAttribute('aria-label', b.title);
  }

  // ---- the effect chain: rebuilt only when effects come, go or change places, so a dragged bar stays the same element
  edit(fn, key) { this.change((tr) => fn(tr.effects), key); }
  refreshChain(tr) {
    const list = tr?.effects ?? [];
    const lane = this.shownLane();
    this.chainTitle.textContent = tr ? `Effects on ${tr.name}` + (lane >= 0 ? `, lane ${lane + 1}` : '') + (list.length > 1 ? '  -  drag a card to change the order' : '') : 'No track is highlighted';
    const sig = tr ? JSON.stringify([this.shownTrack(), lane, list.map((e) => [e.type, e.bypass, e.vstName])]) : '';
    if (sig !== this.chainSig) {
      this.chainSig = sig; this.held = null;
      this.effects = list.map((slot, i) => this.card(slot, i, list.length > 1));
      this.cards.replaceChildren(...this.effects.map((c) => c.root), ...(tr && list.length < M.MAX_EFFECTS ? [this.addCard()] : []));
      this.flash = -1;
    }
    list.forEach((slot, i) => this.effects[i].knobs.forEach((k, p) => this.show(k, slot.p[p], S.paramText(slot.type, p, slot.p[p]), true)));
  }
  // Under the cards, a row with one button per effect.
  addCard() {
    const buttons = S.EFFECT_INFO.slice(1).map((info, k) => button('+ ' + info.name, `Add ${info.name} at the end of the chain`, () => {
      this.flash = this.track()?.effects.length ?? -1;
      this.edit((l) => { if (l.length < M.MAX_EFFECTS) l.push(S.newEffect(k + 1)); }, null);
    }));
    return el('div', { className: 'sv-add' }, ...buttons);
  }
  card(slot, i, movable) {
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
    // grip dots before the name, once there is an order to change: the card can be dragged there
    if (movable) { head.prepend(el('i', { className: 'sv-grip' })); root.classList.add('movable'); this.reorderable(root, i); }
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
  drawGraphics() { this.drawCurve(); this.drawPad(); this.drawEq(); }

  // ---- the equalizer (Source/EqCurve.h): the response as a curve with a point to drag for each of its four filters. It
  // belongs to the whole track, not to a take lane.
  eqTrack() { return this.shownLane() >= 0 ? null : this.track(); }
  eqChange(fn, key) { if (this.eqTrack()) this.change((tr) => fn(tr.eq ??= M.newEq(), tr), key); }
  makeEq() {
    const canvas = el('canvas', { title: 'Drag a point of the equalizer; double-click it to set it back' });
    this.eqCanvas = canvas; this.eqDrag = -1;
    this.eqOn = button('On', 'Switch the equalizer on or off', () => { ++this.drags; this.eqChange((q) => { q.on = !q.on; }, 'sv' + this.drags); ++this.drags; });
    this.eqReset = button('Reset', 'Set the equalizer back to flat', () => { ++this.drags; this.eqChange((q, tr) => { tr.eq = M.newEq(); }, 'sv' + this.drags); ++this.drags; });
    const plot = () => ({ x: 0, y: 0, w: canvas.offsetWidth, h: canvas.offsetHeight });
    const near = (x, y) => {
      const tr = this.eqTrack();
      if (!tr) return -1;
      let best = -1, dist = 14;
      for (let b = 0; b < M.EQ_BANDS; ++b) { const [px, py] = Q.pointOf(plot(), tr.eq, b), d = Math.hypot(px - x, py - y); if (d < dist) { dist = d; best = b; } }
      return best;
    };
    let grab = [0, 0];
    canvas.onpointerdown = (e) => {
      const [x, y] = this.point(canvas, e), b = near(x, y);
      if (b < 0 || e.button) return;
      const [px, py] = Q.pointOf(plot(), this.eqTrack().eq, b);
      grab = [px - x, py - y]; this.eqDrag = b; ++this.drags; canvas.setPointerCapture(e.pointerId); this.drawEq();   // (the point does not jump to the mouse)
    };
    canvas.onpointermove = (e) => {
      const [x, y] = this.point(canvas, e);
      if (this.eqDrag < 0) { canvas.style.cursor = near(x, y) < 0 ? 'default' : 'grab'; return; }
      this.eqChange((q) => Q.dragPoint(q, this.eqDrag, plot(), x + grab[0], y + grab[1]), 'sv' + this.drags);
    };
    canvas.onpointerup = canvas.onpointercancel = () => { if (this.eqDrag >= 0) { this.eqDrag = -1; ++this.drags; this.drawEq(); } };
    canvas.ondblclick = (e) => {
      const b = near(...this.point(canvas, e));
      if (b < 0) return;
      ++this.drags; this.eqChange((q) => { q.gain[b] = 0; q.freq[b] = M.newEq().freq[b]; }, 'sv' + this.drags); ++this.drags;
    };
    return el('div', { className: 'sv-eq' }, el('div', { className: 'sv-head' }, el('span', { textContent: 'Equalizer' }), this.eqOn, this.eqReset), canvas);
  }
  drawEq() {
    const canvas = this.eqCanvas, tr = this.eqTrack(), eq = tr?.eq ?? M.newEq();
    this.eqOn.textContent = eq.on ? 'On' : 'Off';
    this.eqOn.disabled = this.eqReset.disabled = !tr;
    if (!canvas.offsetWidth) return;
    const { ctx, w, h } = this.context(canvas), r = { x: 0, y: 0, w, h };
    ctx.fillStyle = C.bg; ctx.beginPath(); ctx.roundRect(0, 0, w, h, 4); ctx.fill();
    ctx.font = '9.5px system-ui, sans-serif'; ctx.textBaseline = 'bottom'; ctx.textAlign = 'left';
    for (const [f0, name] of [[100, '100'], [1000, '1k'], [10000, '10k']]) {
      ctx.fillStyle = alpha(C.gridBar, 0.45); ctx.fillRect(Q.xOf(r, f0), 0, 1, h);
      ctx.fillStyle = alpha(C.dim, 0.7); ctx.fillText(name, Q.xOf(r, f0) + 3, h - 1);
    }
    ctx.fillStyle = C.gridBar; ctx.fillRect(0, Q.yOf(r, 0), w, 1);
    const strength = !tr ? 0.35 : eq.on ? 1 : 0.5, filters = eq.freq.map((f0, b) => Q.biquad(b, f0, eq.gain[b]));
    ctx.strokeStyle = alpha(C.accent, strength); ctx.lineWidth = 2; ctx.beginPath();
    for (let x = 0; x <= w; x += 2) {
      const f0 = Q.freqAt(r, x), y = Math.min(h, Math.max(0, Q.yOf(r, filters.reduce((db, q) => db + Q.response(q, f0), 0))));
      if (x) ctx.lineTo(x, y); else ctx.moveTo(x, y);
    }
    ctx.stroke();
    for (let b = 0; b < M.EQ_BANDS; ++b) {
      const [x, y] = Q.pointOf(r, eq, b);
      ctx.beginPath(); ctx.arc(x, y, 5, 0, 7); ctx.fillStyle = b === this.eqDrag ? C.accent : C.rollBg; ctx.fill(); ctx.stroke();
    }
    if (this.eqDrag >= 0) {
      ctx.fillStyle = C.text; ctx.font = '11px system-ui, sans-serif'; ctx.textBaseline = 'top'; ctx.textAlign = 'right';
      ctx.fillText(Q.readout(eq.freq[this.eqDrag], eq.gain[this.eqDrag]), w - 6, 3);
    }
    ctx.textAlign = 'left';
  }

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

// The "Melodies for inspiration" panel (as Source/MelodiesPanel.h), docked right or at the bottom: a card per kept clip
// with a picture of its notes. A card can be dragged onto any track, or within the list to change its place or category.
import { pointIn } from './scale.mjs';
import { C } from './palette.mjs';
import { dockIcon } from './column.mjs';
import { popupMenu } from './popup.mjs';
import { categoriesOf, grouped, instrumentLabel } from './melodies.mjs';

const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const button = (textContent, title, onclick, className = '') => el('button', { type: 'button', textContent, title, className, onclick: (e) => { const b = e.currentTarget; onclick(e); b.blur(); } });

export class MelodiesPanel {
  // hooks: { close(), dock(), record(), open(id), preview(id), play(id), add(id), rename(id, x, y), newCategory(id, x, y), category(id, name),
  //   reorder(id, toId), remove(id, x, y), drag(id, x, y), drop(id, x, y), dragEnd() }
  constructor(box, hooks) {
    this.box = box; this.hooks = hooks; this.list = []; this.bar = 4; this.playing = null; this.position = -1; this.right = true;
    this.from = new Map();   // where listening starts, in beats into the clip; not saved
    this.cards = new Map(); this.dragging = false; this.stale = false; this.beats = false;
    this.dockButton = button('', '', () => hooks.dock(), 'ml-icon');
    this.scroll = el('div', { className: 'ml-list' });
    this.title = el('b'); this.recordButton = button('', '', () => hooks.record());
    box.replaceChildren(el('div', { className: 'ml-top' }, this.title, this.recordButton, this.dockButton, button('\u00d7', 'Close', () => hooks.close(), 'ml-icon')), this.scroll);
    new ResizeObserver(() => this.drawAll()).observe(box);
  }

  // `list` is the whole collection; `beats`: show the beats of it, else the melodies.
  refresh(list = this.list, bar = this.bar, right = this.right, beats = this.beats) {
    this.list = list; this.bar = bar; this.right = right; this.beats = beats;
    const title = beats ? 'Beats for inspiration' : 'Melodies for inspiration';
    this.title.textContent = title; this.box.setAttribute('aria-label', title);
    this.recordButton.textContent = beats ? 'Build' : 'Record';
    this.recordButton.title = beats ? 'Open the Beat builder' : 'Record a melody';
    const kind = right ? 'bottom' : 'right';
    if (this.dockButton.dataset.kind !== kind) {
      this.dockButton.dataset.kind = kind; this.dockButton.innerHTML = dockIcon(kind);
      this.dockButton.title = right ? 'Dock at the bottom' : 'Dock at the right'; this.dockButton.setAttribute('aria-label', this.dockButton.title);
    }
    if (this.dragging) { this.stale = true; return; }   // (rebuilt when the card is let go)
    const scrolled = this.scroll.scrollTop;
    this.cards = new Map();
    const parts = [];
    const shown = this.shown();
    if (!shown.length) parts.push(el('p', { textContent: beats ? 'Nothing here yet. Save a beat from the Beat builder, or right-click a drum clip.'
      : 'Nothing here yet. Right-click a clip and choose "Add to Melodies for inspiration".' }));
    for (const group of grouped(shown)) {
      if (group.headed) { const h = el('h4', { textContent: group.category || 'No category' }); h.dataset.category = group.category; parts.push(h); }
      parts.push(el('div', { className: 'ml-grid' }, ...group.items.map((m) => this.card(m))));
    }
    this.scroll.replaceChildren(...parts);
    this.scroll.scrollTop = scrolled;
    this.drawAll();
  }

  shown() { return this.list.filter((m) => !!m.beat === this.beats); }

  card(m) {
    const bars = m.clip.length / Math.max(1, this.bar), whole = Math.abs(bars - Math.round(bars)) < 0.01;
    const name = el('b', { textContent: m.name, title: m.name + ' (double-click to rename)' });
    const play = button('', 'Listen', () => this.hooks.preview(m.id), 'ml-play');
    const canvas = el('canvas', { title: 'Click or drag: listening starts there' });
    const root = el('div', { className: 'ml-card' }, el('div', { className: 'ml-name' }, name, play),
      el('small', { textContent: `${instrumentLabel(m.sound.instrument)}, ${whole ? Math.round(bars) : bars.toFixed(1)} ${bars === 1 ? 'bar' : 'bars'}` }), canvas);
    root.dataset.id = m.id;
    const card = { m, root, canvas, play };
    this.cards.set(m.id, card);
    this.showPlay(card);
    name.ondblclick = (e) => this.hooks.rename(m.id, e.clientX, e.clientY);
    root.oncontextmenu = (e) => { e.preventDefault(); this.menu(m, e.clientX, e.clientY); };
    root.onpointerdown = (e) => {
      if (e.button || e.target === play) return;
      if (e.target === canvas) this.mark(card, e); else this.press(card, e);
    };
    return root;
  }
  showPlay(card) {
    const on = card.m.id === this.playing;
    card.play.classList.toggle('on', on); card.play.title = on ? 'Stop' : 'Listen'; card.play.setAttribute('aria-label', card.play.title);
  }

  menu(m, x, y) {
    const names = categoriesOf(this.shown());
    popupMenu(x, y, [
      [m.id === this.playing ? 'Stop' : 'Listen', () => this.hooks.preview(m.id)],
      ['Add to the active track', () => this.hooks.add(m.id)],
      ['Edit...', () => this.hooks.open(m.id)],
      ['Rename...', () => this.hooks.rename(m.id, x, y)],
      ['Category', { sub: [['No category', () => this.hooks.category(m.id, ''), { checked: !m.category }],
        ...names.map((n) => [n, () => this.hooks.category(m.id, n), { checked: m.category === n }]),
        null, ['New category...', () => this.hooks.newCategory(m.id, x, y)]] }],
      null,
      ['Delete...', () => this.hooks.remove(m.id, x, y)],
    ]);
  }

  // Follows a held pointer until it is let go.
  follow(e, move, up) {
    const id = e.pointerId;
    const on = (ev) => { if (ev.pointerId === id) move(ev); };
    const off = (ev) => {
      if (ev.pointerId !== id) return;
      window.removeEventListener('pointermove', on, true); window.removeEventListener('pointerup', off, true); window.removeEventListener('pointercancel', off, true);
      up(ev);
    };
    window.addEventListener('pointermove', on, true); window.addEventListener('pointerup', off, true); window.addEventListener('pointercancel', off, true);
  }

  // The start marker goes to the pointer, in quarter beats; let go, it is listened to from there.
  mark(card, e) {
    e.preventDefault();
    const set = (ev) => {
      const x = pointIn(card.canvas, ev).x, length = card.m.clip.length;
      this.from.set(card.m.id, Math.max(0, Math.min(Math.max(0, length - 0.25), Math.round(x / Math.max(1, card.canvas.offsetWidth) * length * 4) / 4)));
      this.draw(card);
    };
    set(e);
    this.follow(e, set, (ev) => { if (ev.type === 'pointerup') this.hooks.play(card.m.id); });
  }

  // Where a card let go at (x, y) goes: { category } (a heading), { to: id } (a card), { outside } or nothing.
  target(id, x, y) {
    const at = document.elementFromPoint(x, y);
    if (!at || !this.box.contains(at)) return { outside: true };
    const head = at.closest('h4');
    if (head) return { category: head.dataset.category };
    let over = at.closest('.ml-card')?.dataset.id;
    const all = [...this.cards.values()];
    if (!over && this.scroll.contains(at) && all.length && y > Math.max(...all.map((c) => c.root.getBoundingClientRect().bottom))) over = this.scroll.querySelectorAll('.ml-card')[all.length - 1].dataset.id;
    return over && over !== id ? { to: over } : {};
  }
  press(card, e) {
    const start = { x: e.clientX, y: e.clientY }, id = card.m.id;
    if (e.pointerType === 'mouse') e.preventDefault();
    const clear = () => { for (const c of this.cards.values()) c.root.classList.remove('drop'); for (const h of this.scroll.querySelectorAll('h4')) h.classList.remove('drop'); };
    this.follow(e, (ev) => {
      if (!this.dragging && Math.hypot(ev.clientX - start.x, ev.clientY - start.y) < 6) return;
      this.dragging = true; document.body.classList.add('ml-dragging');
      const t = this.target(id, ev.clientX, ev.clientY);
      clear();
      if (t.to) this.cards.get(t.to)?.root.classList.add('drop');
      if (t.category !== undefined) [...this.scroll.querySelectorAll('h4')].find((h) => h.dataset.category === t.category)?.classList.add('drop');
      this.hooks.drag(id, ev.clientX, ev.clientY);
    }, (ev) => {
      if (!this.dragging) return;
      this.dragging = false; document.body.classList.remove('ml-dragging'); clear();
      this.hooks.dragEnd();
      if (ev.type === 'pointerup') {
        const t = this.target(id, ev.clientX, ev.clientY);
        if (t.outside) this.hooks.drop(id, ev.clientX, ev.clientY);
        else if (t.category !== undefined) this.hooks.category(id, t.category);
        else if (t.to) this.hooks.reorder(id, t.to);
      }
      if (this.stale) { this.stale = false; this.refresh(); }
    });
  }

  // The card that is being listened to (null: none); its button shows "stop".
  setPlaying(id) {
    if (id === this.playing) return;
    this.playing = id; this.position = -1;
    for (const card of this.cards.values()) { this.showPlay(card); this.draw(card); }
  }
  setPosition(beats) {
    this.position = beats;
    const card = this.cards.get(this.playing);
    if (card) this.draw(card);
  }

  drawAll() { for (const card of this.cards.values()) this.draw(card); }
  // The notes as small bars (a looped clip repeats its pattern), the start marker and the playhead.
  draw({ m, canvas }) {
    const w = canvas.offsetWidth, h = canvas.offsetHeight, dpr = 2;
    if (!w || !h) return;
    if (canvas.width !== w * dpr || canvas.height !== h * dpr) { canvas.width = w * dpr; canvas.height = h * dpr; }
    const ctx = canvas.getContext('2d'), c = m.clip, top = 5, high = h - top - 2;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0); ctx.clearRect(0, 0, w, h);
    const xAt = (beats) => 4 + Math.max(0, Math.min(1, beats / Math.max(0.001, c.length))) * (w - 8);
    if (c.notes.length) {
      const lo = Math.min(...c.notes.map((n) => n.pitch)), hi = Math.max(...c.notes.map((n) => n.pitch));
      const rows = Math.max(12, hi - lo + 1), rowH = high / rows, base = top + high - (rows - (hi - lo + 1)) * 0.5 * rowH;
      ctx.fillStyle = C.accent;
      const step = c.loop > 0 ? c.loop : c.length;
      for (let from = 0; from < c.length - 1e-9; from += Math.max(0.25, step))
        for (const n of c.notes) {
          const start = from + n.start, end = Math.min(c.length, start + n.length);
          if (end > start) ctx.fillRect(xAt(start), base - (n.pitch - lo + 1) * rowH, Math.max(2, xAt(end) - xAt(start) - 1), Math.max(2, rowH - 0.5));
        }
    }
    const x = xAt(this.from.get(m.id) ?? 0);
    ctx.fillStyle = C.text;
    ctx.beginPath(); ctx.moveTo(x - 4, 0); ctx.lineTo(x + 4, 0); ctx.lineTo(x, 6); ctx.fill();
    ctx.fillRect(x - 0.5, top, 1, high);
    if (m.id === this.playing && this.position >= 0 && this.position <= c.length) { ctx.fillStyle = C.play; ctx.fillRect(xAt(this.position) - 1, top - 2, 2, high + 4); }
  }
}

// Instrument picker in two columns: the types on the left, the instruments of one type on the right (a search lists all
// matches there). Pointing at an instrument (or moving to it with Tab / arrows) lends it to the track, so whatever is played
// then sounds it; a click chooses it; Esc or a click outside keeps the old one. A click (not the pointer) switches the type.
// Docked (`docked`), the same list stays open at the right side of the window and follows the highlighted track.
import { local, viewHeight } from './scale.mjs';
import { ITEMS, search } from './instruments.mjs';
import { HOLD_MS } from './touch.mjs';

const categories = (items) => [...new Set(items.map((it) => it.category))];
const button = (className, textContent) => Object.assign(document.createElement('button'), { type: 'button', className, textContent });

export class Picker {
  constructor(el, docked = false) {
    this.el = el; this.hooks = null; this.docked = docked;
    // capture phase: seen before the timeline's own handler, so the press that opens the picker does not close it again
    if (!docked) window.addEventListener('pointerdown', (e) => { if (this.hooks && !el.contains(e.target) && !e.target.closest('#kbwrap, .popup')) this.cancel(); }, true);
    else el.addEventListener('pointerleave', () => this.restore());   // nobody is browsing: no instrument is tried out
    el.addEventListener('keydown', (e) => this.key(e));
  }
  // hooks: { preview(i), cancel(), choose(i), pin?() (a button that docks the list at the right, or undocks it again),
  //   shut?() (an x next to it), leave?(),
  //   first? (entries listed before the instruments: the favourites), menu?(i, x, y) (right click or long press; true: it has one) }
  open(current, y, hooks) {
    // the docked list shows another track or choice: keep the search and the place
    const update = this.docked && this.hooks, search = update ? this.input.value : '', scrolled = update ? this.list.scrollTop : 0;
    this.hooks = hooks; this.current = current; this.previewed = current;
    this.items = [...(hooks.first ?? []), ...ITEMS];
    this.el.innerHTML = '<div class="top"><input type="search" placeholder="Search instruments..." aria-label="Search instruments">'
      + (hooks.pin ? `<button type="button" class="pin" title="${this.docked ? 'Show the list under the track header again' : 'Show this list at the right side of the window'}">${this.docked ? 'Undock' : 'Dock right'}</button>` : '')
      + (hooks.shut ? '<button type="button" class="shut" title="Close the list" aria-label="Close the list">\u00d7</button>' : '')
      + '</div><div class="cols"><div class="types"></div><div class="list"></div></div>'
      + '<div class="hint">Point at one and play to try it, click to choose.</div>';
    this.input = this.el.querySelector('input'); this.types = this.el.querySelector('.types'); this.list = this.el.querySelector('.list');
    this.input.oninput = () => this.fill();
    this.input.value = search;
    const pin = this.el.querySelector('.pin');
    if (pin) pin.onclick = () => hooks.pin();
    const shut = this.el.querySelector('.shut');
    if (shut) shut.onclick = () => hooks.shut();
    // room for the longest type, so the panel keeps its size while the types are browsed
    const all = categories(this.items);
    this.el.style.setProperty('--rows', Math.max(all.length, ...all.map((c) => this.items.filter((it) => it.category === c).length)));
    this.el.style.display = 'flex';
    if (this.docked) {   // (the window decides where it is and how high)
      this.fill();
      if (update) this.list.scrollTop = scrolled; else this.row()?.scrollIntoView({ block: 'center' });
      return;
    }
    this.el.style.maxHeight = viewHeight() - 140 + 'px';   // (the on-screen keyboard at the bottom stays usable)
    this.fill();
    this.el.style.top = Math.max(8, Math.min(local(y), viewHeight() - this.el.offsetHeight - 110)) + 'px';
    const row = this.row();
    row?.scrollIntoView({ block: 'center' }); row?.focus({ preventScroll: true });
    // (opened by a mouse press, the browser gives the canvas the focus right after this: take it back)
    setTimeout(() => { if (this.hooks === hooks) this.row()?.focus({ preventScroll: true }); });
  }
  fill() {
    const searching = !!this.input.value;
    this.shown = searching ? search(this.input.value, this.items) : this.items;
    this.lit = searching ? 0 : Math.max(0, this.shown.findIndex((it) => it.index === this.current));
    this.types.textContent = '';
    for (const category of categories(this.shown)) {
      const b = button('type' + (this.items.some((it) => it.category === category && it.index === this.current) ? ' active' : ''), category);
      b.onclick = b.onfocus = () => { if (this.shown[this.lit].category !== category) this.showType(category); };
      this.types.append(b);
    }
    this.listed = null;
    this.render();
  }
  // The right column follows the highlighted entry: its type, or every match of a search.
  render() {
    const at = this.shown[this.lit], group = this.input.value ? '' : at?.category;
    if (group !== this.listed) {
      this.listed = group; this.list.textContent = ''; this.list.scrollTop = 0;
      this.shown.forEach((it, k) => {
        if (group && it.category !== group) return;
        const b = button('item' + (it.index === this.current ? ' current' : ''), it.label);
        b.title = it.detail; b.dataset.index = it.index; b.dataset.at = k;
        b.onpointermove = () => { if (this.lit !== k || this.previewed !== it.index) { this.lit = k; this.render(); this.preview(); } };
        b.onfocus = () => { this.lit = k; this.render(); this.preview(); };
        b.onclick = () => { if (!this.held) this.pick(it.index); };
        this.menuOn(b, it.index);
        this.list.append(b);
      });
      if (!this.list.firstChild) this.list.textContent = 'Nothing found';
    }
    for (const b of this.list.children) b.classList.toggle('lit', +b.dataset.at === this.lit);
    for (const b of this.types.children) b.classList.toggle('on', b.textContent === at?.category);
  }
  // A row's own menu: right click, or a finger resting on it (not every browser turns that into a right click).
  menuOn(b, index) {
    const open = (x, y) => this.hooks?.menu?.(index, x, y);
    let timer = 0, from = null;
    const stop = () => { clearTimeout(timer); from = null; };
    b.oncontextmenu = (e) => { e.preventDefault(); stop(); open(e.clientX, e.clientY); };
    b.onpointerdown = (e) => {
      stop(); this.held = false;
      if (e.pointerType !== 'touch') return;
      from = { x: e.clientX, y: e.clientY };
      timer = setTimeout(() => { if (open(from.x, from.y)) { this.held = true; navigator.vibrate?.(15); } }, HOLD_MS);
    };
    b.addEventListener('pointermove', (e) => { if (from && Math.hypot(e.clientX - from.x, e.clientY - from.y) > 8) stop(); });
    b.onpointerup = b.onpointercancel = stop;
  }
  row() { return this.list.querySelector(`.item[data-at="${this.lit}"]`); }
  pick(index) {
    if (!this.docked) return this.close()?.choose(index);
    this.current = this.previewed = index;
    this.hooks?.choose(index);
    this.hooks?.leave?.();   // the keyboard goes back to the window
  }
  restore() { if (this.docked && this.hooks && this.previewed !== this.current) { this.previewed = this.current; this.hooks.cancel(); } }
  preview() {
    const it = this.shown[this.lit];
    if (it && it.index !== this.previewed) { this.previewed = it.index; this.hooks?.preview(it.index); }
  }
  // A type by mouse or finger: its current choice if it is in there, else its first entry.
  showType(category) {
    const focused = this.list.contains(document.activeElement);
    let k = this.shown.findIndex((it) => it.category === category && it.index === this.current);
    if (k < 0) k = this.shown.findIndex((it) => it.category === category);
    this.lit = k; this.render();
    this.row()?.scrollIntoView({ block: 'nearest' });
    // (the focused row may just have been replaced: keys must keep arriving here)
    if (focused && !this.list.contains(document.activeElement)) [...this.types.children].find((b) => b.textContent === category)?.focus({ preventScroll: true });
  }
  // Keyboard: moves the highlight to an entry; the focus goes along, except out of the search box.
  moveTo(k) {
    const typing = document.activeElement === this.input;
    this.lit = k; this.render();
    const row = this.row();
    row?.scrollIntoView({ block: 'nearest' });
    if (!typing) row?.focus({ preventScroll: true });
    this.preview();
  }
  key(e) {
    this.held = false;
    if (e.key === 'Escape') { e.stopPropagation(); if (!this.docked) return this.cancel(); this.restore(); return this.hooks?.leave?.(); }
    const n = this.shown.length, on = document.activeElement;
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
      e.preventDefault(); if (n) this.moveTo((this.lit + (e.key === 'ArrowDown' ? 1 : n - 1)) % n);
    } else if ((e.key === 'ArrowLeft' || e.key === 'ArrowRight') && !this.input.value) {
      e.preventDefault();
      const all = categories(this.shown), c = all[(all.indexOf(this.shown[this.lit].category) + (e.key === 'ArrowRight' ? 1 : all.length - 1)) % all.length];
      const own = this.shown.findIndex((it) => it.category === c && it.index === this.current);
      this.moveTo(own >= 0 ? own : this.shown.findIndex((it) => it.category === c));
    } else if (e.key === 'Enter' && !on.classList.contains('item')) {   // (a focused row is clicked by the browser)
      e.preventDefault(); if (n) this.pick(this.shown[this.lit].index);
    } else if (e.key.length === 1 && e.key !== ' ' && !e.ctrlKey && !e.metaKey && !e.altKey && on !== this.input) this.input.focus();   // typing searches
    e.stopPropagation();   // Space, Delete and the like must not reach the timeline
  }
  close() { const h = this.hooks; this.hooks = null; this.el.style.display = 'none'; return h; }
  cancel() { this.close()?.cancel(); }   // the engine goes back to the song as it is now
}

// Instrument picker: every category at once, as blocks in columns (category-blocks.mjs; a search shows the matching ones).
// A click (or Tab / arrows) lends an instrument to the track, so whatever is played then sounds it; its "Use" button, a
// double click or Enter chooses it; Esc or a click outside keeps the old one.
// Docked (`docked`), the same list stays open at the right side of the window and follows the highlighted track.
import { local, viewWidth, viewHeight } from './scale.mjs';
import { layoutBlocks, fitBlocks, sideways, familyColour } from './category-blocks.mjs';
import { ITEMS, search } from './instruments.mjs';
import { HOLD_MS } from './touch.mjs';
import { dockIcon } from './column.mjs';

const categories = (items) => [...new Set(items.map((it) => it.category))];
const node = (tag, className, textContent = '') => Object.assign(document.createElement(tag), { className, textContent });
const button = (className) => Object.assign(node('button', className), { type: 'button' });
// Columns are this wide at least (the popup is made wide enough for four to six); rows as high as fits, within these.
const COLUMN_W = 138, POPUP_COLUMN_W = 140, POPUP_MAX_H = 760, LOW_ROW = 16, HIGH_ROW = 21, ROW = 19;

export class Picker {
  constructor(el, docked = false) {
    this.el = el; this.hooks = null; this.docked = docked;
    // capture phase: seen before the timeline's own handler, so the press that opens the picker does not close it again
    if (!docked) window.addEventListener('pointerdown', (e) => { if (this.hooks && !el.contains(e.target) && !e.target.closest('#kbwrap, .popup')) this.cancel(); }, true);
    window.addEventListener('keydown', (e) => { if (e.key === 'Escape' && this.hooks && this.tried !== null && !el.contains(e.target)) { e.stopPropagation(); if (docked) this.restore(); else this.cancel(); } }, true);
    el.addEventListener('keydown', (e) => this.key(e));
    // another width (and docked: height): other columns
    this.watch = typeof ResizeObserver === 'undefined' ? null : new ResizeObserver(() => { if (this.hooks && this.sizeOf() !== this.laid) this.layout(); });
  }
  sizeOf() { return this.list.offsetWidth + (this.docked ? 'x' + this.list.offsetHeight : ''); }
  // hooks: { preview(i), cancel(), choose(i), pin?() (a button that docks the list at the right, or undocks it again),
  //   shut?() (an x next to it), leave?(),
  //   env? (a Set of the instruments for which the track has an envelope of its own: marked "ENV"),
  //   first? (entries listed before the instruments: the favourites), menu?(i, x, y) (right click or long press; true: it has one) }
  open(current, y, hooks) {
    // the docked list shows another track or choice: keep the search and the place
    const update = this.docked && this.hooks, search = update ? this.input.value : '', scrolled = update ? this.list.scrollTop : 0;
    this.hooks = hooks; this.current = current; this.previewed = current;
    if (!update) this.tried = null;
    if (this.tried === current) this.tried = null;
    this.items = [...(hooks.first ?? []), ...ITEMS];
    // each button docks to its side; on the side the list already is, it undocks
    const at = this.docked ? hooks.where ?? 'right' : null;
    const dockButton = (side, cls) => {
      const words = at === side ? 'Undock: show the list under the track header again' : `Dock ${side}: show this list at the ${side === 'right' ? 'right side' : 'bottom'} of the window`;
      return `<button type="button" class="${cls}" title="${words}" aria-label="${words}">${dockIcon(at === side ? 'undock' : side)}</button>`;
    };
    this.el.innerHTML = '<div class="top"><input type="search" placeholder="Search instruments..." aria-label="Search instruments">'
      + (hooks.pinBottom ? dockButton('bottom', 'pin low') : '') + (hooks.pin ? dockButton('right', 'pin side') : '')
      + (hooks.shut ? '<button type="button" class="shut" title="Close the list" aria-label="Close the list">\u00d7</button>' : '')
      + '</div><div class="list"></div>'
      + '<div class="hint">Click one and play to try it; Use or double-click to choose.</div>';
    this.input = this.el.querySelector('input'); this.list = this.el.querySelector('.list');
    this.input.oninput = () => this.fill();
    this.input.value = search;
    const pin = this.el.querySelector('.pin.side'), low = this.el.querySelector('.pin.low');
    if (pin) pin.onclick = () => hooks.pin();
    if (low) low.onclick = () => hooks.pinBottom();
    const shut = this.el.querySelector('.shut');
    if (shut) shut.onclick = () => hooks.shut();
    this.list.tabIndex = -1;   // (keys arrive without a row being marked)
    this.list.onpointerleave = () => this.unlight();
    this.list.onpointermove = (e) => { if (e.target === this.list) this.unlight(); };
    this.el.style.display = 'flex';
    this.watch?.disconnect(); this.watch?.observe(this.list);
    if (this.docked) {   // (the window decides where it is and how high)
      this.fill();
      if (update) this.list.scrollTop = scrolled; else this.row()?.scrollIntoView({ block: 'center' });
      return;
    }
    // (the on-screen keyboard at the bottom stays usable)
    const reserve = document.getElementById('kbwrap')?.offsetHeight ? 110 : 8;
    this.maxH = Math.min(POPUP_MAX_H, viewHeight() - reserve - 8);
    this.el.style.maxHeight = this.maxH + 'px';
    this.fill();
    this.el.style.top = Math.max(8, Math.min(local(y), viewHeight() - this.el.offsetHeight - reserve)) + 'px';
    this.row()?.scrollIntoView({ block: 'center' }); this.list.focus({ preventScroll: true });
    // (opened by a mouse press, the browser gives the canvas the focus right after this: take it back)
    setTimeout(() => { if (this.hooks === hooks) this.list.focus({ preventScroll: true }); });
  }
  fill() {
    const searching = !!this.input.value;
    this.shown = searching ? search(this.input.value, this.items) : this.items;
    // `lit` says which entry and type are listed; `rowLit` whether that entry is drawn as marked (a search marks its first hit)
    this.lit = searching ? 0 : Math.max(0, this.shown.findIndex((it) => it.index === this.current));
    this.rowLit = searching;
    this.list.textContent = ''; this.list.scrollTop = 0;
    this.grid = node('div', 'grid'); this.blocks = [];
    let k = 0;
    for (const category of categories(this.shown)) {
      const block = node('div', 'block' + (category === 'Favourites' ? ' fav' : ''));
      block.style.setProperty('--family', familyColour(category));
      block.append(node('div', 'kind', category));
      const entries = this.shown.filter((it) => it.category === category);
      for (const it of entries) block.append(this.entry(it, k++));
      this.blocks.push({ el: block, count: entries.length });
      this.grid.append(block);
    }
    if (this.shown.length) this.list.append(this.grid); else this.list.textContent = 'Nothing found';
    this.layout();
    this.render();
  }
  entry(it, k) {
    const b = button('item' + (it.index === this.current ? ' current' : ''));
    b.append(node('span', 'name', it.label));
    if (this.hooks.env?.has(it.index)) b.append(node('span', 'env', 'ENV'));
    if (it.category === 'Favourites') b.append(node('span', 'star', '\u2605'));
    b.title = it.detail; b.dataset.index = it.index; b.dataset.at = k;
    b.onpointermove = () => { if (this.lit !== k || !this.rowLit) { this.lit = k; this.rowLit = true; this.render(); } };
    b.onfocus = () => { this.lit = k; this.rowLit = true; this.render(); this.preview(); };
    // a mouse click or tap tries it; "Use", the second click of a double click and Enter (detail 0) choose it
    b.onclick = (e) => {
      if (this.held) return;
      if (e.detail !== 1 || e.target.classList?.contains('use')) return this.pick(it.index);
      this.lit = k; this.render(); this.preview();
      b.blur(); this.hooks?.leave?.();   // the computer keys play it
    };
    this.menuOn(b, it.index);
    return b;
  }
  // Puts the blocks into columns. The popup takes as few columns as show everything (four at least) and rows as high as
  // fit; on a touch screen the rows keep their finger size, and what does not fit scrolls.
  layout() {
    const counts = this.blocks.map((b) => b.count);
    this.list.style.removeProperty('--row');
    const fixed = parseFloat(getComputedStyle(this.el).getPropertyValue('--row')) || ROW, touch = fixed > HIGH_ROW;
    const chrome = () => this.el.offsetHeight - this.list.offsetHeight;
    let height = 0;
    if (!this.docked) {
      this.list.style.height = '0px';
      height = this.maxH - chrome() - 6;
      this.list.style.height = '';
      if (!document.body.classList.contains('phone')) {   // (there it is a sheet over the whole width)
        const room = viewWidth() - 16;
        for (let n = 4; n <= 6; ++n) {
          const wide = Math.min(room, n * POPUP_COLUMN_W + 12);
          this.el.style.width = wide + 'px';
          if (layoutBlocks(counts, this.columns(wide), touch ? fixed : ROW, (touch ? fixed : ROW) + 3).tallest <= height) break;
        }
      } else this.el.style.width = '';
    } else height = this.list.clientHeight - 6;
    const columns = this.columns(this.el.offsetWidth);
    const fit = touch ? layoutBlocks(counts, columns, fixed, fixed + 3)
      : fitBlocks(counts, columns, height, { high: HIGH_ROW, low: LOW_ROW, otherwise: ROW, headingExtra: 3 });
    this.list.style.setProperty('--row', fit.row + 'px');
    this.grid.style.height = fit.tallest + 'px';
    const width = (this.grid.clientWidth + 6) / columns;
    this.at = [];
    this.blocks.forEach((b, i) => {
      const { column, y } = fit.places[i], s = b.el.style;
      s.left = column * width + 'px'; s.top = y + 'px'; s.width = width - 6 + 'px'; s.height = fit.heights[i] + 'px';
      for (let n = 0; n < b.count; ++n) this.at.push({ x: column, y: y + fit.heading + n * fit.row });
    });
    this.laid = this.sizeOf();
  }
  columns(width) { return Math.max(1, Math.floor((width - 12) / COLUMN_W)); }
  render() {
    for (const b of this.list.querySelectorAll('.item')) b.classList.toggle('lit', this.rowLit && +b.dataset.at === this.lit);
    this.mark();
  }
  unlight() { if (this.rowLit) { this.rowLit = false; this.render(); } }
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
  // The tried row carries the "Use" button and the bars that move while it sounds.
  mark() {
    for (const b of this.list?.querySelectorAll('.item') ?? []) {
      const on = this.tried !== null && +b.dataset.index === this.tried, has = b.querySelector('.use');
      b.classList.toggle('trying', on);
      if (on && !has) {
        const bars = Object.assign(document.createElement('span'), { className: 'bars', innerHTML: '<i></i><i></i><i></i><i></i>' });
        const use = Object.assign(document.createElement('span'), { className: 'use', textContent: 'Use' });
        b.append(use, bars);
      } else if (!on && has) { has.remove(); b.querySelector('.bars').remove(); }
    }
  }
  sounding(on) { this.el.classList.toggle('sounding', !!on); }
  // The engine was given the song again: it keeps what is being tried out.
  reapply() { if (this.hooks && this.tried !== null) this.hooks.preview(this.tried); }
  pick(index) {
    this.tried = null;
    if (!this.docked) return this.close()?.choose(index);
    this.current = this.previewed = index; this.mark();
    this.hooks?.choose(index);
    this.hooks?.leave?.();   // the keyboard goes back to the window
  }
  restore() { if (this.docked && this.hooks && this.tried !== null) { this.tried = null; this.previewed = this.current; this.mark(); this.hooks.cancel(); } }
  preview() {
    const it = this.shown[this.lit];
    if (!it || it.index === this.previewed) return;
    this.previewed = it.index; this.tried = it.index === this.current ? null : it.index;
    this.mark(); this.hooks?.preview(it.index);
  }
  // Keyboard: moves the highlight to an entry; the focus goes along, except out of the search box.
  moveTo(k) {
    const typing = document.activeElement === this.input;
    this.lit = k; this.rowLit = true; this.render();
    const row = this.row();
    row?.scrollIntoView({ block: 'nearest' });
    if (k === 0) this.list.scrollTop = 0;   // the heading comes into view too
    if (!typing) row?.focus({ preventScroll: true });
    this.preview();
  }
  key(e) {
    this.held = false;
    if (e.key === 'Escape') { e.stopPropagation(); if (!this.docked) return this.cancel(); this.restore(); return this.hooks?.leave?.(); }
    const n = this.shown.length, on = document.activeElement;
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
      e.preventDefault(); if (n) this.moveTo(this.rowLit ? (this.lit + (e.key === 'ArrowDown' ? 1 : n - 1)) % n : this.lit);
    } else if ((e.key === 'ArrowLeft' || e.key === 'ArrowRight') && !this.input.value) {
      e.preventDefault();
      if (n) this.moveTo(sideways(this.at, this.lit, e.key === 'ArrowRight' ? 1 : -1));
    } else if (e.key === 'Enter' && !on.classList.contains('item')) {   // (a focused row is clicked by the browser)
      e.preventDefault(); if (n && this.rowLit) this.pick(this.shown[this.lit].index);   // only what is seen to be marked
    } else if (e.key === 'Enter' && !on.classList.contains('lit')) {
      e.preventDefault();
    } else if (e.key.length === 1 && e.key !== ' ' && !e.ctrlKey && !e.metaKey && !e.altKey && on !== this.input) this.input.focus();   // typing searches
    e.stopPropagation();   // Space, Delete and the like must not reach the timeline
  }
  close() { const h = this.hooks; this.hooks = null; this.tried = null; this.el.style.display = 'none'; return h; }
  cancel() { this.close()?.cancel(); }   // the engine goes back to the song as it is now
}

// Instrument picker in two columns: the types on the left, the instruments of one type on the right (a search lists all
// matches there). Pointing at an instrument (or moving to it with Tab / arrows) lends it to the track, so whatever is played
// then sounds it; a click chooses it; Esc or a click outside keeps the old one.
import { local, viewHeight } from './scale.mjs';
import { ITEMS, search } from './instruments.mjs';

const categories = (items) => [...new Set(items.map((it) => it.category))];
const button = (className, textContent) => Object.assign(document.createElement('button'), { type: 'button', className, textContent });

export class Picker {
  constructor(el) {
    this.el = el; this.hooks = null;
    // capture phase: seen before the timeline's own handler, so the press that opens the picker does not close it again
    window.addEventListener('pointerdown', (e) => { if (this.hooks && !el.contains(e.target) && !e.target.closest('#kbwrap')) this.cancel(); }, true);
    el.addEventListener('keydown', (e) => this.key(e));
  }
  open(current, y, hooks) {
    this.hooks = hooks; this.current = current; this.previewed = current;
    this.el.innerHTML = '<input type="search" placeholder="Type to search instruments..." aria-label="Search instruments">'
      + '<div class="cols"><div class="types"></div><div class="list"></div></div>'
      + '<div class="hint">Point at one and play to try it, click to choose.</div>';
    this.input = this.el.querySelector('input'); this.types = this.el.querySelector('.types'); this.list = this.el.querySelector('.list');
    this.input.oninput = () => this.fill();
    // room for the longest type, so the panel keeps its size while the types are browsed
    const all = categories(ITEMS);
    this.el.style.setProperty('--rows', Math.max(all.length, ...all.map((c) => ITEMS.filter((it) => it.category === c).length)));
    this.el.style.display = 'flex';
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
    this.shown = searching ? search(this.input.value) : ITEMS;
    this.lit = searching ? 0 : Math.max(0, this.shown.findIndex((it) => it.index === this.current));
    this.types.textContent = '';
    for (const category of categories(this.shown)) {
      const b = button('type', category);
      b.onpointermove = () => { if (this.shown[this.lit].category !== category) this.showType(category); };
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
        b.onclick = () => this.close()?.choose(it.index);
        this.list.append(b);
      });
      if (!this.list.firstChild) this.list.textContent = 'Nothing found';
    }
    for (const b of this.list.children) b.classList.toggle('lit', +b.dataset.at === this.lit);
    for (const b of this.types.children) b.classList.toggle('on', b.textContent === at?.category);
  }
  row() { return this.list.querySelector(`.item[data-at="${this.lit}"]`); }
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
    if (e.key === 'Escape') { e.stopPropagation(); return this.cancel(); }
    const n = this.shown.length, on = document.activeElement;
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
      e.preventDefault(); if (n) this.moveTo((this.lit + (e.key === 'ArrowDown' ? 1 : n - 1)) % n);
    } else if ((e.key === 'ArrowLeft' || e.key === 'ArrowRight') && !this.input.value) {
      e.preventDefault();
      const all = categories(this.shown), c = all[(all.indexOf(this.shown[this.lit].category) + (e.key === 'ArrowRight' ? 1 : all.length - 1)) % all.length];
      const own = this.shown.findIndex((it) => it.category === c && it.index === this.current);
      this.moveTo(own >= 0 ? own : this.shown.findIndex((it) => it.category === c));
    } else if (e.key === 'Enter' && !on.classList.contains('item')) {   // (a focused row is clicked by the browser)
      e.preventDefault(); if (n) this.close()?.choose(this.shown[this.lit].index);
    } else if (e.key.length === 1 && e.key !== ' ' && !e.ctrlKey && !e.metaKey && !e.altKey && on !== this.input) this.input.focus();   // typing searches
    e.stopPropagation();   // Space, Delete and the like must not reach the timeline
  }
  close() { const h = this.hooks; this.hooks = null; this.el.style.display = 'none'; return h; }
  cancel() { this.close()?.cancel(); }   // the engine goes back to the song as it is now
}

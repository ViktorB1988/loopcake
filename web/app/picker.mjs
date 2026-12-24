// Instrument picker: a searchable list by category. Pointing at an instrument (or moving to it with Tab / arrows) lends it to the
// track, so whatever is played then sounds it; a click chooses it; Esc or a click outside keeps the old one.
import { local, viewHeight } from './scale.mjs';
import { ITEMS, search } from './instruments.mjs';

export class Picker {
  constructor(el) {
    this.el = el; this.hooks = null;
    // capture phase: seen before the timeline's own handler, so the press that opens the picker does not close it again
    window.addEventListener('pointerdown', (e) => { if (this.hooks && !el.contains(e.target) && !e.target.closest('#kbwrap')) this.cancel(); }, true);
    el.addEventListener('keydown', (e) => this.key(e));
  }
  open(current, y, hooks) {
    this.hooks = hooks; this.current = current;
    this.el.innerHTML = '<input type="search" placeholder="Type to search instruments..." aria-label="Search instruments"><div class="list"></div>'
      + '<div class="hint">Point at one and play to try it, click to choose.</div>';
    this.input = this.el.querySelector('input'); this.list = this.el.querySelector('.list');
    this.input.oninput = () => this.fill();
    this.el.style.display = 'flex';
    const height = Math.min(460, viewHeight() - 140);   // (the on-screen keyboard at the bottom stays usable)
    this.el.style.height = height + 'px';
    this.el.style.top = Math.max(8, Math.min(local(y), viewHeight() - height - 110)) + 'px';
    this.fill();
    const row = this.list.querySelector('.current');
    row?.scrollIntoView({ block: 'center' }); row?.focus({ preventScroll: true });
  }
  fill() {
    this.list.textContent = '';
    let category = '';
    for (const it of this.input.value ? search(this.input.value) : ITEMS) {
      if (it.category !== category) { category = it.category; const h = document.createElement('h3'); h.textContent = category; this.list.append(h); }
      const b = document.createElement('button'), d = document.createElement('small');
      b.type = 'button'; b.className = 'item' + (it.index === this.current ? ' current' : ''); b.textContent = it.label;
      d.textContent = it.detail; b.append(d); b.dataset.index = it.index;
      b.onpointerenter = b.onfocus = () => this.hooks?.preview(it.index);
      b.onclick = () => this.close()?.choose(it.index);
      this.list.append(b);
    }
    if (!this.list.firstChild) this.list.textContent = 'Nothing found';
  }
  key(e) {
    if (e.key === 'Escape') { e.stopPropagation(); return this.cancel(); }
    const rows = [...this.list.querySelectorAll('.item')], at = rows.indexOf(document.activeElement);
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
      e.preventDefault(); rows[Math.max(0, Math.min(rows.length - 1, at + (e.key === 'ArrowDown' ? 1 : -1)))]?.focus();
    } else if (e.key === 'Enter' && document.activeElement === this.input) rows[0]?.click();
    e.stopPropagation();   // Space, Delete and the like must not reach the timeline
  }
  close() { const h = this.hooks; this.hooks = null; this.el.style.display = 'none'; return h; }
  cancel() { this.close()?.cancel(); }   // the engine goes back to the song as it is now
}

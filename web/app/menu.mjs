import { local } from './scale.mjs';
import { submenu, closeSubmenu } from './popup.mjs';

// The menu bar (as in the desktop app): menus = [[title, [[label, shortcut, action, enabled?, checked?] or null (a line), ...]], ...]
export function menuBar(bar, menus) {
  let open = null;
  const close = () => { open?.box.remove(); open?.head.classList.remove('on'); open = null; };
  const show = (head, items) => {
    close();
    const box = document.createElement('div'); box.className = 'menu';
    for (const item of items) {
      if (!item) { box.append(document.createElement('hr')); continue; }
      const [label, key, action, enabled, checked] = item, b = document.createElement('button'), k = document.createElement('kbd');
      b.type = 'button'; b.textContent = (checked?.() ? '\u2713 ' : '') + label; k.textContent = key; b.append(k); b.disabled = !!enabled && !enabled();
      if (action.sub) { k.textContent = '\u25b8'; if (!b.disabled) submenu(box, b, action.sub, close); }   // { sub: items }: a second level
      else { b.onclick = () => { close(); action(); }; b.onpointerenter = () => closeSubmenu(box); }
      box.append(b);
    }
    const r = head.getBoundingClientRect(); box.style.left = local(r.left) + 'px'; box.style.top = local(r.bottom) + 2 + 'px';
    document.body.append(box); head.classList.add('on'); open = { box, head };
  };
  const title = document.createElement('span'); title.className = 'title'; title.textContent = 'Loopcake'; bar.append(title);
  for (const [name, items] of menus) {
    const head = document.createElement('button'); head.type = 'button'; head.textContent = name;
    head.onclick = () => (open?.head === head ? close() : show(head, items));
    head.onpointerenter = () => { if (open && open.head !== head) show(head, items); };
    bar.append(head);
  }
  window.addEventListener('pointerdown', (e) => { if (open && !open.box.contains(e.target) && !bar.contains(e.target)) close(); }, true);
  window.addEventListener('keydown', (e) => { if (open && e.key === 'Escape') { e.stopImmediatePropagation(); close(); } }, true);
}

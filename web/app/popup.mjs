// Small popup menu and text prompt used by the right-click menus (no blocking browser dialogs).
import { local, viewWidth, viewHeight } from './scale.mjs';
let open = null;
export function closePopup() { open?.remove(); open = null; }
export const popupOpen = () => !!open;

function place(box, x, y) {
  document.body.append(box); open = box;
  box.addEventListener('contextmenu', (e) => e.preventDefault());   // (it opens under the pointer of the right click)
  box.style.left = Math.max(0, Math.min(local(x), viewWidth() - box.offsetWidth - 4)) + 'px';
  box.style.top = Math.max(0, Math.min(local(y), viewHeight() - box.offsetHeight - 4)) + 'px';
}

// Makes `button` of the menu `box` open a second menu beside it, on hover or click (a second level, as in the desktop app).
// items: a list (or a function returning one) as for popupMenu; done() closes the whole menu before an item acts.
export function submenu(box, button, items, done) {
  const show = () => {
    if (box.sub?.owner === button) return;
    closeSubmenu(box);
    const sub = document.createElement('div'); sub.className = 'menu sub'; sub.owner = button;
    for (const item of typeof items === 'function' ? items() : items) {
      if (!item) { sub.append(document.createElement('hr')); continue; }
      const [label, action, o = {}] = item, b = document.createElement('button');
      b.type = 'button'; b.textContent = (o.checked ? '\u2713 ' : '') + label; b.disabled = o.enabled === false;
      b.onclick = () => { done(); action(); };
      sub.append(b);
    }
    box.append(sub); box.sub = sub; button.classList.add('open');   // (inside the box: a press in it is a press in the menu)
    const r = button.getBoundingClientRect(), left = local(r.left), right = local(r.right) + 2;
    const x = right + sub.offsetWidth <= viewWidth() - 4 ? right : left - sub.offsetWidth - 2;
    sub.style.left = Math.max(0, x) + 'px';
    sub.style.top = Math.max(0, Math.min(local(r.top) - 5, viewHeight() - sub.offsetHeight - 4)) + 'px';
  };
  button.classList.add('parent');
  button.addEventListener('pointerenter', (e) => { if (e.pointerType !== 'touch') show(); });
  button.addEventListener('click', show);
}
export function closeSubmenu(box) { box.sub?.owner.classList.remove('open'); box.sub?.remove(); box.sub = null; }

// items: [label, action, { enabled, checked, shortcut }] (action may be { sub: items }: a second level) or null (a line) or a plain string (a heading)
export function popupMenu(x, y, items) {
  closePopup();
  const box = document.createElement('div'); box.className = 'menu popup';
  for (const item of items) {
    if (item instanceof Node) { box.append(item); continue; }
    if (item === null) { box.append(document.createElement('hr')); continue; }
    if (typeof item === 'string') { const h = document.createElement('small'); h.textContent = item; box.append(h); continue; }
    const [label, action, o = {}] = item, b = document.createElement('button'), k = document.createElement('kbd');
    b.type = 'button'; b.textContent = (o.checked ? '\u2713 ' : '') + label; k.textContent = o.shortcut ?? ''; b.append(k);
    b.disabled = o.enabled === false;
    if (action.sub) { k.textContent = '\u25b8'; if (!b.disabled) submenu(box, b, action.sub, closePopup); }
    else { b.onclick = () => { closePopup(); action(); }; b.onpointerenter = () => closeSubmenu(box); }
    box.append(b);
  }
  place(box, x, y);
}

// Asks for a line of text; Enter accepts, Escape or a click elsewhere cancels.
export function popupText(x, y, label, value, accept, max = 40) {
  closePopup();
  const box = document.createElement('div'); box.className = 'menu popup text';
  const h = document.createElement('small'); h.textContent = label;
  const input = document.createElement('input'); input.type = 'text'; input.value = value; input.maxLength = max;
  box.append(h, input);
  input.addEventListener('keydown', (e) => {
    e.stopPropagation();
    if (e.key === 'Escape') closePopup();
    else if (e.key === 'Enter') { closePopup(); accept(input.value.trim()); }
  });
  place(box, x, y);
  input.focus(); input.select();
}

window.addEventListener('pointerdown', (e) => { if (open && !open.contains(e.target)) closePopup(); }, true);
window.addEventListener('keydown', (e) => { if (open && e.key === 'Escape') { closePopup(); e.stopImmediatePropagation(); e.preventDefault(); } }, true);

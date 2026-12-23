// Small popup menu and text prompt used by the right-click menus (no blocking browser dialogs).
let open = null;
export function closePopup() { open?.remove(); open = null; }
export const popupOpen = () => !!open;

function place(box, x, y) {
  document.body.append(box); open = box;
  box.addEventListener('contextmenu', (e) => e.preventDefault());   // (it opens under the pointer of the right click)
  box.style.left = Math.max(0, Math.min(x, window.innerWidth - box.offsetWidth - 4)) + 'px';
  box.style.top = Math.max(0, Math.min(y, window.innerHeight - box.offsetHeight - 4)) + 'px';
}

// items: [label, action, { enabled, checked, shortcut }] or null (a line) or a plain string (a heading)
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
    b.onclick = () => { closePopup(); action(); };
    box.append(b);
  }
  place(box, x, y);
}

// Asks for a line of text; Enter accepts, Escape or a click elsewhere cancels.
export function popupText(x, y, label, value, accept) {
  closePopup();
  const box = document.createElement('div'); box.className = 'menu popup text';
  const h = document.createElement('small'); h.textContent = label;
  const input = document.createElement('input'); input.type = 'text'; input.value = value; input.maxLength = 40;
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

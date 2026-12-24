// Interface size (View menu): the whole page is scaled, like the setting of the Windows app.
// Events and getBoundingClientRect() speak in screen pixels, styles and canvas drawing in the page's own, smaller or
// larger, pixels: local() turns the first into the second.
export let uiScale = 1;
export function setUiScale(percent, root = globalThis.document?.documentElement) {
  uiScale = percent / 100;
  if (!root) return;
  root.classList.toggle('scaled', uiScale !== 1);
  root.style.setProperty('--ui', uiScale);
}
export const local = (v) => v / uiScale;
export const viewWidth = () => local(window.innerWidth);
export const viewHeight = () => local(window.innerHeight);
// The pointer's place inside an element.
export const pointIn = (el, e) => { const r = el.getBoundingClientRect(); return { x: local(e.clientX - r.left), y: local(e.clientY - r.top) }; };

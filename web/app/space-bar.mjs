// Space is play / stop wherever the keyboard focus is: in a panel, a list, a dialog, on a button or a slider (as the hook
// in Source/Main.cpp and MainComponent::spaceBar in the desktop app). Only what is being typed into keeps it.
const TEXT_TYPES = ['text', 'password', 'search', 'email', 'url', 'tel'];

const typedInto = (el) => !!el && ((el.tagName === 'TEXTAREA' || (el.tagName === 'INPUT' && TEXT_TYPES.includes(el.type))) ? el.value !== ''   // (an empty search box has no use for a space)
  : !!el.isContentEditable && el.textContent !== '');

// Is this key press the space bar's to take? (With Ctrl, Shift or Alt it is left alone.)
export const takesSpace = (e) => e.key === ' ' && !e.ctrlKey && !e.metaKey && !e.altKey && !e.shiftKey && !e.isComposing && !typedInto(e.target);

// Listens before the panels do (capture). A held key acts once.
export function spaceBar(target, press) {
  let taken = false;
  target.addEventListener('keydown', (e) => {
    if (!takesSpace(e)) return;
    e.preventDefault(); e.stopImmediatePropagation(); taken = true;   // (no click on a focused button, no scrolling)
    if (!e.repeat) press();
  }, true);
  // Firefox clicks a focused button when the key comes up.
  target.addEventListener('keyup', (e) => { if (e.key === ' ' && taken) { taken = false; e.preventDefault(); } }, true);
}

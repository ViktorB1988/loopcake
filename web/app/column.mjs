// What is docked at the right side of the window (as in the desktop app): the instrument list, the Sound view, or the
// Sound view below the list. No DOM.
export const SIDE_LEAST = 150;   // either of the two stays usable
export const SIDE_GAP = 14;      // between the track view and the panels at the right (also in index.html)

// How high the two are in a column of `height`. `content`: what the Sound view needs; `wanted`: the height dragged to
// (0 = as much as it needs, up to three fifths). The two borders lie on each other: one line between them.
export function splitColumn(height, content, wanted, listed, sound) {
  if (!sound) return { list: listed ? height : 0, sound: 0 };
  if (!listed) return { list: 0, sound: height };
  const want = wanted > 0 ? wanted : Math.min(content, Math.floor(height * 3 / 5));
  const h = Math.min(Math.max(want, SIDE_LEAST), Math.max(SIDE_LEAST, height - SIDE_LEAST));
  return { list: height - h, sound: h + 1 };
}

// The dock buttons show a picture; the words are the tooltip.
const PICTURES = {
  // a window with the part filled where the view goes
  right: '<rect x="1" y="1" width="13" height="11" rx="1.5"/><path d="M9 1h5v11H9z" fill="currentColor"/>',
  bottom: '<rect x="1" y="1" width="13" height="11" rx="1.5"/><path d="M1 7.5h13V12H1z" fill="currentColor"/>',
  // a window coming loose: an open frame and an arrow out of its corner
  undock: '<path d="M5 3H1v9h10V8M6 8l8-7M9 1h5v5"/>',
};
export const dockIcon = (kind) => `<svg class="dockicon" width="15" height="13" viewBox="0 0 15 13" fill="none" stroke="currentColor" stroke-width="1.3" aria-hidden="true">${PICTURES[kind]}</svg>`;

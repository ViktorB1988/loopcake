// The categories of an instrument overview as blocks: in order, each one whole in a column, with a dot in its family's
// colour (as Source/CategoryBlocks.h; used by the instrument list and the melody recorder). No DOM: tested by
// web/test_instruments.mjs.
export const BLOCK_GAP = 8, BLOCK_PAD = 5;   // between two blocks, and under a block's last entry

// Where blocks of these heights go so that the longest of `columns` columns is as short as it can be.
// { places: [{ column, y }], tallest }
export function pack(heights, columns) {
  const places = heights.map(() => ({ column: 0, y: 0 }));
  let tallest = 0;
  const flow = (limit) => {
    let column = 0, y = 0;
    tallest = 0;
    heights.forEach((h, i) => {
      if (y > 0 && y + h > limit) { ++column; y = 0; }
      places[i] = { column, y };
      tallest = Math.max(tallest, y + h);
      y += h + BLOCK_GAP;
    });
    return column + 1;
  };
  let low = heights.reduce((a, h) => Math.max(a, h), 0), high = heights.reduce((a, h) => a + h + BLOCK_GAP, 0);
  while (high - low > 0.5) {
    const mid = (low + high) * 0.5;
    if (flow(mid) <= Math.max(1, columns)) high = mid; else low = mid;
  }
  flow(high);
  return { places, tallest };
}

// Blocks with `counts` entries each, in rows of `row` pixels under a heading of `heading`.
export function layoutBlocks(counts, columns, row, heading = row) {
  const heights = counts.map((n) => heading + n * row + BLOCK_PAD);
  return { row, heading, heights, ...pack(heights, columns) };
}

// The tallest rows (from `high` down to `low`) with which everything is seen at once; when none does it, rows of
// `otherwise` (and the blocks scroll). headingExtra: how much higher than a row the name of a category is.
export function fitBlocks(counts, columns, height, { high, low, step = 1, otherwise = low, headingExtra = 0 }) {
  for (let row = high; row >= low; row -= step) {
    const fit = layoutBlocks(counts, columns, row, row + headingExtra);
    if (fit.tallest <= height) return fit;
  }
  return layoutBlocks(counts, columns, otherwise, otherwise + headingExtra);
}

// Left / right: in the next column (step -1 or 1) that has entries, the one nearest in height to entry `from`.
// at: [{ x, y }] per entry. Returns `from` when there is none.
export function sideways(at, from, step) {
  const here = at[from];
  let best = -1;
  if (here) at.forEach((p, i) => {
    if ((p.x - here.x) * step <= 0) return;
    const b = at[best];
    if (!b || (p.x - b.x) * step < 0 || (p.x === b.x && Math.abs(p.y - here.y) < Math.abs(b.y - here.y))) best = i;
  });
  return best < 0 ? from : best;
}

const FAMILIES = {
  Favourites: '#ef9f27', Acid: '#97c459', Ambient: '#afa9ec', 'Pads and strings': '#afa9ec', Bass: '#ed93b1', Classic: '#85b7eb',
  'Leads and winds': '#85b7eb', Cyberpunk: '#5dcaa5', Dystopian: '#f0997b', Eerie: '#9f8fe0', 'Plucked and mallets': '#4fc3d9',
  'Synth brass': '#fac775', 'Wood and brass': '#d9a066', 'Wooden percussion': '#d9a066',
};
export const familyColour = (name) => FAMILIES[name] ?? '#9a93a8';   // noise

// Colours of the default "Midnight berry" theme (Source/Palette.h). Track colours are layers of the cake, notes are sprinkles.
export const C = {
  bg: '#2b1f38', text: '#fbeef8', dim: '#b9a3c4', control: '#473659', accent: '#ff85bd', alert: '#ff6b6b', edge: '#5a4670',
  deep: '#1f1629', gridBeat: '#7a62a0', gridSub: '#5f4a82', gridBar: '#b89ad8', playhead: '#fff0b8',
  panel: '#3a2c4a', panelEdge: '#6d5688', highlight: '#7a2f55', faint: '#8f7a9e', recording: '#d9453f', armedMark: '#f0b46a', muteWash: '#1c1c20',
  headerArmed: '#45304f', laneSunk: '#281e37', laneLit: '#3b2846',   // lanes are lane.darker(0.35); lit = 55 % towards laneArmed
  rollBg: '#1d1428', rowWhite: '#271b34', rowBlack: '#1d1428', rollSub: '#2f2340', rollBar: '#6e5a82',
};
export const SWATCHES = ['#f2799f', '#f594b8', '#ffb08a', '#ffcb8a', '#d79cf0', '#b49bf5', '#8f9df2', '#8cc4f2'];
export const SWATCH_NAMES = ['Cherry', 'Rose', 'Peach', 'Apricot', 'Orchid', 'Wisteria', 'Periwinkle', 'Ice'];
export const swatch = (i) => SWATCHES[((i % 8) + 8) % 8];
export const trackColour = (t) => swatch(t.colour >= 0 ? t.colour : 0);
const SPRINKLES = ['#ff85bd', '#ff9a8f', '#ffb877', '#ffd37a', '#ffe88a', '#c4e88a', '#8fe3b8', '#7fdcd8', '#8fc8ff', '#a9a8ff', '#c9a0ff', '#e79cf0'];
export const pitchColour = (pitch) => SPRINKLES[((pitch % 12) + 12) % 12];

export function alpha(hex, a) {   // '#rrggbb' -> 'rgba(...)'
  const n = parseInt(hex.slice(1), 16);
  return `rgba(${(n >> 16) & 255},${(n >> 8) & 255},${n & 255},${a})`;
}

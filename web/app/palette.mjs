// Colours of the themes (Source/Palette.h). Track colours are layers of the cake, notes are sprinkles. `C` is the theme in
// use; setTheme() overwrites it, so everything that reads it at drawing time follows.
export const THEME_NAMES = ['Midnight berry (dark)', 'Vanilla sponge (light)', 'Vanilla sponge (dark)'];
const THEMES = [
  { bg: '#2b1f38', text: '#fbeef8', dim: '#b9a3c4', control: '#473659', accent: '#ff85bd', alert: '#ff6b6b', amber: '#d9a43f', edge: '#5a4670',
    deep: '#1f1629', gridBeat: '#7a62a0', gridSub: '#5f4a82', gridBar: '#b89ad8', playhead: '#fff0b8',
    panel: '#3a2c4a', panelEdge: '#6d5688', highlight: '#7a2f55', faint: '#8f7a9e', recording: '#d9453f', armedMark: '#f0b46a', muteWash: '#1c1c20',
    headerArmed: '#45304f', laneSunk: '#281e37', laneLit: '#3b2846',   // lanes are lane.darker(0.35); lit = 55 % towards laneArmed
    rollBg: '#1d1428', rowWhite: '#271b34', rowBlack: '#1d1428', rollSub: '#2f2340', rollBar: '#6e5a82', card: '#30243f', accentOn: '#b65f87', play: '#f2799f', soundingNote: '#ffffff' },
  { bg: '#fff6ea', text: '#5a3a2e', dim: '#9c7a68', control: '#ffd9e6', accent: '#e8588a', alert: '#d6453f', amber: '#d9922f', edge: '#ecd2b8',
    deep: '#f1e2cf', gridBeat: '#ddc4ac', gridSub: '#e6d3bd', gridBar: '#bc9a80', playhead: '#6a3a20',
    panel: '#ffe6c8', panelEdge: '#d9b48c', highlight: '#ffc7d9', faint: '#b79a86', recording: '#d9453f', armedMark: '#e8588a', muteWash: '#e3d3bf',
    headerArmed: '#ffd5b8', laneSunk: '#ffeed8', laneLit: '#ffe4cb',
    rollBg: '#f6e6d2', rowWhite: '#fff1de', rowBlack: '#eedcc4', rollSub: '#e9d2b8', rollBar: '#b08a6a', card: '#fff0dd', accentOn: '#ffb3cf', play: '#e8588a', soundingNote: '#6a3a20' },
  { bg: '#2a1d17', text: '#fff1dc', dim: '#c4a58c', control: '#4d392d', accent: '#f4c987', alert: '#ff6b6b', amber: '#d9a43f', edge: '#5e4636',
    deep: '#251a14', gridBeat: '#665543', gridSub: '#5e4d3c', gridBar: '#9b8469', playhead: '#ffe9b8',
    panel: '#3a2a21', panelEdge: '#7a5c46', highlight: '#6a4a2e', faint: '#8a7060', recording: '#d9453f', armedMark: '#f4c987', muteWash: '#1c1410',
    headerArmed: '#3f2e24', laneSunk: '#35261e', laneLit: '#412f25',
    rollBg: '#1f1510', rowWhite: '#2b1e17', rowBlack: '#1f1510', rollSub: '#35261e', rollBar: '#8a6c52', card: '#33241c', accentOn: '#926f4c', play: '#f4c987', soundingNote: '#ffffff' },
];
export const C = { ...THEMES[0] };
let light = false;

export function setTheme(i) {
  const n = THEMES[i] ? i : 0;
  Object.assign(C, THEMES[n]); light = n === 1;
  if (typeof document === 'undefined') return n;
  const style = document.documentElement.style;
  for (const [k, v] of Object.entries(C)) style.setProperty('--' + k, v);
  style.colorScheme = light ? 'light' : 'dark';
  style.setProperty('--column', light ? '#0000000d' : '#0000002e');   // the ground under the instrument types
  return n;
}

export const SWATCHES = ['#f2799f', '#f594b8', '#ffb08a', '#ffcb8a', '#d79cf0', '#b49bf5', '#8f9df2', '#8cc4f2',
  '#8fe0a8', '#7fdcd8', '#c4e88a', '#ffe88a', '#ff8a80', '#e57ad8', '#d4b59a', '#b9c27a'];
export const SWATCH_NAMES = ['Cherry', 'Rose', 'Peach', 'Apricot', 'Orchid', 'Wisteria', 'Periwinkle', 'Ice',
  'Mint', 'Lagoon', 'Lime', 'Lemon', 'Coral', 'Fuchsia', 'Mocha', 'Olive'];
export const swatch = (i) => SWATCHES[((i % SWATCHES.length) + SWATCHES.length) % SWATCHES.length];
// The same swatches as strong colours for controller LEDs, where the soft screen tones would look alike.
const LEDS = ['#ff003c', '#ff3c82', '#ff5014', '#ff9600', '#be00ff', '#6e1eff', '#1428ff', '#0096ff',
  '#00ff5a', '#00ffc8', '#8cff00', '#ffe600', '#ff0000', '#ff00c8', '#964614', '#788200'];
export const ledColour = (i) => LEDS[i < 0 ? 0 : i % LEDS.length];
export const trackColour = (t) => swatch(t.colour >= 0 ? t.colour : 0);
const SPRINKLES = ['#ff85bd', '#ff9a8f', '#ffb877', '#ffd37a', '#ffe88a', '#c4e88a', '#8fe3b8', '#7fdcd8', '#8fc8ff', '#a9a8ff', '#c9a0ff', '#e79cf0'];
const darker = (hex) => '#' + [1, 3, 5].map((k) => Math.round(parseInt(hex.slice(k, k + 2), 16) / 1.35).toString(16).padStart(2, '0')).join('');
const DARK_SPRINKLES = SPRINKLES.map(darker);
export const pitchColour = (pitch) => (light ? DARK_SPRINKLES : SPRINKLES)[((pitch % 12) + 12) % 12];

export function alpha(hex, a) {   // '#rrggbb' -> 'rgba(...)'
  const n = parseInt(hex.slice(1), 16);
  return `rgba(${(n >> 16) & 255},${(n >> 8) & 255},${n & 255},${a})`;
}
// Between two '#rrggbb' colours: hex `a` with opacity `aa` turning into solid `b` as `level` goes from 0 to 1.
export function blend(a, aa, b, level) {
  const x = parseInt(a.slice(1), 16), y = parseInt(b.slice(1), 16), k = Math.min(1, Math.max(0, level));
  const mix = (s) => Math.round(((x >> s) & 255) * (1 - k) + ((y >> s) & 255) * k);
  return `rgba(${mix(16)},${mix(8)},${mix(0)},${aa + (1 - aa) * k})`;
}

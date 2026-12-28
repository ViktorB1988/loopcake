// The settings of this browser (View and Transport menus), kept in localStorage.
const STORE = 'loopcake.settings';
export const CLICK_STEPS = [[2, 'Half speed (every other beat)'], [1, 'Every beat'], [0.5, 'Double speed (1/8)'], [0.25, 'Four times (1/16)']];
export const FONT_PERCENTS = [85, 100, 115, 130];
export const UI_PERCENTS = Array.from({ length: 19 }, (_, k) => 70 + 5 * k);   // as in the Windows app
export const TRACK_PERCENTS = [70, 85, 100, 125, 150, 175, 200];
export const DOCK_MIN = 260, DOCK_MAX = 640;   // width of the docked instrument list
export const DOCK_LOW_MIN = 160, DOCK_LOW_MAX = 900;   // its height when it is docked at the bottom
const DEFAULTS = { countIn: true, clickStep: 1, theme: 0, fontPct: 100, trackPct: 100, uiPct: 100, followLine: false, followClip: false, cloudAutoSave: true, soundPinned: false, soundOpen: true, instrumentDock: false, instrumentDockClosed: false, dockWidth: 310, instrumentDockBottom: false, dockHeight: 350, melodiesBeats: false, soundRight: false, sideSoundHeight: 0, melodiesOpen: false, melodiesRight: true, melodiesWidth: 300 };

export function loadSettings(storage = globalThis.localStorage) {
  let stored = {};
  try { stored = JSON.parse(storage.getItem(STORE) ?? '{}') ?? {}; } catch { /* blocked or broken */ }
  const pick = (key, ok) => (ok(stored[key]) ? stored[key] : DEFAULTS[key]);
  return {
    countIn: pick('countIn', (v) => typeof v === 'boolean'),
    clickStep: pick('clickStep', (v) => CLICK_STEPS.some(([s]) => s === v)),
    theme: pick('theme', (v) => v === 0 || v === 1 || v === 2),
    fontPct: pick('fontPct', (v) => FONT_PERCENTS.includes(v)),
    uiPct: pick('uiPct', (v) => UI_PERCENTS.includes(v)),
    trackPct: pick('trackPct', (v) => TRACK_PERCENTS.includes(v)),
    followLine: pick('followLine', (v) => typeof v === 'boolean'),
    followClip: pick('followClip', (v) => typeof v === 'boolean'),
    cloudAutoSave: pick('cloudAutoSave', (v) => typeof v === 'boolean'),
    soundPinned: pick('soundPinned', (v) => typeof v === 'boolean'),
    instrumentDock: pick('instrumentDock', (v) => typeof v === 'boolean'),
    soundOpen: pick('soundOpen', (v) => typeof v === 'boolean'),
    instrumentDockClosed: pick('instrumentDockClosed', (v) => typeof v === 'boolean'),
    instrumentDockBottom: pick('instrumentDockBottom', (v) => typeof v === 'boolean'),
    dockHeight: pick('dockHeight', (v) => Number.isInteger(v) && v >= DOCK_LOW_MIN && v <= DOCK_LOW_MAX),
    melodiesBeats: pick('melodiesBeats', (v) => typeof v === 'boolean'),
    soundRight: pick('soundRight', (v) => typeof v === 'boolean'),
    sideSoundHeight: pick('sideSoundHeight', (v) => Number.isInteger(v) && v >= 0),
    dockWidth: pick('dockWidth', (v) => Number.isInteger(v) && v >= DOCK_MIN && v <= DOCK_MAX),
    melodiesOpen: pick('melodiesOpen', (v) => typeof v === 'boolean'),
    melodiesRight: pick('melodiesRight', (v) => typeof v === 'boolean'),
    melodiesWidth: pick('melodiesWidth', (v) => Number.isInteger(v) && v >= 230 && v <= 700),
  };
}
export function saveSettings(s, storage = globalThis.localStorage) { try { storage.setItem(STORE, JSON.stringify(s)); } catch { /* storage blocked */ } }

// Font size: every canvas font goes through the context's `font` setter, so scaling it there reaches all drawing.
export function scaleCanvasFonts(percent) {
  const proto = globalThis.CanvasRenderingContext2D?.prototype;
  if (!proto) return;
  const own = scaleCanvasFonts.original ??= Object.getOwnPropertyDescriptor(proto, 'font');
  Object.defineProperty(proto, 'font', {
    configurable: true, get: own.get,
    set(v) { own.set.call(this, String(v).replace(/([\d.]+)px/, (_, n) => (n * percent) / 100 + 'px')); },
  });
}

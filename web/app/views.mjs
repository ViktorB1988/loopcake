// Every project keeps its own view (track height, zoom, scroll position, selected track), as in the Windows app. It is not part
// of the project file and changing it never marks a song unsaved: it travels with the tab (loopcake.tabs) and, for a song that
// can be opened again, is kept here by cloud project and by file. No DOM: tested by web/test_views.mjs.
const STORE = 'loopcake.views', KEEP = 200;   // (the projects looked at longest ago are forgotten)

export function captureView({ timeline, roll, steps, armed, trackPct }) {
  return { trackPct, ppb: timeline.ppb, viewStart: timeline.viewStart, scrollY: timeline.scrollY,
    rollPpb: roll.userPpb, cellW: steps.cellW, stepRowH: steps.rowH, armed };
}

// Puts a view on screen. A project never looked at (no view) keeps zoom and height as they are and starts at the beginning.
// The result is what the caller has to apply itself: { trackPct, armed }, each undefined when the view says nothing.
export function applyView(view, { timeline, roll, steps }) {
  const num = (x, lo, hi) => (Number.isFinite(x) ? Math.min(hi, Math.max(lo, x)) : undefined);
  timeline.viewStart = num(view?.viewStart, 0, 1e9) ?? 0;
  timeline.scrollY = num(view?.scrollY, 0, 1e9) ?? 0;
  if (!view) return {};
  timeline.ppb = num(view.ppb, 1.5, 400) ?? timeline.ppb;
  if (view.rollPpb !== undefined) roll.userPpb = num(view.rollPpb, 8, 400) ?? null;   // null: every clip is fitted to the view
  steps.cellW = num(view.cellW, 8, 90) ?? steps.cellW;
  steps.rowH = num(view.stepRowH, 12, 48) ?? steps.rowH;
  return { trackPct: view.trackPct, armed: Number.isInteger(view.armed) && view.armed >= -1 ? view.armed : undefined };
}

// What a tab can be recognised by when it is opened again. A new song that was never saved has nothing (it is gone when closed).
// fileName: where the browser cannot hand out the file itself, its name is all there is.
const keysOf = (tab) => [tab.cloud?.id && 'cloud:' + tab.cloud.id, tab.fileId && 'file:' + tab.fileId, tab.fileName && 'name:' + tab.fileName].filter(Boolean);

export class Views {
  constructor(storage) {
    this.storage = storage;
    this.written = new Map();   // what this window wrote or read last: an idle second window must not overwrite the other one's view
  }
  all() {
    try { const data = JSON.parse((this.storage ?? globalThis.localStorage).getItem(STORE) ?? '{}'); return data && typeof data === 'object' && !Array.isArray(data) ? data : {}; }
    catch { return {}; }   // blocked or broken
  }
  // A tab restored from the last visit: its view counts as written already.
  seen(tab) { if (tab.view) for (const k of keysOf(tab)) this.written.set(k, JSON.stringify(tab.view)); }
  recall(tab) {
    const all = this.all(), key = keysOf(tab).find((k) => all[k]);
    if (!key) return null;
    this.written.set(key, JSON.stringify(all[key]));
    return all[key];
  }
  remember(tab) {
    if (!tab.view) return;
    const text = JSON.stringify(tab.view), changed = keysOf(tab).filter((k) => this.written.get(k) !== text);
    if (!changed.length) return;
    const all = this.all();
    for (const k of changed) { delete all[k]; all[k] = tab.view; }   // (re-added: the newest are last)
    const keys = Object.keys(all);
    for (const k of keys.slice(0, Math.max(0, keys.length - KEEP))) delete all[k];
    try { (this.storage ?? globalThis.localStorage).setItem(STORE, JSON.stringify(all)); for (const k of changed) this.written.set(k, text); }
    catch { /* storage full or blocked */ }
  }
}

// The popup of the melody recorder (as Source/MelodyRecorderPanel.h): a small track view of one track. It covers the
// window, so that the project cannot be touched by mouse while it is open; the box in the middle is what is seen.
import { C, alpha } from './palette.mjs';
import { ITEMS } from './instruments.mjs';
import { fitBlocks, familyColour } from './category-blocks.mjs';

const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const button = (textContent, onclick, className = '') => el('button', { type: 'button', textContent, className, onclick: (e) => { const b = e.currentTarget; onclick(e); b.blur(); } });

// Buttons with a picture in place of words; the words are the tooltip.
const svg = (inner, box = '0 0 16 16') => `<svg width="16" height="16" viewBox="${box}" fill="currentColor" aria-hidden="true">${inner}</svg>`;
const DOT = 'fill="var(--recording)"', LINE = 'fill="none" stroke="currentColor" stroke-width="1.4"';
const ICONS = {
  record: svg(`<circle cx="8" cy="8" r="6" ${DOT}/>`),
  more: svg(`<circle cx="4" cy="8" r="5" ${DOT}/><path d="M10 7h7v2h-7zM12.5 4.5h2v7h-2z"/>`, '-1 0 18 16'),   // a record dot and a plus
  play: svg('<path d="M3 1l12 7-12 7z"/>'),
  stop: svg('<path d="M3 3h10v10H3z"/>'),
  click: svg(`<path ${LINE} d="M5 .7h6l4 14.6H1z"/><path ${LINE} d="M8 12L15 2"/><path d="M3 11h10v1.4H3z"/>`),   // a metronome
  save: svg(`<path ${LINE} d="M1 1h10l4 4v10H1z"/><path d="M4 2h7v4H4z"/><path ${LINE} d="M3.5 15V9h9v6"/>`),   // a disk
};
const iconButton = (onclick, className = '') => button('', onclick, className);
function picture(b, icon, tip) {
  if (b.dataset.icon !== icon) { b.dataset.icon = icon; b.innerHTML = ICONS[icon]; }
  b.title = tip; b.setAttribute('aria-label', tip);
}

// All instruments at once, under their categories, in as many columns as fit, with rows as high as fit.
class Overview {
  constructor(choose) {
    this.el = el('div', { className: 'rc-overview' }); this.grid = el('div', { className: 'grid' });
    this.blocks = []; this.buttons = new Map();
    for (const category of new Set(ITEMS.map((it) => it.category))) {
      const block = el('div', { className: 'block' }, el('div', { className: 'kind', textContent: category }));
      block.style.setProperty('--family', familyColour(category));
      const entries = ITEMS.filter((it) => it.category === category);
      for (const it of entries) {
        const b = button(it.label, () => choose(it.index));
        b.title = it.detail; this.buttons.set(it.index, b); block.append(b);
      }
      this.blocks.push({ el: block, count: entries.length }); this.grid.append(block);
    }
    this.el.append(this.grid);
    new ResizeObserver(() => this.arrange()).observe(this.el);
  }
  arrange() {
    const w = this.el.clientWidth, h = this.el.clientHeight;
    if (!w || !h) return;
    const columns = Math.max(1, Math.floor(w / 118)), width = w / columns, touch = matchMedia('(pointer:coarse)').matches;
    const fit = fitBlocks(this.blocks.map((b) => b.count), columns, h, touch ? { high: 34, low: 30 } : { high: 21, low: 11, step: 0.5 });
    this.grid.style.height = fit.tallest + 'px';
    this.grid.style.fontSize = Math.min(11.5, Math.max(9, fit.row - 5)) * (parseFloat(document.body.style.fontSize) / 14 || 1) + 'px';
    this.blocks.forEach((b, i) => {
      const { column, y } = fit.places[i], s = b.el.style;
      s.left = column * width + 'px'; s.top = y + 'px'; s.width = width - 6 + 'px'; s.height = fit.heights[i] + 'px';
      s.setProperty('--row', fit.row + 'px');
    });
  }
  select(index, enabled) {
    for (const [i, b] of this.buttons) { b.classList.toggle('on', i === index); b.disabled = !enabled; }
  }
}

const RULER_H = 32;   // bar numbers, and below them the beats within each bar

export class RecorderPanel {
  // hooks: { close(), save(), record(), more(), play(), click(), instrument(index), tempo(bpm) }
  constructor(box, hooks) {
    this.box = box;
    this.overview = new Overview(hooks.instrument);
    this.recordButton = iconButton(hooks.record);
    this.more = iconButton(hooks.more);
    this.playButton = iconButton(hooks.play);
    this.click = iconButton(hooks.click);
    this.save = iconButton(hooks.save, 'rc-save');
    picture(this.more, 'more', 'Continue recording'); picture(this.save, 'save', 'Save to melodies');
    this.bpm = el('input', { type: 'number', min: 40, max: 240, step: 1, title: 'Tempo of the recorder (click the number to type one)' });
    this.bpm.setAttribute('aria-label', 'Tempo of the recorder');
    this.bpm.onchange = () => { hooks.tempo(this.bpm.value); this.bpm.blur(); };   // (the keys belong to the app again)
    const step = (by, sign, words) => { const b = button(sign, () => hooks.tempo(Math.round(+this.bpm.value) + by)); b.title = words; return b; };
    this.slower = step(-1, '\u2212', 'Slower'); this.faster = step(1, '+', 'Faster');
    this.canvas = el('canvas');
    const close = button('\u00d7', hooks.close, 'rc-close');
    close.title = 'Close (Esc)';
    this.close = close;
    box.replaceChildren(el('div', { className: 'rc-box' },
      el('div', { className: 'rc-top' }, el('b', { textContent: 'Record a melody' }), close),
      el('div', { className: 'rc-track' }, this.canvas), this.overview.el,
      el('div', { className: 'rc-buttons' }, this.recordButton, this.more, this.playButton, this.click,
        el('span', { className: 'rc-tempo' }, this.slower, this.bpm, el('small', { textContent: 'BPM' }), this.faster), this.save)));
    this.view = null;
    new ResizeObserver(() => this.draw()).observe(this.canvas);
  }
  show(open) {
    this.box.style.display = open ? 'flex' : 'none';
    if (open) this.close.focus({ preventScroll: true });
    this.close.blur();
  }
  // A tempo still being typed counts before something starts.
  commitTempo() { if (document.activeElement === this.bpm) this.bpm.blur(); }

  // state: { recording, playing, has, clickOn, instrument, busy, bpm }
  buttons(s) {
    picture(this.recordButton, s.recording ? 'stop' : 'record', s.recording ? 'Stop (Space)' : s.has ? 'Record again' : 'Record (Space)');
    this.recordButton.classList.toggle('recording', s.recording);
    this.more.hidden = s.recording || !s.has;
    picture(this.playButton, s.playing ? 'stop' : 'play', s.playing ? 'Stop' : 'Play');
    picture(this.click, 'click', s.clickOn ? 'Click is on' : 'Click is off');
    this.click.classList.toggle('on', s.clickOn);
    this.playButton.disabled = this.save.disabled = s.recording || !s.has || s.busy;
    this.recordButton.disabled = this.more.disabled = s.busy;
    this.bpm.disabled = this.slower.disabled = this.faster.disabled = s.recording || s.playing || s.busy;
    this.bpm.value = Math.round(s.bpm);
    this.overview.select(s.instrument, !(s.recording || s.busy));
  }

  // view: { notes, bar, position, from, recording, playing }
  draw(view = this.view) {
    this.view = view;
    const canvas = this.canvas, w = canvas.offsetWidth, full = canvas.offsetHeight, h = full - RULER_H, dpr = 2;
    if (!view || !w || h <= 0) return;
    if (canvas.width !== w * dpr || canvas.height !== full * dpr) { canvas.width = w * dpr; canvas.height = full * dpr; }
    const ctx = canvas.getContext('2d'), { notes, bar, position, from, recording, playing } = view;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0); ctx.clearRect(0, 0, w, full);
    // at least four bars; a longer take gets four more at a time
    let end = notes.reduce((a, n) => Math.max(a, n.start + n.length), bar);
    if (recording) end = Math.max(end, position);
    const shown = Math.max(1, Math.ceil(end / (bar * 4))) * bar * 4, xAt = (beat) => beat / shown * w;
    const beatsInBar = Math.max(1, Math.round(bar)), roomForBeats = w / shown >= 12;
    ctx.textAlign = 'left'; ctx.textBaseline = 'middle';
    for (let k = 0; k < shown - 0.5; ++k) {
      const x = xAt(k) + 3;
      if (k % beatsInBar === 0) { ctx.fillStyle = C.text; ctx.font = 'bold 11.5px system-ui, sans-serif'; ctx.fillText(String(k / beatsInBar + 1), x, 8); }
      if (roomForBeats) { ctx.fillStyle = C.dim; ctx.font = '10px system-ui, sans-serif'; ctx.fillText(String(k % beatsInBar + 1), x, RULER_H - 8); }
    }
    ctx.translate(0, RULER_H);   // from here on: the track
    ctx.fillStyle = C.bg; ctx.beginPath(); ctx.roundRect(0, 0, w, h, 6); ctx.fill();
    for (let k = 1; k < shown - 0.5; ++k) {
      const barLine = Math.abs(k % bar) < 0.01;
      ctx.fillStyle = alpha(C.panelEdge, barLine ? 0.8 : 0.25); ctx.fillRect(xAt(k), 0, 1, h);
    }
    // an octave at least; wider as the notes need
    const lo = notes.length ? Math.min(...notes.map((n) => n.pitch)) : 60, hi = notes.length ? Math.max(...notes.map((n) => n.pitch)) : 72;
    const rows = Math.max(12, hi - lo + 3), rowH = h / rows, base = h - (rows - (hi - lo + 1)) * 0.5 * rowH;
    ctx.fillStyle = C.accent;
    for (const n of notes) ctx.fillRect(xAt(n.start), base - (n.pitch - lo + 1) * rowH, Math.max(3, xAt(n.start + n.length) - xAt(n.start) - 1), Math.max(3, rowH - 1));
    if ((recording && position >= from) || (playing && position <= shown)) { ctx.fillStyle = C.play; ctx.fillRect(xAt(Math.max(0, position)) - 1, 0, 2, h); }
    ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
    if (recording && position < from) {   // the count-in
      ctx.fillStyle = C.text; ctx.font = 'bold 44px system-ui, sans-serif'; ctx.fillText(String(Math.ceil(from - position - 0.02)), w / 2, h / 2);
    } else if (!notes.length && !recording) {
      ctx.fillStyle = C.dim; ctx.font = '12.5px system-ui, sans-serif'; ctx.fillText('Press Record (or Space) and play', w / 2, h / 2);
    }
  }
}

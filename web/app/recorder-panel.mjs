// The popup of the melody recorder (as Source/MelodyRecorderPanel.h): a small track view of one track. It covers the
// window, so that the project cannot be touched by mouse while it is open; the box in the middle is what is seen.
import { C, alpha } from './palette.mjs';
import { instrumentLabel } from './melodies.mjs';

const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const button = (textContent, onclick, className = '') => el('button', { type: 'button', textContent, className, onclick: (e) => { const b = e.currentTarget; onclick(e); b.blur(); } });

export class RecorderPanel {
  // hooks: { close(), save(), record(), more(), play(), instrument(x, y), click() }
  constructor(box, hooks) {
    this.box = box;
    this.instrument = button('', (e) => hooks.instrument(e.clientX, e.clientY));
    this.recordButton = button('Record', hooks.record);
    this.more = button('Continue recording', hooks.more);
    this.playButton = button('Play', hooks.play);
    this.click = button('Click off', hooks.click);
    this.save = button('Save to melodies', hooks.save, 'rc-save');
    this.canvas = el('canvas');
    const close = button('\u00d7', hooks.close, 'rc-close');
    close.title = 'Close (Esc)';
    box.replaceChildren(el('div', { className: 'rc-box' },
      el('div', { className: 'rc-top' }, el('b', { textContent: 'Record a melody' }), this.instrument, close), this.canvas,
      el('div', { className: 'rc-buttons' }, this.recordButton, this.more, this.playButton, this.click, this.save)));
    this.view = null;
    new ResizeObserver(() => this.draw()).observe(this.canvas);
  }
  show(open) { this.box.style.display = open ? 'flex' : 'none'; if (open) this.instrument.focus({ preventScroll: true }); this.instrument.blur(); }

  // state: { recording, playing, has, clickOn, instrument, busy }
  buttons(s) {
    this.recordButton.textContent = s.recording ? 'Stop' : s.has ? 'Record again' : 'Record';
    this.recordButton.classList.toggle('recording', s.recording);
    this.more.hidden = s.recording || !s.has;
    this.playButton.textContent = s.playing ? 'Stop' : 'Play';
    this.click.textContent = s.clickOn ? 'Click on' : 'Click off';
    this.playButton.disabled = this.save.disabled = s.recording || !s.has || s.busy;
    this.recordButton.disabled = this.more.disabled = s.busy;
    this.instrument.disabled = s.recording || s.busy;
    this.instrument.textContent = instrumentLabel(s.instrument);
  }

  // view: { notes, bar, position, from, recording, playing }
  draw(view = this.view) {
    this.view = view;
    const canvas = this.canvas, w = canvas.offsetWidth, h = canvas.offsetHeight, dpr = 2;
    if (!view || !w || !h) return;
    if (canvas.width !== w * dpr || canvas.height !== h * dpr) { canvas.width = w * dpr; canvas.height = h * dpr; }
    const ctx = canvas.getContext('2d'), { notes, bar, position, from, recording, playing } = view;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0); ctx.clearRect(0, 0, w, h);
    // at least four bars; a longer take gets four more at a time
    let end = notes.reduce((a, n) => Math.max(a, n.start + n.length), bar);
    if (recording) end = Math.max(end, position);
    const shown = Math.max(1, Math.ceil(end / (bar * 4))) * bar * 4, xAt = (beat) => beat / shown * w;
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

// The popup of the melody recorder (as Source/MelodyRecorderPanel.h): a small track view of one track. It covers the
// window, so that the project cannot be touched by mouse while it is open; the box in the middle is what is seen.
import { C, alpha, trackColour, pitchColour, blend } from './palette.mjs';
import { popupMenu } from './popup.mjs';
import { noteLabels } from './melody-take.mjs';
import { pointIn } from './scale.mjs';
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
  cut: svg(`<path ${LINE} d="M3 0L12 11M13 0L4 11"/><circle cx="3" cy="12.5" r="2.6" ${LINE}/><circle cx="13" cy="12.5" r="2.6" ${LINE}/>`),   // scissors
  remove: svg(`<path d="M1 2h14v1.6H1zM5.5 0h5v2h-5zM7.3 7h1.4v6H7.3z"/><path ${LINE} d="M3 4.5h10V15H3z"/>`),   // a bin
  undo: svg(`<path ${LINE} d="M3 5h7c6 0 6 10-2 10"/><path d="M0 5l5-4v8z"/>`),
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
const NAMES_W = 56;   // the note names, left of the track (two columns)

export class RecorderPanel {
  // hooks: { close(), save(), record(), more(), play(), click(), instrument(index), tempo(bpm), seek(beat, select, free), release(),
  //          move(clip, start), endMove(clip), cut(), remove(), undo() }
  constructor(box, hooks) {
    this.box = box;
    this.overview = new Overview(hooks.instrument);
    this.recordButton = iconButton(hooks.record);
    this.more = iconButton(hooks.more);
    this.playButton = iconButton(hooks.play);
    this.click = iconButton(hooks.click);
    this.save = iconButton(hooks.save, 'rc-save');
    this.hooks = hooks;
    this.cut = iconButton(hooks.cut); this.remove = iconButton(hooks.remove); this.undo = iconButton(hooks.undo);
    picture(this.cut, 'cut', 'Cut at the position bar (S)'); picture(this.remove, 'remove', 'Remove the selected clip (Del)'); picture(this.undo, 'undo', 'Undo (Ctrl+Z)');
    picture(this.more, 'more', 'Continue recording'); picture(this.save, 'save', 'Save to melodies');
    this.bpm = el('input', { type: 'number', min: 40, max: 240, step: 1, title: 'Tempo of the recorder (click the number to type one)' });
    this.bpm.setAttribute('aria-label', 'Tempo of the recorder');
    this.bpm.onchange = () => { hooks.tempo(this.bpm.value); this.bpm.blur(); };   // (the keys belong to the app again)
    const step = (by, sign, words) => { const b = button(sign, () => hooks.tempo(Math.round(+this.bpm.value) + by)); b.title = words; return b; };
    this.slower = step(-1, '\u2212', 'Slower'); this.faster = step(1, '+', 'Faster');
    this.canvas = el('canvas');
    this.title = el('b'); this.hint = el('small');
    this.canvas.style.touchAction = 'none';
    this.canvas.onpointerdown = (e) => this.down(e);
    this.canvas.onpointermove = (e) => this.dragTo(pointIn(this.canvas, e).x);
    this.canvas.onpointerup = this.canvas.onpointercancel = () => this.endDrag();
    this.canvas.oncontextmenu = (e) => e.preventDefault();
    const close = button('\u00d7', hooks.close, 'rc-close');
    close.title = 'Close (Esc)';
    this.close = close;
    box.replaceChildren(el('div', { className: 'rc-box' },
      el('div', { className: 'rc-top' }, this.title, this.hint, close),
      el('div', { className: 'rc-track' }, this.canvas), this.overview.el,
      el('div', { className: 'rc-buttons' }, this.recordButton, this.more, this.playButton, this.click,
        el('span', { className: 'rc-tempo' }, this.slower, this.bpm, el('small', { textContent: 'BPM' }), this.faster),
        this.cut, this.remove, this.undo, this.save)));
    this.view = null;
    this.drag = null;   // the pointer on the ruler or track: { x, grabbed (clip or -1), offset, moving, shown }
    new ResizeObserver(() => this.draw()).observe(this.canvas);
  }
  show(open) {
    this.drag = null;
    this.box.style.display = open ? 'flex' : 'none';
    if (open) this.close.focus({ preventScroll: true });
    this.close.blur();
  }
  // A tempo still being typed counts before something starts.
  commitTempo() { if (document.activeElement === this.bpm) this.bpm.blur(); }

  // How many beats the track shows: at least four bars, a longer take four more at a time.
  shown(view = this.view) {
    if (this.drag?.moving) return this.drag.shown;   // (the scale stays as it is while a clip is dragged)
    let end = view.clips.reduce((a, c) => Math.max(a, c.start + c.length), view.bar);
    end = view.notes.reduce((a, n) => Math.max(a, n.start + n.length), end);
    if (view.recording) end = Math.max(end, view.position);
    return Math.max(1, Math.ceil(end / (view.bar * 4) - 1e-9)) * view.bar * 4;
  }
  beatAt(x) { return (x - NAMES_W) / Math.max(1, this.canvas.offsetWidth - NAMES_W) * this.shown(); }
  // Ruler or track: the position bar goes there and follows a drag; in the track the clip there is selected, and dragging it moves it.
  down(e) {
    const view = this.view;
    this.drag = null;
    if (!view || view.recording || !view.clips.length) return;
    const { x, y } = pointIn(this.canvas, e), beat = this.beatAt(x), onTrack = y >= RULER_H;
    if (x < NAMES_W) return;   // (on the names)
    if (!this.hooks.seek(beat, onTrack ? beat : undefined, !e.button)) return;
    if (e.button === 2) {
      if (this.view.selected >= 0) popupMenu(e.clientX, e.clientY, [['Cut here (S)', () => this.hooks.cut()], ['Remove clip (Del)', () => this.hooks.remove()]]);
    } else if (!e.button) {
      const grabbed = onTrack ? this.view.selected : -1;   // on a clip: dragging moves it (the ruler moves the bar)
      this.drag = { x, grabbed, offset: grabbed >= 0 ? beat - this.view.clips[grabbed].start : 0, moving: false, shown: 0 };
      this.canvas.setPointerCapture(e.pointerId);
    }
  }
  dragTo(x) {
    const d = this.drag, view = this.view;
    if (!d || view.recording) return;
    if (d.grabbed < 0) return void this.hooks.seek(this.beatAt(x), undefined, true);
    if (!d.moving) {
      if (Math.abs(x - d.x) < 4) return;   // (a click, not a drag)
      const length = view.clips.reduce((a, c) => Math.max(a, c.start + c.length), 0);
      d.shown = Math.ceil((length + view.bar) / (view.bar * 4) - 1e-9) * view.bar * 4;   // at least a bar of room behind the take
      d.moving = true;
    }
    const clip = view.clips[d.grabbed];
    if (clip) this.hooks.move(d.grabbed, Math.min(this.beatAt(x) - d.offset, d.shown - clip.length));
  }
  // The pointer is let go (or something else is about to change the clips): the move is done, or the bar goes to a quarter beat.
  endDrag() {
    const d = this.drag;
    if (!d) return;
    this.drag = null;
    if (d.moving) this.hooks.endMove(d.grabbed); else this.hooks.release();
  }

  // state: { recording, playing, has, clickOn, instrument, busy, bpm, changed, clips, selected, canUndo, editing, keepsPlugin }
  buttons(s) {
    picture(this.recordButton, s.recording ? 'stop' : 'record', s.recording ? 'Stop (R or Space)' : s.has ? 'Record again (R)' : 'Record (R)');
    this.recordButton.classList.toggle('recording', s.recording);
    this.more.hidden = s.recording || !s.has;
    picture(this.playButton, s.playing ? 'stop' : 'play', s.playing ? 'Stop' : 'Play');
    picture(this.click, 'click', s.clickOn ? 'Click is on' : 'Click is off');
    this.click.classList.toggle('on', s.clickOn);
    this.playButton.disabled = s.recording || !s.has || s.busy;
    this.save.disabled = s.recording || !s.has || s.busy || !s.changed;
    this.cut.disabled = s.recording || s.busy || !s.clips;
    this.remove.disabled = s.busy || !s.selected;
    this.undo.disabled = s.recording || s.busy || !s.canUndo;
    this.title.textContent = s.editing ? 'Edit melody' : 'Record a melody';
    this.hint.textContent = s.keepsPlugin ? 'Plugin sound: heard here as Synth, kept when saved' : 'Drag a clip to move it. S cuts at the position bar, Del removes a clip.';
    this.recordButton.disabled = this.more.disabled = s.busy;
    this.bpm.disabled = this.slower.disabled = this.faster.disabled = s.recording || s.playing || s.busy;
    this.bpm.value = Math.round(s.bpm);
    this.overview.select(s.instrument, !(s.recording || s.busy));
  }

  // view: { notes, clips, sound, bar, position, from, selected, recording, playing, editing }
  draw(view = this.view) {
    this.view = view;
    const canvas = this.canvas, cw = canvas.offsetWidth, w = cw - NAMES_W, full = canvas.offsetHeight, h = Math.min(260, full - RULER_H), dpr = 2;
    if (!view || w <= 0 || h <= 0) return;
    if (canvas.width !== cw * dpr || canvas.height !== full * dpr) { canvas.width = cw * dpr; canvas.height = full * dpr; }
    const ctx = canvas.getContext('2d'), { notes, clips, sound, bar, position, from, selected, recording, playing, editing } = view;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0); ctx.clearRect(0, 0, cw, full);
    ctx.translate(NAMES_W, 0);   // from here on: beat 0 is at x = 0, the names are left of it
    const shown = this.shown(view), xAt = (beat) => beat / shown * w;
    const beatsInBar = Math.max(1, Math.round(bar)), roomForBeats = w / shown >= 12;
    ctx.textAlign = 'left'; ctx.textBaseline = 'middle';
    for (let k = 0; k < shown - 0.5; ++k) {
      const x = xAt(k) + 3;
      if (k % beatsInBar === 0) { ctx.fillStyle = C.text; ctx.font = 'bold 11.5px system-ui, sans-serif'; ctx.fillText(String(k / beatsInBar + 1), x, 8); }
      if (roomForBeats) { ctx.fillStyle = C.dim; ctx.font = '10px system-ui, sans-serif'; ctx.fillText(String(k % beatsInBar + 1), x, RULER_H - 8); }
    }
    ctx.translate(0, RULER_H);   // from here on: the track
    const box = (x, y, bw, bh, radii) => { ctx.beginPath(); ctx.roundRect(x, y, bw, bh, radii); };
    ctx.fillStyle = C.bg; box(0, 0, w, h, 6); ctx.fill();
    for (let k = 1; k < shown - 0.5; ++k) {
      const barLine = Math.abs(k % bar) < 0.01;
      ctx.fillStyle = alpha(C.panelEdge, barLine ? 0.8 : 0.25); ctx.fillRect(xAt(k), 0, 1, h);
    }
    // clips and notes as on the tracks
    const colour = trackColour(sound);
    clips.forEach((c, i) => {
      const x = xAt(c.start), wide = Math.max(3, xAt(c.start + c.length) - x - 1), chosen = i === selected;
      ctx.fillStyle = alpha(colour, chosen ? 0.42 : 0.12); box(x, 2, wide, h - 4, 4); ctx.fill();
      ctx.strokeStyle = chosen ? C.text : alpha(colour, 0.85); ctx.lineWidth = chosen ? 2 : 1;
      box(chosen ? x + 1 : x, chosen ? 3 : 2, chosen ? wide - 2 : wide, chosen ? h - 6 : h - 4, 4); ctx.stroke();
      ctx.fillStyle = alpha(colour, 0.45); box(x, 2, wide, 13, [4, 4, 0, 0]); ctx.fill();
      if (wide > 25) {
        ctx.save(); ctx.beginPath(); ctx.rect(x, 2, wide - 3, 13); ctx.clip();
        ctx.fillStyle = C.text; ctx.font = 'bold 10.5px system-ui, sans-serif'; ctx.fillText(c.name || 'Clip ' + (i + 1), x + 5, 9);
        ctx.restore();
      }
    });
    // whole octaves, at least three, so that a note a bit higher or lower does not change the picture
    let lo = notes.length ? Math.min(...notes.map((n) => n.pitch)) : 48, hi = notes.length ? Math.max(...notes.map((n) => n.pitch)) : 83;
    lo = Math.floor(lo / 12) * 12; hi = Math.floor(hi / 12) * 12 + 11;
    for (let down = true; hi - lo + 1 < 36; down = !down) {
      if (down && lo >= 12) lo -= 12; else if (hi <= 115) hi += 12; else lo -= 12;
    }
    const top = 19, high = h - 38;
    const yOf = (pitch) => top + high * (1 - (pitch - lo) / (hi - lo + 1));
    for (const n of notes) {
      const thick = 3 + 3 * n.velocity, y = yOf(n.pitch);   // louder = chunkier
      const x = xAt(n.start), nw = Math.max(3, xAt(n.start + n.length) - x), base = pitchColour(n.pitch);
      const sounding = playing && !n.muted && position >= n.start && position < n.start + n.length;
      ctx.fillStyle = sounding ? blend(base, 1, C.soundingNote, 0.55) : alpha(base, n.muted ? 0.4 : 0.9);
      box(x, y - thick / 2 + 2, nw, thick, Math.min(thick, nw) / 2); ctx.fill();
    }
    // the names of the notes that are there, left of the track
    ctx.textAlign = 'right'; ctx.font = '10.5px system-ui, sans-serif';
    for (const l of noteLabels(notes, (p) => yOf(p) + 2)) {
      ctx.fillStyle = pitchColour(l.pitch); ctx.fillText(l.name, -6 - l.column * NAMES_W / 2, l.y);
    }
    if (recording ? position >= from : clips.length) {   // the position bar
      const x = xAt(Math.max(0, Math.min(shown, position)));
      ctx.fillStyle = C.play; ctx.fillRect(x - 1, 0, 2, h);
      ctx.beginPath(); ctx.moveTo(x - 5, -6); ctx.lineTo(x + 5, -6); ctx.lineTo(x, 1); ctx.fill();
    }
    ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
    if (recording && position < from) {   // the count-in
      ctx.fillStyle = C.text; ctx.font = 'bold 44px system-ui, sans-serif'; ctx.fillText(String(Math.ceil(from - position - 0.02)), w / 2, h / 2);
    } else if (!notes.length && !recording) {
      ctx.fillStyle = C.dim; ctx.font = '12.5px system-ui, sans-serif'; ctx.fillText(editing || clips.length ? 'Press R and play' : 'Just play: the first note starts recording (R starts with a count-in)', w / 2, h / 2, w - 12);
    }
  }
}

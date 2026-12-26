// The mixer (as Source/MixerPanel.cpp): one strip per track with pan, fader, level meter, mute, solo and effects, and the
// master at the right. Double-click resets a fader (80 %, master 100 %) or the pan (centre).
import * as M from '../model.mjs';
import { trackColour } from './palette.mjs';

const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
export const dbText = (v) => (v < 0.001 ? '-inf' : (v > 1.005 ? '+' : '') + (20 * Math.log10(v)).toFixed(1)) + ' dB';
export const panText = (v) => (Math.abs(v) < 0.005 ? 'Pan C' : (v < 0 ? 'Pan L' : 'Pan R') + Math.round(Math.abs(v) * 100));
export const snapPan = (v) => (Math.abs(v) < 0.08 ? 0 : v);
// The meters fall back by 0.86 per step (30 a second), as on the desktop.
export const decay = (level, peak) => Math.min(1, Math.max(peak || 0, level * 0.86));

export class Mixer {
  // app: { history, armed, solo, locked(), arm(t), setParam(t, key, value, drag), setMaster(value, drag), toggleSolo(t), toggleMute(t), openSound(at) }
  constructor(box, app) {
    this.box = box; this.app = app; this.isOpen = false; this.sig = ''; this.strips = []; this.levels = new Array(17).fill(0); this.drags = 0;
  }
  open() { this.isOpen = true; this.sig = ''; this.box.style.display = 'flex'; this.refresh(); }
  close() { this.isOpen = false; this.box.style.display = 'none'; }

  // Rebuilt only when tracks change, so that a slider being dragged stays the same element.
  refresh() {
    if (!this.isOpen) return;
    const song = this.app.history.current;
    const sig = JSON.stringify(song.tracks.map((t) => [t.name, t.instrument, t.colour]));
    if (sig !== this.sig) { this.sig = sig; this.build(song); }
    this.strips.forEach((s, i) => {
      const master = i === song.tracks.length, tr = master ? null : song.tracks[i];
      const volume = master ? song.master : tr.volume;
      if (s.fader !== document.activeElement) s.fader.value = master ? volume : M.gainToFader(volume);
      s.db.textContent = dbText(volume);
      if (master) return;
      if (s.pan !== document.activeElement) s.pan.value = tr.pan;
      s.panLabel.textContent = panText(tr.pan);
      s.mute.classList.toggle('on', tr.mute); s.solo.classList.toggle('on', this.app.solo === i);
      s.fx.textContent = tr.effects.length ? `FX ${tr.effects.length}` : 'FX'; s.fx.classList.toggle('on', tr.effects.length > 0);
      s.root.classList.toggle('armed', this.app.armed === i); s.root.classList.toggle('muted', tr.mute);
    });
  }

  slider(props, set, reset) {
    const input = el('input', { type: 'range', step: 0.005, ...props });
    let drag = 'mix' + ++this.drags;
    input.oninput = () => set(+input.value, drag);
    input.onchange = () => { drag = 'mix' + ++this.drags; input.blur(); this.refresh(); };
    input.ondblclick = () => { set(reset, 'mix' + ++this.drags); input.value = reset; input.blur(); this.refresh(); };
    return input;
  }

  build(song) {
    this.strips = [];
    const strips = song.tracks.map((tr, t) => this.strip(t, tr));
    strips.push(this.strip(song.tracks.length, null));
    this.box.replaceChildren(...strips);
  }

  strip(t, tr) {
    const master = !tr, s = {};
    s.level = el('i'); s.meter = el('div', { className: 'meter' }, s.level);
    s.fader = this.slider({ min: 0, max: 1, className: 'fader' }, (v, k) => {
      const gain = master ? v : M.faderToGain(M.snapUnity(v));   // the track faders boost up to +12 dB
      if (master) this.app.setMaster(gain, k); else this.app.setParam(t, 'volume', gain, k);
      s.db.textContent = dbText(gain);
    }, master ? 1 : M.gainToFader(0.8));
    s.fader.setAttribute('aria-label', (master ? 'Master' : tr.name) + ' volume');
    s.db = el('output');
    const name = el('b', { textContent: master ? 'Master' : tr.name || 'Track ' + (t + 1) });
    const kids = [name];
    if (!master) {
      s.pan = this.slider({ min: -1, max: 1, className: 'pan' }, (v, k) => { const p = snapPan(v); this.app.setParam(t, 'pan', p, k); s.panLabel.textContent = panText(p); }, 0);
      s.panLabel = el('small');
      const instrument = M.INSTRUMENTS[tr.instrument] ?? '';
      kids.push(el('small', { textContent: instrument.charAt(0).toUpperCase() + instrument.slice(1) }), s.pan, s.panLabel);
    } else kids.push(el('small', { textContent: 'Output' }));
    kids.push(el('div', { className: 'level' }, s.fader, s.meter), s.db);
    if (!master) {
      s.mute = el('button', { type: 'button', textContent: 'M', title: 'Mute', onclick: () => { this.app.toggleMute(t); this.refresh(); } });
      s.solo = el('button', { type: 'button', textContent: 'S', title: 'Solo', onclick: () => { this.app.toggleSolo(t); this.refresh(); } });
      s.fx = el('button', { type: 'button', title: 'Effects', onclick: () => this.app.openSound({ t }) });
      kids.push(el('div', { className: 'btns' }, s.mute, s.solo, s.fx));
    }
    s.root = el('div', { className: 'strip' + (master ? ' master' : '') }, ...kids);
    if (!master) {
      s.root.style.setProperty('--track', trackColour(tr));
      s.root.addEventListener('pointerdown', () => { if (this.app.armed !== t) { this.app.arm(t); this.refresh(); } });
    }
    this.strips.push(s);
    return s.root;
  }

  // peaks: [0..15] the tracks, [16] the master
  meters(peaks) {
    if (!this.isOpen || !peaks) return;
    this.strips.forEach((s, i) => {
      const k = i === this.strips.length - 1 ? 16 : i, level = this.levels[k] = decay(this.levels[k], peaks[k]);
      s.level.style.height = level * 100 + '%';
      s.meter.dataset.hot = level > 0.95 ? '2' : level > 0.7 ? '1' : '';
    });
  }
}

// The "Tone / Decay" popup of a track header (ToneBox on the desktop), with the pan as well until the web has a mixer.
import { local, viewHeight } from './scale.mjs';
export class TonePanel {
  constructor(el) {
    this.el = el; this.onChange = null; this.drags = 0;
    // capture phase: seen before the timeline's own handler, so the press that opens the panel does not close it again
    window.addEventListener('pointerdown', (e) => { if (this.onChange && !el.contains(e.target) && !e.target.closest('#kbwrap')) this.close(); }, true);
    el.addEventListener('keydown', (e) => { if (e.key === 'Escape') this.close(); e.stopPropagation(); });
  }
  // onChange(key, value, drag): the same drag number means one undo step.
  open(track, synth, y, onChange) {
    this.onChange = onChange;
    const rows = [['cutoff', synth ? 'Cutoff' : 'Tone', 0], ['resonance', synth ? 'Res' : 'Decay', 0], ['pan', 'Pan', -1]];
    this.el.innerHTML = rows.map(([k, label, min]) => `<label><span>${label}</span><input type="range" data-k="${k}" min="${min}" max="1" step="0.01"></label>`).join('');
    for (const c of this.el.querySelectorAll('input')) {
      c.value = track[c.dataset.k];
      c.oninput = () => this.onChange?.(c.dataset.k, +c.value, 'tone' + this.drags);
      c.onchange = () => { ++this.drags; c.blur(); };   // (the computer keys would not play while it has the focus)
    }
    this.el.style.display = 'flex';
    this.el.style.top = Math.max(8, Math.min(local(y), viewHeight() - this.el.offsetHeight - 80)) + 'px';
  }
  close() { this.onChange = null; this.el.style.display = 'none'; }
}

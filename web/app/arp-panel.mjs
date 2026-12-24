// The arpeggiator settings of one track (port of Source/ArpPanel.h). Every change is applied at once.
import { local, viewHeight } from './scale.mjs';
const PATTERNS = ['Up', 'Down', 'Up and down', 'Random', 'As played', 'Down and up', 'Up and down (ends twice)',
  'Converge (outside in)', 'Diverge (inside out)', 'Chord (all at once)'];   // arpPatternName in engine/Song.h
const RATES = ['1/4', '1/8', '1/16', '1/32', '1/2', '1/4 triplet', '1/8 triplet', '1/16 triplet', '1/8 dotted', '1/4 dotted', '1/16 dotted'];
const SLOW_TO_FAST = [4, 9, 0, 5, 8, 1, 6, 10, 2, 7, 3];

const options = (list, names) => list.map((v) => `<option value="${v}">${names(v)}</option>`).join('');

export class ArpPanel {
  constructor(el) {
    this.el = el; this.onChange = null; this.drags = 0;
    // capture phase: seen before the timeline's own handler, so the press that opens the panel does not close it again
    window.addEventListener('pointerdown', (e) => { if (this.onChange && !el.contains(e.target) && !e.target.closest('#kbwrap')) this.close(); }, true);
    el.addEventListener('keydown', (e) => { if (e.key === 'Escape') this.close(); e.stopPropagation(); });
  }
  // onChange(changes, mergeKey): mergeKey is set while a slider is dragged, so that one drag is one undo step.
  open(arp, y, onChange) {
    this.onChange = onChange;
    this.el.innerHTML = `<label><span>Arpeggio</span><input type="checkbox" data-k="on"> On</label>
      <label><span>Pattern</span><select data-k="pattern">${options([...PATTERNS.keys()], (i) => PATTERNS[i])}</select></label>
      <label><span>Rate</span><select data-k="rate">${options(SLOW_TO_FAST, (i) => RATES[i])}</select></label>
      <label><span>Octaves</span><select data-k="octaves">${options([1, 2, 3], (i) => i)}</select></label>
      <label><span>Gate</span><input type="range" data-k="gate" min="0.1" max="1" step="0.01"><output></output></label>
      <div class="hint">Hold a chord to hear it (MIDI, computer keys). Gate: how long each note sounds.</div>`;
    const out = this.el.querySelector('output');
    for (const c of this.el.querySelectorAll('[data-k]')) {
      const k = c.dataset.k;
      if (k === 'on') c.checked = arp.on; else c.value = k === 'gate' ? Math.round(arp.gate * 100) / 100 : arp[k];
      if (k === 'gate') { out.value = Math.round(arp.gate * 100) + ' %'; c.oninput = () => { out.value = Math.round(c.value * 100) + ' %'; this.onChange?.({ gate: +c.value }, 'arp-gate-' + this.drags + '-'); }; }
      // focus is given back after a change, or the computer keys would not play while a control has it
      c.onchange = () => { if (k === 'gate') ++this.drags; if (k !== 'gate') this.onChange?.({ [k]: k === 'on' ? c.checked : +c.value }); c.blur(); };
    }
    this.el.style.display = 'flex';
    this.el.style.top = Math.max(8, Math.min(local(y), viewHeight() - this.el.offsetHeight - 110)) + 'px';
  }
  close() { this.onChange = null; this.el.style.display = 'none'; }
}

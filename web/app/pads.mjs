// The 16 play pads of the phone view: drum sounds, or notes of the scale for other instruments. They play like keys,
// so chord mode and recording work with them.
import { DRUM_FIRST, DRUM_PADS, isDrums, pitchLabel } from './steps-model.mjs';
import { drumName } from './drum-kit.mjs';

const COLOURS = ['#ff85bd', '#ffb877', '#ffe88a', '#8fe3b8', '#8fc8ff', '#c9a0ff'];

// Pitches of the pads, bottom row first. `mask` = pitch classes of the scale; octave 3 starts at C3 (48).
export function padPitches(drums, mask, octave) {
  if (drums) return Array.from({ length: DRUM_PADS }, (_, i) => ({ pitch: DRUM_FIRST + i, label: drumName(i) }));
  const out = [];
  for (let p = 12 * (octave + 1); out.length < DRUM_PADS && p <= 127; ++p) if (!mask || (mask >> (p % 12)) & 1) out.push({ pitch: p, label: pitchLabel(p) });
  return out;
}

export class Pads {
  // opts: { track() -> the armed track, mask() -> scale mask, play(pitch, on, velocity, time) }
  constructor(box, opts) { this.box = box; this.opts = opts; this.octave = 3; this.held = new Map(); this.sig = ''; }
  releaseAll() {
    for (const [, p] of this.held) this.opts.play(p, false, 0);
    this.held.clear();
    for (const el of this.box.querySelectorAll('.hit')) el.classList.remove('hit');
  }
  render() {
    const tr = this.opts.track(), drums = isDrums(tr), mask = this.opts.mask();
    const sig = `${drums}:${mask}:${this.octave}`;
    if (sig === this.sig) return;
    this.releaseAll(); this.sig = sig;
    const pads = padPitches(drums, mask, this.octave);
    this.box.textContent = '';
    for (let row = 3; row >= 0; --row) for (let col = 0; col < 4; ++col) {
      const pad = pads[row * 4 + col], el = document.createElement('button');
      el.type = 'button';
      if (!pad) { el.disabled = true; this.box.append(el); continue; }
      el.textContent = pad.label; el.style.setProperty('--c', COLOURS[(row * 4 + col) % COLOURS.length]);
      el.addEventListener('pointerdown', (e) => {
        e.preventDefault(); el.setPointerCapture(e.pointerId); el.classList.add('hit');
        this.held.set(e.pointerId, pad.pitch);
        this.opts.play(pad.pitch, true, Math.round(70 + 57 * Math.min(1, e.offsetY / el.clientHeight)), e.timeStamp);
      });
      const up = (e) => { const p = this.held.get(e.pointerId); if (p === undefined) return; this.held.delete(e.pointerId); el.classList.remove('hit'); this.opts.play(p, false, 0, e.timeStamp); };
      el.addEventListener('pointerup', up); el.addEventListener('pointercancel', up); el.addEventListener('lostpointercapture', up);
      el.addEventListener('contextmenu', (e) => e.preventDefault());
      this.box.append(el);
    }
  }
}

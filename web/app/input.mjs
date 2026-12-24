// Live input: Web MIDI devices, the computer keyboard as a piano and an on-screen keyboard. All of them end in `onMidi(status, d1, d2, timeStamp)`.
import { noteForKey } from './keymap.mjs';
import { isDawPort } from './launchkey.mjs';

const BLACK = [1, 3, 6, 8, 10];

export class Input {
  // onControl(device, status, d1, d2): true when the message is bound to an action (MIDI learn) and must not be played.
  constructor({ onMidi, onControl = null, keyboardEl, statusEl }) {
    this.onControl = onControl;
    this.onMidi = onMidi; this.kbd = keyboardEl; this.statusEl = statusEl;
    this.octave = 4; this.keysOn = false; this.down = new Map();   // computer key -> pitch
    this.shown = new Set(); this.count = 0;   // note-ons seen from any source (for diagnosing)
    this.midiText = 'MIDI: not started';
    this.devices = []; this.rehook = null; this.off = new Set();   // device names switched off (remembered in this browser)
    try { this.off = new Set(JSON.parse(localStorage.getItem('loopcake.midiOff') ?? '[]')); } catch { /* storage blocked */ }
    this.buildKeyboard(); this.attachKeys();
  }
  setStatus(t) { this.midiText = t; if (this.statusEl) this.statusEl.textContent = t; }

  // Opened once, however often it is asked for: every MIDI access has its own ports, a second one would deliver each note twice.
  startMidi() { return this.opening ??= this.openMidi(); }
  async openMidi() {
    if (!navigator.requestMIDIAccess) return this.setStatus('MIDI: not supported by this browser (computer keys and the on-screen keyboard still work)');
    try {
      const acc = await navigator.requestMIDIAccess();
      const hook = () => {
        const names = [];
        this.devices = [];
        acc.inputs.forEach((inp) => {
          if (isDawPort(inp.name)) return;   // a Launchkey's control port: app.mjs hands it to launchkey.mjs
          const on = !this.off.has(inp.name);
          this.devices.push(inp.name); if (on) names.push(inp.name);
          inp.onmidimessage = on ? (m) => this.fromDevice(m, inp.name) : null;
        });
        this.setStatus(names.length ? 'MIDI: ' + names.join(', ') : this.devices.length ? 'MIDI: all controllers switched off' : 'MIDI: no device found');
        this.onPorts?.(acc);
      };
      hook(); acc.onstatechange = hook; this.rehook = hook;
    } catch (e) { this.opening = null; this.setStatus('MIDI: ' + (e.message || 'access denied')); }
  }
  toggleDevice(name) {
    this.off.has(name) ? this.off.delete(name) : this.off.add(name);
    try { localStorage.setItem('loopcake.midiOff', JSON.stringify([...this.off])); } catch { /* storage blocked */ }
    this.rehook?.();
  }
  fromDevice(m, device = '') {
    const [s, a = 0, b = 0] = m.data, c = s & 0xf0;
    if (this.onControl?.(device, s, a, b)) return;
    if (c === 0x90 || c === 0x80) { if (c === 0x90 && b > 0) this.count++; this.light(a, c === 0x90 && b > 0); this.onMidi(s & 0xf0, a, b, m.timeStamp); }
  }

  // ---- computer keys
  attachKeys() {
    window.addEventListener('keydown', (e) => {
      if (!this.keysOn || e.repeat || e.ctrlKey || e.metaKey || e.altKey || /^(INPUT|SELECT|TEXTAREA)$/.test(e.target.tagName)) return;
      const k = e.key.toLowerCase();
      if (k === 'z') { this.octave = Math.max(0, this.octave - 1); return e.preventDefault(); }
      if (k === 'x') { this.octave = Math.min(8, this.octave + 1); return e.preventDefault(); }
      const p = noteForKey(k, this.octave);
      if (p < 0 || this.down.has(k)) return;
      e.preventDefault(); e.stopImmediatePropagation();
      this.down.set(k, p); this.play(p, true, 100, e.timeStamp);
    }, true);
    window.addEventListener('keyup', (e) => {
      const k = e.key.toLowerCase(), p = this.down.get(k);
      if (p === undefined) return;
      this.down.delete(k); this.play(p, false, 0, e.timeStamp);
    }, true);
    window.addEventListener('blur', () => this.releaseAll());
  }
  play(pitch, on, vel = 100, ts) { if (on) this.count++; this.light(pitch, on); this.onMidi(on ? 0x90 : 0x80, pitch, on ? vel : 0, ts ?? performance.now()); }
  releaseAll() { for (const [k, p] of this.down) this.play(p, false); this.down.clear(); }

  // ---- on-screen keyboard (3 octaves from C3)
  buildKeyboard() {
    if (!this.kbd) return;
    this.kbd.innerHTML = ''; this.keyEls = new Map();
    const FIRST = 48, LAST = 84, whites = [];
    for (let p = FIRST; p <= LAST; ++p) if (!BLACK.includes(p % 12)) whites.push(p);
    const w = 100 / whites.length;
    const mk = (p, black, left) => {
      const el = document.createElement('div'); el.className = 'pk' + (black ? ' black' : '');
      el.style.left = left + '%'; el.style.width = (black ? w * 0.6 : w) + '%'; el.dataset.p = p;
      el.addEventListener('pointerdown', (e) => { e.preventDefault(); el.setPointerCapture(e.pointerId); this.play(p, true, Math.round(60 + 60 * (e.offsetY / el.clientHeight)), e.timeStamp); });
      const up = (e) => { if (this.shown.has(p)) this.play(p, false, 0, e.timeStamp); };
      el.addEventListener('pointerup', up); el.addEventListener('pointercancel', up);
      this.kbd.appendChild(el); this.keyEls.set(p, el);
    };
    whites.forEach((p, i) => mk(p, false, i * w));
    whites.forEach((p, i) => { if (BLACK.includes((p + 1) % 12) && p + 1 <= LAST) mk(p + 1, true, (i + 1) * w - w * 0.3); });
  }
  light(p, on) { on ? this.shown.add(p) : this.shown.delete(p); this.keyEls?.get(p)?.classList.toggle('on', on); }
}

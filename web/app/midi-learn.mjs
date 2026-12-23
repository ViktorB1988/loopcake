// MIDI learn (Source/MidiLearn.h, MainMidi.cpp): a control change or a key of one device drives an action.
const STORE = 'loopcake.midiMap';
export const ACTIONS = [
  ['cutoff', 'Cutoff / Tone (active track)'], ['resonance', 'Resonance / Decay (active track)'], ['volume', 'Track volume (active track)'],
  ['pan', 'Track pan (active track)'], ['tempo', 'Tempo'], ['playStop', 'Play / stop'], ['record', 'Record'], ['rewind', 'Back to start'],
  ['metronome', 'Metronome on/off'], ['nextTrack', 'Next track'], ['previousTrack', 'Previous track'],
];
export const isContinuous = (a) => ['cutoff', 'resonance', 'volume', 'pan', 'tempo'].includes(a);
export const describe = (b) => (b ? `${b.note ? 'Note' : 'CC'} ${b.number}  (ch ${b.channel})` : 'not assigned');

export class MidiLearn {
  // run(action, value): value 0..1 for the knob actions, undefined for buttons
  constructor(run, storage = globalThis.localStorage) {
    this.run = run; this.storage = storage; this.learning = null; this.last = ''; this.changed = null; this.down = new Set(); this.map = {};
    try { this.map = JSON.parse(storage.getItem(STORE) ?? '{}'); } catch { /* blocked or broken: start empty */ }
  }
  save() { try { this.storage.setItem(STORE, JSON.stringify(this.map)); } catch { /* storage blocked */ } }
  learn(action) { this.learning = this.learning === action ? null : action; this.changed?.(); }
  clear(action) { delete this.map[action]; this.save(); this.changed?.(); }
  stopLearning() { this.learning = null; this.changed = null; }

  // True when the message belongs to a binding (or was just learnt): it is then not played as a note.
  handle(device, status, d1, d2) {
    const type = status & 0xf0, channel = (status & 0x0f) + 1, cc = type === 0xb0;
    const noteOn = type === 0x90 && d2 > 0, noteOff = type === 0x80 || (type === 0x90 && d2 === 0);
    if (!cc && !noteOn && !noteOff) return false;
    if (this.changed) this.last = `${device}:  ${cc ? `CC ${d1} = ${d2}` : `${noteOn ? 'Note on ' : 'Note off '}${d1}`}  (ch ${channel})`;
    const same = (b) => b.device === device && b.channel === channel && b.number === d1 && b.note === !cc;
    if (this.learning && (cc || noteOn)) {
      if (noteOn && isContinuous(this.learning)) { this.changed?.(); return true; }   // a key can't be a knob: keep waiting
      for (const [a, b] of Object.entries(this.map)) if (same(b)) delete this.map[a];   // one message drives one action
      this.map[this.learning] = { device, channel, note: !cc, number: d1 };
      this.learning = null; this.save(); this.changed?.();
      return true;
    }
    this.changed?.();
    let used = false;
    for (const [action, b] of Object.entries(this.map)) {
      if (!same(b)) continue;
      used = true;
      if (cc && isContinuous(action)) this.run(action, d2 / 127);
      else if (cc) { if (d2 >= 64) { if (!this.down.has(action)) { this.down.add(action); this.run(action); } } else this.down.delete(action); }
      else if (noteOn && !isContinuous(action)) this.run(action);
    }
    return used;
  }
}

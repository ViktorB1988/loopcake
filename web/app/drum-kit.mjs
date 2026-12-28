// The app's one drum kit (Source/DrumLibrary.h and engine/DrumKit.h): the order of the pads in the Beat builder (and on the
// Launchkey), which sound each of the 16 notes plays, and the drums made by hand ("My drums"). Kept in this browser. No DOM:
// tested by web/test_beat.mjs.
export const DRUM_PADS = 16;
// Sounds a pad can play: 0..15 are the pads' own, the rest can be put on any of them.
export const SOUND_NAMES = ['Kick', 'Snare', 'Rim', 'Clap', 'Closed Hat', 'Open Hat', 'Low Tom', 'Mid Tom',
  'High Tom', 'Crash', 'Ride', 'Cowbell', '808 Kick', 'Snare 2', 'Conga', 'Shaker',
  'Punchy Kick', 'Sub Kick', 'Hard Kick', 'Brush Snare', '808 Snare', 'Snap', 'Pedal Hat', '808 Hat',
  'Splash', 'China', 'Ride Bell', 'Tambourine', 'Clave', 'Woodblock', 'Bongo', 'Triangle'];
export const FAMILIES = [['Kicks', [0, 12, 16, 17, 18]], ['Snares and claps', [1, 13, 19, 20, 3, 21, 2]],
  ['Hats and cymbals', [4, 5, 22, 23, 9, 24, 25, 10, 26]], ['Toms', [6, 7, 8]], ['Percussion', [11, 14, 30, 15, 27, 28, 29, 31]]];
const DEFAULT_ORDER = [4, 5, 6, 7, 12, 13, 14, 15, 0, 1, 2, 3, 8, 9, 10, 11];   // the keyboard's own drum layout
// The editor's sliders, in the units shown: [key, name, least, most, factor to the stored value, unit].
export const CONTROLS = [['tune', 'Tune', -24, 12, 1, ' semitones'], ['length', 'Length', 25, 300, 100, ' %'],
  ['bright', 'Brightness', 0, 100, 100, ' %'], ['click', 'Click', 0, 100, 100, ' %'], ['level', 'Level', 0, 150, 100, ' %']];

const f = Math.fround, clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const num = (v, d) => (typeof v === 'number' && Number.isFinite(v) ? v : d);

export const plainSound = (base = 0) => ({ base, tune: 0, length: 1, bright: 1, click: 0, level: 1 });

// A single hit may sound different from its pad: the five settings in one number (whole slider steps) that a note carries.
// 0: as the pad sounds. (The number needs 38 bits: no 32-bit shifts.)
export function packTone(s) {
  const step = (v, lo, hi) => clamp(Math.round(v), lo, hi) - lo;
  return 1 + step(s.tune, -24, 12) * 2 + step(s.length * 100, 25, 300) * 2 ** 7 + step(s.bright * 100, 0, 100) * 2 ** 16
    + step(s.click * 100, 0, 100) * 2 ** 23 + step(s.level * 100, 0, 150) * 2 ** 30;
}
// The settings of `tone` on the sound `s` (which sound it is made from stays).
export function applyTone(tone, s) {
  if (!tone) return s;
  const at = (shift, bits) => Math.floor(tone / 2 ** shift) % 2 ** bits;
  return { ...s, tune: clamp(at(1, 6) - 24, -24, 12), length: f(clamp((at(7, 9) + 25) / 100, 0.25, 3)),
    bright: f(clamp(at(16, 7) / 100, 0, 1)), click: f(clamp(at(23, 7) / 100, 0, 1)), level: f(clamp(at(30, 8) / 100, 0, 1.5)) };
}

const readDrum = (d) => ({ id: typeof d?.id === 'string' ? d.id : '', name: typeof d?.name === 'string' ? d.name : '',
  sound: { base: Math.trunc(clamp(num(d?.base, 0), 0, SOUND_NAMES.length - 1)), tune: clamp(num(d?.tune, 0), -24, 12), length: clamp(num(d?.length, 1), 0.25, 3),
    bright: clamp(num(d?.bright, 1), 0, 1), click: clamp(num(d?.click, 0), 0, 1), level: clamp(num(d?.level, 1), 0, 1.5) } });

export const KIT_STORE = 'loopcake.drumkit';
export class DrumLibrary {
  constructor(storage = null) { this.storage = storage; this.onApply = null; this.load(); }

  load() {
    this.drums = []; this.slot = Array(DRUM_PADS).fill(''); this.order = [...DEFAULT_ORDER];
    let v = null;
    try { v = JSON.parse(this.storage?.getItem(KIT_STORE) ?? 'null'); } catch { /* blocked or broken */ }
    if (Array.isArray(v?.drums)) this.drums = v.drums.map(readDrum).filter((d) => d.id);
    if (Array.isArray(v?.slots)) v.slots.slice(0, DRUM_PADS).forEach((s, i) => { this.slot[i] = typeof s === 'string' ? s : ''; });
    if (Array.isArray(v?.order) && v.order.length === DRUM_PADS && new Set(v.order).size === DRUM_PADS && v.order.every((d) => Number.isInteger(d) && d >= 0 && d < DRUM_PADS)) this.order = [...v.order];
  }
  save() {
    try {
      this.storage?.setItem(KIT_STORE, JSON.stringify({ drums: this.drums.map((d) => ({ id: d.id, name: d.name, ...d.sound })), slots: this.slot, order: this.order }));
    } catch { /* storage blocked */ }
  }

  // The note's place among the pads: 0..7 the top row, 8..15 the bottom one.
  drumAt(place) { return this.order[place]; }
  move(from, to) {
    if (from === to || !(from >= 0 && from < DRUM_PADS && to >= 0 && to < DRUM_PADS)) return;
    this.order.splice(to, 0, ...this.order.splice(from, 1));
    this.save();
  }
  custom(id) { return this.drums.find((d) => d.id === id) ?? null; }
  sound(drum) {
    const own = this.custom(this.slot[drum]);
    if (own) return { ...own.sound };
    const ref = this.slot[drum];
    return plainSound(ref.startsWith('b') ? clamp(parseInt(ref.slice(1), 10) || 0, 0, SOUND_NAMES.length - 1) : drum);
  }
  name(drum) { return this.custom(this.slot[drum])?.name ?? SOUND_NAMES[this.sound(drum).base]; }

  assign(drum, ref) {
    this.slot[drum] = ref === 'b' + drum ? '' : ref;
    this.apply(); this.save();
  }
  // Keeps what the editor made and puts it on the note. A note that already plays a custom drum changes that drum.
  store(drum, name, sound) {
    const own = this.custom(this.slot[drum]);
    if (own) { own.name = name; own.sound = { ...sound }; this.apply(); this.save(); return; }
    const id = 'd' + Date.now().toString(36) + Math.random().toString(36).slice(2, 8);
    this.drums.push({ id, name, sound: { ...sound } });
    this.assign(drum, id);
  }
  remove(id) {
    this.drums = this.drums.filter((d) => d.id !== id);
    this.slot = this.slot.map((s) => (s === id ? '' : s));
    this.apply(); this.save();
  }
  // Every pad's sound, for an engine.
  sounds() { return Array.from({ length: DRUM_PADS }, (_, i) => this.sound(i)); }
  // Gives the engines the kit (also: back to it after trying something out).
  apply() { this.onApply?.(this.sounds()); }
}

const browserStorage = () => { try { return typeof window === 'undefined' ? null : window.localStorage; } catch { return null; } };   // (none in node)
export const drumLibrary = new DrumLibrary(browserStorage());
export const drumName = (drum) => drumLibrary.name(drum);

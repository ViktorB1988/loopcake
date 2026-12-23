// Chord mode: one key plays a four-note chord of the scale (rules of engine/Music.h and MainMidi.cpp).
// The key is the project's locked key, else the one the armed track's notes suggest, else the chosen fallback.
export const KEY_NAMES = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'];
export const keyName = (index) => KEY_NAMES[index % 12] + (index >= 12 ? ' minor' : ' major');   // 0..11 major, 12..23 minor

const STEPS = [[0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10]];
export const scaleMask = (index) => STEPS[index >= 12 ? 1 : 0].reduce((mask, s) => mask | (1 << ((index + s) % 12)), 0);

// The major or minor key that holds the most note time of a track (tonic weight breaks ties), or null without notes.
export function detectTrackKey(track) {
  const weight = new Array(12).fill(0);
  let total = 0;
  for (const c of track?.clips ?? []) for (const n of c.notes) { const w = Math.max(0.1, n.length); weight[n.pitch % 12] += w; total += w; }
  if (total <= 0) return null;
  let best = -1, key = 0;
  for (let tonic = 0; tonic < 12; ++tonic) for (let minor = 0; minor < 2; ++minor) {
    const index = tonic + 12 * minor, mask = scaleMask(index);
    const score = weight.reduce((a, w, pc) => a + ((mask >> pc) & 1 ? w : 0), 0) + 0.2 * weight[tonic] + (minor ? 0.05 * weight[tonic] : 0);
    if (score > best) { best = score; key = index; }
  }
  return key;
}

export const chordKey = (song, armed, fallback = 0) => (song.keyLock >= 0 ? song.keyLock : detectTrackKey(song.tracks[armed]) ?? fallback);

export function chordPitches(mask, root) {
  const above = (from) => { for (let d = 3; d <= 4; ++d) if ((mask >> ((from + d) % 12)) & 1) return from + d; return -1; };
  let third = above(root); if (third < 0) third = root + 4;
  let fifth = above(third); if (fifth < 0) fifth = third + 3;
  let seventh = above(fifth); if (seventh < 0) seventh = fifth + 3;
  return [root, third, fifth, seventh].filter((p) => p <= 127);
}

// The note of the scale nearest to `pitch` (engine/Music.h): below before above.
export function nearestInMask(mask, pitch, maxDist = 6) {
  const has = (p) => (mask >> (p % 12)) & 1;
  for (let d = 0; d <= maxDist; ++d) {
    if (pitch - d >= 0 && has(pitch - d)) return pitch - d;
    if (pitch + d <= 127 && has(pitch + d)) return pitch + d;
  }
  return pitch;
}

// Turns key presses into chords. `send(status, pitch, velocity, time)` plays one note; a released key ends the chord it started,
// also when chord mode was switched off or the key changed in between.
export class Chords {
  // lock(): the scale mask of the project's locked key, or 0 (key lock off).
  constructor(send, mask, lock = () => 0) { this.send = send; this.mask = mask; this.lock = lock; this.on = false; this.held = new Map(); this.moved = new Map(); }
  midi(status, d1, d2, time) {
    const isOn = (status & 0xf0) === 0x90 && d2 > 0, isOff = (status & 0xf0) === 0x80 || ((status & 0xf0) === 0x90 && d2 === 0);
    // Key lock: the note is moved into the key; the key-up finds the same note again.
    if (isOn) { const mask = this.lock(), to = mask ? nearestInMask(mask, d1) : d1; this.moved.set(d1, to); d1 = to; }
    else if (isOff && this.moved.has(d1)) { const to = this.moved.get(d1); this.moved.delete(d1); d1 = to; }
    if ((isOn || isOff) && this.held.has(d1)) {
      for (const p of this.held.get(d1)) this.send(0x80, p, 0, time);
      this.held.delete(d1);
      if (isOff) return;
    }
    if (!isOn || !this.on) return this.send(status, d1, d2, time);
    const notes = chordPitches(this.mask(), d1);
    this.held.set(d1, notes);
    for (const p of notes) this.send(status, p, d2, time);
  }
}

// Computer keyboard as a piano: the home row plays white keys, the row above the black ones (A W S E D F T G Y H U J K O L P ;), Z / X shift the octave.
export const KEY_SEMITONES = { a: 0, w: 1, s: 2, e: 3, d: 4, f: 5, t: 6, g: 7, y: 8, h: 9, u: 10, j: 11, k: 12, o: 13, l: 14, p: 15, ';': 16 };
export const noteForKey = (key, octave) => {
  const s = KEY_SEMITONES[key.toLowerCase()];
  return s === undefined ? -1 : Math.max(0, Math.min(127, 12 * (octave + 1) + s));   // octave 4: A = middle C (60)
};

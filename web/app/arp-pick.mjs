// Which note of a chord an arpeggiator pattern plays at a step (port of arpPick in engine/Song.h). rng(n): 0..n-1.
export function arpPick(pattern, step, size, rng) {
  if (size <= 1) return 0;
  const period = Math.max(1, 2 * size - 2), fold = () => { const q = step % period; return q < size ? q : period - q; };
  switch (pattern) {
    case 1: return size - 1 - (step % size);
    case 2: return fold();
    case 3: return rng(size);
    case 5: return size - 1 - fold();
    case 6: { const q = step % (2 * size); return q < size ? q : 2 * size - 1 - q; }
    case 7: { const k = step % size; return k % 2 === 0 ? k / 2 : size - 1 - Math.floor(k / 2); }
    case 8: { const k = size - 1 - (step % size); return k % 2 === 0 ? k / 2 : size - 1 - Math.floor(k / 2); }
    default: return step % size;
  }
}

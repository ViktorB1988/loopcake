// The equalizer's figures: the same filter formulas as engine/TrackEq.h, for drawing the curve and dragging its points. No DOM:
// tested by web/test_sound.mjs.
import * as M from '../model.mjs';

export const RATE = 48000;   // the curve is all but the same at other rates
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

// One second-order filter: band 0 a low shelf, 1 and 2 bells, 3 a high shelf. { b0, b1, b2, a1, a2 }
export function biquad(band, freq, gainDb, sampleRate = RATE) {
  const w = 2 * Math.PI * clamp(freq, 10, sampleRate * 0.45) / sampleRate, c = Math.cos(w), s = Math.sin(w), A = 10 ** (gainDb / 40);
  let n0, n1, n2, d0, d1, d2;
  if (band === 1 || band === 2) {
    const alpha = s / (2 * 0.9);
    n0 = 1 + alpha * A; n1 = -2 * c; n2 = 1 - alpha * A; d0 = 1 + alpha / A; d1 = -2 * c; d2 = 1 - alpha / A;
  } else {
    const k = 2 * Math.sqrt(A) * s * 0.7071067811865476, sign = band === 0 ? 1 : -1;
    n0 = A * ((A + 1) - sign * (A - 1) * c + k);
    n1 = sign * 2 * A * ((A - 1) - sign * (A + 1) * c);
    n2 = A * ((A + 1) - sign * (A - 1) * c - k);
    d0 = (A + 1) + sign * (A - 1) * c + k;
    d1 = sign * -2 * ((A - 1) + sign * (A + 1) * c);
    d2 = (A + 1) + sign * (A - 1) * c - k;
  }
  return { b0: n0 / d0, b1: n1 / d0, b2: n2 / d0, a1: d1 / d0, a2: d2 / d0 };
}
// How much louder (dB) a filter makes a tone of `freq`.
export function response(q, freq, sampleRate = RATE) {
  const w = 2 * Math.PI * freq / sampleRate, c1 = Math.cos(w), s1 = Math.sin(w), c2 = Math.cos(2 * w), s2 = Math.sin(2 * w);
  const nr = q.b0 + q.b1 * c1 + q.b2 * c2, ni = q.b1 * s1 + q.b2 * s2, dr = 1 + q.a1 * c1 + q.a2 * c2, di = q.a1 * s1 + q.a2 * s2;
  return 10 * Math.log10(Math.max(1e-12, (nr * nr + ni * ni) / (dr * dr + di * di)));
}
// The height of the line at `freq` (dB), leaving out filter `without`.
export const totalAt = (eq, freq, without = -1) => eq.freq.reduce((db, f0, b) => (b === without ? db : db + response(biquad(b, f0, eq.gain[b]), freq)), 0);

// The plot is { x, y, w, h }; frequencies lie on a logarithmic axis.
export const xOf = (r, freq) => r.x + 6 + (r.w - 12) * (Math.log(freq / M.EQ_LOWEST) / Math.log(M.EQ_HIGHEST / M.EQ_LOWEST));
export const freqAt = (r, x) => M.EQ_LOWEST * (M.EQ_HIGHEST / M.EQ_LOWEST) ** ((x - r.x - 6) / Math.max(1, r.w - 12));
export const yOf = (r, db) => r.y + r.h / 2 - db / M.EQ_MAX_GAIN * (r.h / 2 - 6);
export const pointOf = (r, eq, b) => [xOf(r, eq.freq[b]), clamp(yOf(r, totalAt(eq, eq.freq[b])), r.y, r.y + r.h)];   // on the line

// Point `b` dragged to (x, y): changes `eq` in place. The gain brings the line, with what the other filters add there, under
// the mouse (a shelf is only half way up at its own frequency).
export function dragPoint(eq, b, r, x, y) {
  eq.on = true;
  eq.freq[b] = Math.fround(clamp(freqAt(r, x), M.EQ_LOWEST, M.EQ_HIGHEST));
  const wanted = (r.y + r.h / 2 - y) / (r.h / 2 - 6) * M.EQ_MAX_GAIN, share = b === 0 || b === M.EQ_BANDS - 1 ? 2 : 1;
  eq.gain[b] = Math.fround(clamp((wanted - totalAt(eq, eq.freq[b], b)) * share, -M.EQ_MAX_GAIN, M.EQ_MAX_GAIN));
}
export const readout = (f0, db) => `${f0 < 1000 ? Math.round(f0) + ' Hz' : (f0 / 1000).toFixed(1) + ' kHz'}  ${db > 0.05 ? '+' : ''}${db.toFixed(1)} dB`;

// MIDI file and WAV export (formats of Source/MainExport.cpp). No DOM: used by the app, export-worker.mjs and web/test_export.mjs.
import * as M from '../model.mjs';

export const songEndBeat = (song) => Math.max(0, ...song.tracks.flatMap((tr) => tr.clips.map((c) => c.start + c.length)));

// ---- MIDI: type 1, 480 ticks per beat; track 0 holds tempo and time signature
const TPB = 480;
const varLen = (v) => { const out = [v & 127]; while ((v >>>= 7)) out.unshift((v & 127) | 128); return out; };
const u32 = (v) => [(v >>> 24) & 255, (v >>> 16) & 255, (v >>> 8) & 255, v & 255];
function chunk(events) {   // [tick, order, bytes]
  events.sort((a, b) => a[0] - b[0] || a[1] - b[1]);
  const body = [];
  let at = 0;
  for (const [tick, , bytes] of events) { body.push(...varLen(tick - at), ...bytes); at = tick; }
  body.push(0, 0xff, 0x2f, 0);
  return [0x4d, 0x54, 0x72, 0x6b, ...u32(body.length), ...body];
}
export function midiFile(song) {
  const us = Math.round(60000000 / song.bpm);
  const tracks = [chunk([[0, 0, [0xff, 0x51, 3, (us >>> 16) & 255, (us >>> 8) & 255, us & 255]],
    [0, 0, [0xff, 0x58, 4, song.timeSigNum, Math.round(Math.log2(song.timeSigDen)), 24, 8]]])];
  song.tracks.forEach((tr, t) => {
    const ch = M.INSTRUMENTS[tr.instrument] === 'drums' ? 9 : t % 9;   // channel 10 is the drum channel in General MIDI
    const name = [...new TextEncoder().encode(tr.name)];
    const events = [[0, 0, [0xff, 3, ...varLen(name.length), ...name]]];
    for (const c of tr.clips) M.forEachClipNote(c, (start, length, n) => {
      const on = Math.round(start * TPB), off = Math.max(on + 1, Math.round((start + length) * TPB));
      events.push([on, 2, [0x90 | ch, n.pitch, Math.min(127, Math.max(1, Math.round(n.velocity * 127)))]], [off, 1, [0x80 | ch, n.pitch, 0]]);
    });
    tracks.push(chunk(events));
  });
  return new Uint8Array([0x4d, 0x54, 0x68, 0x64, ...u32(6), 0, 1, (tracks.length >> 8) & 255, tracks.length & 255, TPB >> 8, TPB & 255, ...tracks.flat()]);
}

// ---- WAV: rendered offline by a second engine instance, stereo 24 bit, with a 3 s tail for reverbs, delays and releases
export function renderWav(module, snapshot, song, sampleRate = 48000, onProgress = null, kit = null) {
  let e = null;
  e = new WebAssembly.Instance(module, {
    env: { emscripten_notify_memory_growth: () => {} },
    wasi_snapshot_preview1: { clock_time_get: (id, precision, out) => { new DataView(e.memory.buffer).setBigUint64(out, 0n, true); return 0; } },
  }).exports;
  e._initialize?.();
  e.host_init(sampleRate);
  kit?.forEach((s, i) => e.host_set_drum(i, s.base, s.tune, s.length, s.bright, s.click, s.level));
  const p = e.malloc(snapshot.byteLength);
  new Float64Array(e.memory.buffer, p, snapshot.length).set(snapshot);
  const loaded = e.host_load_snapshot(p, snapshot.length);
  e.free(p);
  if (loaded < 0) throw new Error('the engine rejected the song');
  e.host_set_metronome(0); e.host_set_armed(-1); e.host_set_position(0); e.host_set_playing(1);

  const total = Math.ceil((songEndBeat(song) * 60 / song.bpm + 3) * sampleRate), bytes = total * 6;
  const out = new Uint8Array(44 + bytes), view = new DataView(out.buffer);
  const text = (at, s) => { for (let i = 0; i < s.length; ++i) out[at + i] = s.charCodeAt(i); };
  text(0, 'RIFF'); view.setUint32(4, 36 + bytes, true); text(8, 'WAVEfmt '); view.setUint32(16, 16, true);
  view.setUint16(20, 1, true); view.setUint16(22, 2, true); view.setUint32(24, sampleRate, true); view.setUint32(28, sampleRate * 6, true);
  view.setUint16(32, 6, true); view.setUint16(34, 24, true); text(36, 'data'); view.setUint32(40, bytes, true);
  let at = 44;
  for (let done = 0; done < total; done += 128) {
    const n = Math.min(128, total - done);
    e.host_render(n, done / sampleRate);
    const ch = [new Float32Array(e.memory.buffer, e.host_left(), n), new Float32Array(e.memory.buffer, e.host_right(), n)];
    for (let i = 0; i < n; ++i) for (let c = 0; c < 2; ++c) {
      const v = Math.round(Math.max(-1, Math.min(1, ch[c][i])) * 8388607);
      out[at++] = v & 255; out[at++] = (v >> 8) & 255; out[at++] = (v >> 16) & 255;
    }
    if (onProgress && done % (128 * 1024) === 0) onProgress(done / total);
  }
  return out;
}

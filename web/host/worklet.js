// AudioWorklet host for the Loopcake engine (engine.wasm, see web/host/host.cpp). Message protocol: see engine-client.mjs.

// How much of the audio deadline rendering uses. A worklet only has Date.now(), in whole milliseconds, and a block lasts under
// 3 ms: one block cannot be timed. Many can: the milliseconds counted over a quarter second of blocks add up to the time spent
// (to about 1 %). Once a second it reports the highest quarter, or null when the clock is too coarse to say anything (a browser
// that hides the time from fingerprinting ticks every 16 or 100 ms).
class LoadMeter {
  constructor(rate) { this.rate = rate; this.fine = false; this.last = NaN; this.busy = 0; this.frames = 0; this.quarters = 0; this.peak = 0; this.bad = false; }
  // One rendered block of `n` frames, started and ended at these Date.now() times. Returns the load in percent, null, or undefined (not due).
  add(start, end, n) {
    const step = start - this.last, took = end - start;
    this.last = end;
    if ((step > 0 && step <= 3) || (took > 0 && took <= 3)) this.fine = true;   // the clock has been seen to tick finely
    if (took < 0 || took > 1000) this.bad = true;   // the system clock was set
    else this.busy += took;
    this.frames += n;
    if (this.frames < this.rate / 4) return undefined;
    if (!this.bad) this.peak = Math.max(this.peak, (this.busy * this.rate) / (this.frames * 10));
    this.busy = 0; this.frames = 0; this.bad = false;
    if (++this.quarters < 4) return undefined;
    const load = this.fine ? Math.round(this.peak) : null;
    this.quarters = 0; this.peak = 0;
    return load;
  }
}

class LoopcakeProcessor extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const { module } = options.processorOptions;
    this.blocks = 0;
    this.load = new LoadMeter(sampleRate);
    this.arpDelay = 0;   // audio output delay in seconds: the arpeggiator's lights wait for the sound
    this.statusEvery = Math.max(1, Math.round(sampleRate / 128 / 30));   // ~30 status messages per second
    const self = this;
    this.e = new WebAssembly.Instance(module, {
      env: { emscripten_notify_memory_growth: () => {} },
      wasi_snapshot_preview1: {
        clock_time_get: (id, precision, outPtr) => {
          new DataView(self.e.memory.buffer).setBigUint64(outPtr, BigInt(Math.round(currentTime * 1e9)), true);
          return 0;
        },
      },
    }).exports;
    this.e._initialize?.();
    this.e.host_init(sampleRate);
    this.recPtr = this.e.malloc(8 * 4 * 256);
    this.port.onmessage = (ev) => this.onMessage(ev.data);
    this.port.postMessage({ type: 'ready', sampleRate });
  }

  onMessage(m) {
    const e = this.e;
    switch (m.type) {
      case 'snapshot': {
        const p = e.malloc(m.data.byteLength);
        new Float64Array(e.memory.buffer, p, m.data.length).set(m.data);
        const tracks = e.host_load_snapshot(p, m.data.length, m.keep ? 1 : 0);
        e.free(p);
        this.port.postMessage({ type: 'snapshotLoaded', id: m.id, tracks });
        break;
      }
      case 'set':
        if ('playing' in m) e.host_set_playing(m.playing ? 1 : 0);
        if ('recording' in m && !m.recording) this.port.postMessage({ type: 'passes', passes: e.host_loop_passes?.() ?? 0 });   // (before it is reset)
        if ('songSilent' in m) e.host_set_song_silent?.(m.songSilent ? 1 : 0);
        if ('recording' in m) e.host_set_recording(m.recording ? 1 : 0);
        if ('metronome' in m) e.host_set_metronome(m.metronome ? 1 : 0);
        if ('clickStep' in m) e.host_set_click_step(m.clickStep);
        if ('countInEnd' in m) e.host_set_count_in_end(m.countInEnd);
        if ('master' in m) e.host_set_master(m.master);
        if ('armed' in m) e.host_set_armed(m.armed);
        if ('soloTrack' in m) e.host_set_solo_track(m.soloTrack);
        if ('midiLatency' in m) e.host_set_midi_latency(m.midiLatency);
        if ('arpDelay' in m) this.arpDelay = m.arpDelay;
        break;
      case 'drum': e.host_set_drum?.(m.pad, m.base, m.tune, m.length, m.bright, m.click, m.level); break;
      case 'position': e.host_set_position(m.beats); break;
      case 'solo':
        e.host_solo_clear();
        for (const [t, c] of m.clips) e.host_solo_add(t, c);
        e.host_solo_commit();
        break;
      case 'loop': e.host_set_loop?.(m.on ? 1 : 0, m.start, m.end); break;
      case 'midi': e.host_midi(m.at, m.status, m.d1, m.d2, m.tone || 0); break;
      case 'panic': e.host_panic(); break;
    }
  }

  process(inputs, outputs) {
    const started = Date.now();
    const out = outputs[0];
    const n = out[0].length;
    const e = this.e;
    e.host_render(n, currentTime);
    const mem = e.memory.buffer;
    out[0].set(new Float32Array(mem, e.host_left(), n));
    if (out.length > 1) out[1].set(new Float32Array(mem, e.host_right(), n));

    if (++this.blocks % this.statusEvery === 0) {
      const peaks = new Float32Array(17);   // tracks 0-15, master
      for (let t = 0; t < 16; ++t) peaks[t] = e.host_track_peak(t);
      peaks[16] = e.host_master_peak();
      const arp = [];   // [track * 128 + pitch, level] of the notes an arpeggiator plays right now
      if (e.host_arp_levels) {
        const ptr = e.host_arp_levels(this.arpDelay), levels = new Float32Array(e.memory.buffer, ptr, 16 * 128);
        for (let k = 0; k < levels.length; ++k) if (levels[k] > 0) arp.push([k, levels[k]]);
      }
      this.port.postMessage({ type: 'status', beats: e.host_position(), peaks, arp, passes: e.host_loop_passes?.() ?? 0 });
      const count = e.host_take_recorded(this.recPtr, 256);
      if (count > 0) this.port.postMessage({ type: 'recorded', events: new Float64Array(e.memory.buffer, this.recPtr, count * 4).slice() });
    }
    const load = this.load.add(started, Date.now(), n);   // (the whole of process(), except this line's own message)
    if (load !== undefined) this.port.postMessage({ type: 'load', load });
    return true;
  }
}
registerProcessor('loopcake-engine', LoopcakeProcessor);

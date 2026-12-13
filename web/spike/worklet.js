// AudioWorklet host: runs engine::Core (compiled to wasm) and renders 128 frames per call.
class LoopcakeProcessor extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const { module } = options.processorOptions;
    this.blocks = 0;
    const self = this;
    const imports = {
      env: { emscripten_notify_memory_growth: () => {} },
      wasi_snapshot_preview1: {
        clock_time_get: (id, precision, outPtr) => {
          new BigUint64Array(self.e.memory.buffer, outPtr, 1)[0] = BigInt(Math.round(currentTime * 1e9));
          return 0;
        },
      },
    };
    const inst = new WebAssembly.Instance(module, imports);
    this.e = inst.exports;
    if (this.e._initialize) this.e._initialize();
    this.e.spike_init(sampleRate);
    this.port.onmessage = (ev) => {
      const m = ev.data, e = this.e;
      if (m.type === 'note') e.spike_note(m.on ? 1 : 0, m.note, m.velocity ?? 100);
      else if (m.type === 'demo') e.spike_demo();
      else if (m.type === 'play') e.spike_play(m.on ? 1 : 0);
      else if (m.type === 'instrument') e.spike_instrument(m.track, m.instrument);
    };
    this.port.postMessage({ type: 'ready', sampleRate });
  }

  process(inputs, outputs) {
    const out = outputs[0];
    const n = out[0].length;   // 128
    const e = this.e;
    e.spike_render(n);
    const mem = e.memory.buffer;
    out[0].set(new Float32Array(mem, e.spike_left(), n));
    if (out.length > 1) out[1].set(new Float32Array(mem, e.spike_right(), n));
    if (++this.blocks % 12 === 0)
      this.port.postMessage({ type: 'status', peak: e.spike_master_peak(), beats: e.spike_position() });
    return true;
  }
}
registerProcessor('loopcake', LoopcakeProcessor);

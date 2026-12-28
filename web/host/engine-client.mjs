// Main-thread side of the engine. Wraps the AudioWorklet and its message protocol.
//
//   main -> worklet                                            worklet -> main
//   { type: 'snapshot', id, data: Float64Array }  (transfer)   { type: 'ready', sampleRate }
//   { type: 'set', playing?, recording?, metronome?,           { type: 'snapshotLoaded', id, tracks }   (tracks = -1: rejected)
//        clickStep?, countInEnd?, master?, armed?,             { type: 'status', beats, peaks[17] }     (~30 per second; peaks: tracks 0-15, master)
//        soloTrack?, midiLatency?, arpDelay? }                 (status also carries arp: [[track * 128 + pitch, level], ...])
//                                                             { type: 'recorded', events }             (4 doubles per event: samplePos, status, d1, d2)
//   { type: 'position', beats }
//   { type: 'solo', clips: [[track, clip], ...] }
//   { type: 'midi', at, status, d1, d2 }   (at = audio-clock seconds)
//   { type: 'panic' }
//   { type: 'drum', pad, base, tune, length, bright, click, level }
//   { type: 'loop', on, start, end }                          { type: 'passes', passes }   (answer to recording: false)
//                                                             { type: 'load', load }       (once a second: percent of the audio deadline, or null)

export class EngineClient {
  static async create(ctx, { wasmUrl, workletUrl }) {
    const resp = await fetch(wasmUrl);
    if (!resp.ok) throw new Error(`cannot load ${wasmUrl}: HTTP ${resp.status}`);
    const module = await WebAssembly.compile(await resp.arrayBuffer());
    await ctx.audioWorklet.addModule(workletUrl);
    const node = new AudioWorkletNode(ctx, 'loopcake-engine', { outputChannelCount: [2], processorOptions: { module } });
    const client = new EngineClient(ctx, node);
    await new Promise((resolve, reject) => {
      node.onprocessorerror = () => reject(new Error('the engine crashed in the audio thread'));
      client.#onReady = resolve;
    });
    node.onprocessorerror = () => client.onError?.(new Error('the engine crashed in the audio thread'));
    node.connect(ctx.destination);
    return client;
  }

  #onReady; #pending = new Map(); #nextId = 1;
  onStatus = null; onRecorded = null; onError = null; onLoad = null;
  beats = 0;
  loopPasses = 0;                                             // of the recording that was stopped last
  livePasses = 0; #recording = false;                         // of the running one (kept after its stop)
  #arp = new Map(); #arpDelay = 0;

  constructor(ctx, node) {
    this.ctx = ctx; this.node = node;
    node.port.onmessage = (ev) => {
      const m = ev.data;
      if (m.type === 'ready') this.#onReady?.();
      else if (m.type === 'status') {
        this.beats = m.beats; this.#arp = new Map(m.arp);
        if (this.#recording) this.livePasses = m.passes ?? 0;
        const delay = Math.min(0.3, Math.max(0, this.outputLatency || 0));
        if (delay !== this.#arpDelay) this.#send({ type: 'set', arpDelay: (this.#arpDelay = delay) });
        this.onStatus?.(m);
      }
      else if (m.type === 'passes') this.loopPasses = m.passes;
      else if (m.type === 'load') this.onLoad?.(m.load);
      else if (m.type === 'recorded') this.onRecorded?.(m.events);
      else if (m.type === 'snapshotLoaded') { this.#pending.get(m.id)?.(m.tracks); this.#pending.delete(m.id); }
    };
  }

  #send(m, transfer) { this.node.port.postMessage(m, transfer ?? []); }

  // Hands a song snapshot (web/snapshot.mjs writeSnapshot) to the engine; resolves with the track count (-1 if it was rejected).
  // keepVoices: only the sound changed, so what is sounding plays on.
  loadSong(snapshot, keepVoices = false) {
    const id = this.#nextId++;
    const data = snapshot.slice();   // keep the caller's array usable
    return new Promise((resolve) => { this.#pending.set(id, resolve); this.#send({ type: 'snapshot', id, data, keep: keepVoices }, [data.buffer]); });
  }

  setPlaying(on) { this.#send({ type: 'set', playing: !!on }); }
  setRecording(on) { this.#send({ type: 'set', recording: !!on }); }
  setMetronome(on) { this.#send({ type: 'set', metronome: !!on }); }
  setClickStep(beats) { this.#send({ type: 'set', clickStep: beats }); }
  setCountInEnd(beats) { this.#send({ type: 'set', countInEnd: beats }); }   // (far below 0: no count-in)
  setMaster(v) { this.#send({ type: 'set', master: v }); }
  setArmed(track) { this.#send({ type: 'set', armed: track }); }          // -1: no armed track
  setSoloTrack(track) { this.#send({ type: 'set', soloTrack: track }); }  // -1: all tracks
  setSoloClips(clips) { this.#send({ type: 'solo', clips }); }
  setMidiLatency(seconds) { this.#send({ type: 'set', midiLatency: seconds }); }
  // What a drum pad sounds like: { base (-1: its own), tune, length, bright, click, level }.
  setDrum(pad, sound) { this.#send({ type: 'drum', pad, ...sound }); }
  setPosition(beats) { this.#send({ type: 'position', beats }); }
  panic() { this.#send({ type: 'panic' }); }
  setLoop(on, start = 0, end = 0) { this.#send({ type: 'loop', on: !!on, start, end }); }

  // Recording with a count-in: `countIn` clicks, then the take starts at `startBeat`.
  // `silent`: the song is not played while recording (only the metronome and live notes).
  startRecording(startBeat = 0, countIn = 3, silent = false) {
    this.#recording = true; this.livePasses = 0;
    this.#send({ type: 'set', songSilent: silent, recording: true, playing: false });
    this.#send({ type: 'position', beats: startBeat - countIn });
    this.#send({ type: 'set', countInEnd: countIn > 0 ? startBeat : -1e9, playing: true });
  }
  stop() { this.#recording = false; this.#send({ type: 'set', playing: false, recording: false }); }

  // What the player hears lags what the worklet renders by this much (seconds). Chrome reports it; elsewhere the base latency is the best guess.
  get outputLatency() { return this.ctx.outputLatency > 0 ? this.ctx.outputLatency : (this.ctx.baseLatency || 0); }

  // Gaps the audio device reports since the engine started, or 0 where the browser cannot tell (only some have playbackStats).
  get dropouts() { return this.ctx.playbackStats?.underrunEvents ?? 0; }

  // How brightly to light the held note `pitch` of a track: 1 while its arpeggiator plays it (as heard now), then fading.
  arpLevel(track, pitch) { return this.#arp.get(track * 128 + pitch) ?? 0; }

  // Live note events. `timeStamp` is the DOMHighResTimeStamp of the input event (performance.now() scale); default: now.
  // `at` is on the clock the worklet renders on, which runs ahead of `getOutputTimestamp().contextTime` (the heard clock) by the output
  // latency; stamping with the heard clock would make every note arrive "late" and play at the next block, jittering by up to a block.
  midi(status, d1, d2, timeStamp = performance.now(), tone = 0) {
    let at = this.ctx.currentTime;
    const ts = this.ctx.getOutputTimestamp?.();
    if (ts && ts.performanceTime > 0) at = ts.contextTime + (timeStamp - ts.performanceTime) / 1000 + this.outputLatency;
    else at += (timeStamp - performance.now()) / 1000;
    this.#send({ type: 'midi', at, status, d1, d2, ...(tone && { tone }) });
  }
  noteOn(note, velocity = 100, timeStamp) { this.midi(0x90, note, velocity, timeStamp); }
  noteOff(note, timeStamp) { this.midi(0x80, note, 0, timeStamp); }
}

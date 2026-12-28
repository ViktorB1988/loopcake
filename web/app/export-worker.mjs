// Renders the song to a WAV file off the main thread. In: { snapshot, song, wasmUrl, kit (the drum sounds) }. Out: { progress } ... { wav } or { error }.
import { renderWav } from './export.mjs';

self.onmessage = async ({ data }) => {
  try {
    const resp = await fetch(data.wasmUrl);
    if (!resp.ok) throw new Error(`cannot load the engine (HTTP ${resp.status})`);
    const module = await WebAssembly.compile(await resp.arrayBuffer());
    const wav = renderWav(module, data.snapshot, data.song, 48000, (progress) => self.postMessage({ progress }), data.kit);
    self.postMessage({ wav }, [wav.buffer]);
  } catch (e) { self.postMessage({ error: e.message }); }
};

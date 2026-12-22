# Loopcake on the web: technical plan (GitHub Pages)

Status: plan only, nothing implemented; all open decisions are made (section 12). Goal: run Loopcake in a browser, hosted as a
static site on GitHub Pages (`https://viktorb1988.github.io/loopcake/`), with no server component. GitHub Pages on a free
account requires a public repository (the plan assumes the repo is public, see licence decision).

## 1. Constraints from GitHub Pages

- Static files only (HTML/JS/CSS/WASM/assets). No backend, no server-side headers.
- HTTPS is provided, so Web MIDI, AudioWorklet and secure-context APIs work.
- **No custom HTTP headers.** `SharedArrayBuffer` needs COOP/COEP headers, which Pages cannot set.
  Workaround: a service worker that re-serves the page with the headers (`coi-serviceworker`), or avoid
  `SharedArrayBuffer` entirely (preferred, see 4.3).
- Limits: 1 GB site, ~100 GB/month bandwidth. Plenty if instruments are synthesized (no sample libraries).
- Deployment: GitHub Actions workflow builds and publishes the Pages artifact on every push to `main` (no `gh-pages` branch).

## 2. What cannot be ported, and what replaces it

| Desktop feature | Web situation | Decision |
|---|---|---|
| JUCE UI (`Component`, `Graphics`, `LookAndFeel`) | JUCE has no browser target | Rewrite UI (see 3) |
| VST3 hosting (`PluginHost`) | Impossible in a browser | Drop. Optional later: WebAudio Modules (WAM) / CLAP-web plugins |
| ASIO/WASAPI device selection | Browser picks the output device | Drop; offer `setSinkId` output device chooser where supported |
| MIDI in via JUCE | Web MIDI API | Chrome, Edge and Firefox 108+ (permission prompt). **Not in Safari.** Keyboard + on-screen keys as fallback |
| `.dawproj` files on disk, autosave, reopen last project | File System Access API (Chrome/Edge only; Firefox uses file picker + download) + IndexedDB | See 6 |
| Render to WAV | OfflineAudioContext + WAV encoder | Straightforward |
| Export MIDI file | Pure JS writer | Straightforward |
| Native app icon / installer | PWA manifest (installable) | See 8 |

Windows-only, MIDI-only, no audio tracks: these SPEC decisions stay; the web version stays MIDI-only.

## 3. Architecture options

The existing code base is ~11k lines of C++: about 3k of DSP/engine/model code and ~8k of JUCE UI (`MainComponent.cpp` alone is ~3k).

### Option A (chosen): rewrite UI in TypeScript, reuse DSP via WASM
- Keep the audio engines (`SynthEngine`, `DrumEngine`, `PianoEngine`, `ToneEngine`, `Effects`, `Sequencer` core) in C++,
  compile with **Emscripten** to a WASM module that runs inside an **AudioWorklet**.
- Strip JUCE out of that code first. Actual usage today (~190 references): `juce::AudioBuffer`, `juce::MidiBuffer`/`MidiMessage`,
  `juce::Synthesiser`/`SynthesiserVoice`/`SynthesiserSound` (voice allocation in Synth/Piano/Tone engines), `juce::ADSR`,
  `juce::dsp::StateVariableTPTFilter` and `juce::dsp::Compressor`, `juce::SpinLock`, `juce::Random`, `juce::jmin/jmax/jlimit`.
  Replace with plain C++: float arrays, own voice pool, own ADSR, own TPT filter and compressor, `std::atomic`/lock-free swap, `<random>` or a small PRNG.
  This is the main porting cost of option A.
- `Sequencer` mixes engine code with desktop-only parts (VST `AudioPluginInstance` hosting, `AudioSource` plumbing, device MIDI).
  Split it: portable `engine/` core (transport, clip scheduling, arp, metronome, fades, solo, per-track mixing) and a thin JUCE adapter in `Source/`
  that feeds `juce::AudioBuffer`s and VST output into it.
- UI, model, undo, piano roll, timeline, mixer: TypeScript + Canvas 2D (see 5).
- Pros: after the refactor desktop and web run the same engine code, so they sound the same and fixes land in both.
- Cons: two languages, build pipeline with Emscripten, WASM in AudioWorklet needs care (see 4).

### Option B (rejected): full TypeScript rewrite
- Engines re-implemented in TS/AudioWorklet (or Rust to WASM).
- Pros: one language, simple tooling. Cons: every instrument (~50 presets incl. ambient/noise, acid, piano, drums) must be re-tuned by ear; double maintenance forever.

### Option C: JUCE to WASM directly
- JUCE does not officially support Emscripten; community forks exist but are fragile (no Component peer, no audio device, threading). Not recommended.

Decision made: A (section 12). B is kept above only for the record.

## 4. Audio engine

### 4.1 Signal path
`AudioContext` → `AudioWorkletNode("loopcake-engine")` → `GainNode` (master) → destination.
Whole engine (all tracks, mixing, effects, sequencing) runs inside one worklet processor, as it does in the desktop `Sequencer::processBlock`.
Per-track engines render into per-track buffers, then volume/pan/insert effects, then summed with master volume.

### 4.2 Worklet specifics
- `process()` is called with 128-frame blocks; the desktop code works on larger blocks. Either loop internal 128-sample steps or accumulate; the metronome/arp/sequencing timing logic uses sample-accurate offsets, keep that.
- WASM instantiation inside the worklet: fetch + compile on the main thread, send the `WebAssembly.Module` via `port.postMessage`, instantiate in the worklet (worklets cannot `fetch`).
- No allocation in `process()`; preallocate in WASM linear memory.
- Sample rate comes from the `AudioContext` (usually 44.1/48 kHz); engines must already be rate-agnostic (check `prepare(sampleRate)` paths).

### 4.3 Main thread <-> worklet communication (no SharedArrayBuffer)
- Commands (`postMessage` with a small binary or JSON message): set song snapshot, live note on/off, set track parameter, transport start/stop/seek, solo sets, armed track, metronome/key-lock settings, stop fade.
- Immutable song snapshot concept (`shared_ptr<const Song>`) maps well: post a serialized compact snapshot, worklet swaps it atomically at block start.
- Worklet to main: playhead position (post ~60 times per second), meter levels, "sounding" info, recording events (notes played), end-of-playback.
- For tight meter/playhead sync later: optional SAB behind the `coi-serviceworker` shim. Not needed for v1.

### 4.4 Latency and scheduling
- `AudioContext({ latencyHint: 'interactive' })`; expect 10-40 ms. Show `baseLatency + outputLatency` in the UI.
- Live MIDI playing: Web MIDI event timestamps to worklet `noteOn` immediately (no look-ahead); recording must subtract measured output latency to place notes correctly (same issue as on desktop, but latency is unknown/variable: offer a manual "recording offset" setting).
- Browser autoplay policy: the `AudioContext` must be created/resumed from a user gesture, so show a "Click to start" overlay at first load.

### 4.5 Offline render (WAV export)
Run the same WASM engine in an `OfflineAudioContext` (worklet is supported there) or, simpler, instantiate the module in a normal Worker and pump blocks faster than real time. Encode 16/24-bit PCM WAV in JS; download via `Blob` + `<a download>`.

## 5. UI

### 5.1 Technology
- TypeScript, bundled with **Vite**. UI framework: none or a tiny one (Preact/Lit) for dialogs/menus; the timeline, piano roll, mixer and dials are custom-drawn on `<canvas>` exactly like the JUCE versions (these components are paint-heavy and hit-test their own geometry).
- Use `devicePixelRatio` scaling and `requestAnimationFrame` redraw on dirty flag.
- Theme: port `Palette.h` and `FlatLook.h` values to CSS variables + canvas constants ("Berry" theme, track colour swatches).

### 5.2 Component mapping
| Desktop | Web |
|---|---|
| `MainComponent` (transport, menus, toolbar, routing) | `App` controller + toolbar DOM + keyboard handler |
| `TimelineComponent` (lanes, take lanes, title bars, multi-select, drag/trim/ripple, automation, mute veil) | `TimelineCanvas` class, same geometry helpers (`laneH`, `blockH`, `clipTop`, `laneAtY`, `trackAt`) |
| `PianoRollComponent` | `PianoRollCanvas` |
| `MixerPanel`, `CakeDial` | `MixerView` (DOM faders) + canvas dials |
| `BottomTabs`, `EffectsPanel`, `EnvPanel`, `ArpPanel`, `InstrumentPicker` | DOM panels / modal dialogs |
| `juce::PopupMenu`, `AlertWindow`, `CallOutBox` | HTML context menu + modal dialog components styled like `FlatLook` |
| Tooltips | native `title` or small custom tooltip |
| Mouse (click, double-click, drag, shift, right-click) | Pointer Events (`pointerdown/move/up`, `setPointerCapture`), `contextmenu` event; keep the same selection semantics (toggle-on-up, shift multi-select, group drag) |
| Keyboard shortcuts (S, H, Tab, Del, Esc, Ctrl+C/X/V/Z, space) | `keydown` handler; avoid clashing with browser shortcuts (Ctrl+S, Ctrl+W, F5) via `preventDefault` where allowed |

### 5.3 Touch
Out of scope for v1 (controller-centric desktop app). Do not break basic scrolling on tablets; document as unsupported.

## 6. Data model, persistence, project files

- Port `Song.h` to TypeScript interfaces (`Song`, `Track`, `Clip`, `Note`, `Instrument` enum with the same integer order, because project files store instrument indices) and the helpers (`tidyTakes`, `freeClipStart`, `clampClipExtent`, `laneCountOf`, `detectTrackKey`, `forEachClipNote`).
- **Unit-test these against the C++ outputs** with shared fixtures (see 10).
- Undo/redo: keep the immutable-snapshot approach (structural sharing via `structuredClone` or spread; the C++ shares unchanged tracks).
- Project file: reuse the existing `.dawproj` format. It is JSON (`ProjectFile.cpp`, `version` 2, written via `juce::DynamicObject`; settings are separate XML). The web loader/saver must read and write the same schema (semantic, not byte-for-byte, compatibility) so projects open in both apps; keep unknown/VST fields untouched so a round trip does not lose them. Any schema change must bump `version` and be made in both apps together.
- Storage:
  - **Autosave / reopen last project:** IndexedDB (project JSON + settings). Equivalent of `settings.xml` is `localStorage`/IndexedDB.
  - **Open/Save as file:** File System Access API (`showOpenFilePicker`, `showSaveFilePicker`) on Chrome/Edge; fallback `<input type=file>` + download link on Firefox. Warn on close with unsaved changes (`beforeunload`).
  - Warn about storage eviction (private windows, cleared site data); offer "Download backup".
- Settings to persist: metronome, countIn, quantizeRec, quantizeGrid, pianoSnap, closeGap, gapAsked, armedTrack, mixerOpen, bottomHeight, clickStep, keyLock, MIDI mappings.

## 7. MIDI

- `navigator.requestMIDIAccess({ sysex: false })`; list inputs, auto-open all or a user-picked one; hotplug via `onstatechange`.
- Port `MidiLearn` (per-device profiles keyed by `input.id`/`name`) and chord mode / key lock logic (`handleIncomingMidiMessage`) to TS; the live note path should go straight to the worklet.
- Sustain pedal, pitch bend, CC handling as on desktop (check what `MainComponent` supports today).
- The "stuck MIDI port" problem from desktop does not exist in the browser, but another tab/app holding the port can block it: show a clear error.
- Browsers without Web MIDI: show a banner; computer keyboard play (A-W-S-E... piano layout) and on-screen keys as fallback.

## 8. Packaging and hosting

- Vite config with `base: '/loopcake/'` (project page).
- `.github/workflows/pages.yml`: checkout, set up Node, set up Emscripten via `emsdk`, build WASM, `npm ci && npm run build`, upload `dist/` with `actions/upload-pages-artifact`, deploy with `actions/deploy-pages`. Enable Pages (source: GitHub Actions) in repo settings.
- WASM and worklet files hashed by Vite; service worker for offline use (Workbox or hand-written precache) and PWA manifest (icon from `assets/icon.png`), so it can be installed and run offline.
- Repo layout proposal: `web/` (Vite project), `engine/` (portable C++ DSP + CMake/emscripten build, also consumed by the desktop JUCE build), `Source/` unchanged for now.
- Browser support matrix: Chrome/Edge (full), Firefox (MIDI with prompt, no File System Access: download/upload instead), Safari (unsupported: no Web MIDI). State this in the README.

## 9. Work breakdown (suggested order)

1. **Spike (1-2 days):** a minimal Emscripten-built engine (one synth voice, plain C++) playing a note in an AudioWorklet on a real Pages deployment; also test Web MIDI note-in in Chrome and Firefox and measure `process()` cost. Go/no-go for the rest.
2. **Engine extraction:** remove JUCE from `SynthEngine`, `DrumEngine`, `PianoEngine`, `ToneEngine`, `Effects`, and the Sequencer core into `engine/` (pure C++). The desktop build consumes it through the JUCE adapter. Verify with a before/after render of fixed songs: replacing JUCE's filters, ADSR and compressor changes the numbers slightly, so compare within a tolerance plus a listening check, and keep the old render as the reference.
3. **Worklet host + message protocol**, metronome, transport, stop fade, solo/armed logic.  **(done, see below)**
4. **Model + undo + project load/save** in TS with fixtures from real `.dawproj` files.  **(done, see below)**
5. **Timeline view** (lanes, clips, take lanes, playhead, zoom/scroll, selection, drag/trim/split/ripple).
6. **Piano roll** (notes edit, quantize, cross-track paste, snap, velocity, ARP button).
7. **Live input:** Web MIDI, computer-keyboard play, recording with quantize, count-in, take lanes, chord mode, key lock.
8. **Mixer, insert effects, envelope editor, arpeggiator panel, automation lanes, instrument picker with preview.**
9. **Export:** WAV render, MIDI file.
10. **Persistence/PWA/offline, settings, autosave, error banners, help/shortcut sheet.**
11. **CI/CD to Pages, README, licence check, browser matrix (Chrome/Edge/Firefox), combined performance and polish pass before the first public release.**

**Progress on step 2 (engine extraction):** the sound engine is now JUCE-free in `engine/`: scheduler with solo rules, arpeggiator,
metronome, track gain/pan, stop fade, plain `MidiEvent`/`Rng`, and the voice engines (`SynthEngine`, `PianoEngine`, `ToneEngine`,
`DrumEngine`) on top of ported primitives (`Adsr`, `TptFilter`, `VoicePool` = replacement for `juce::Synthesiser`, `Smoothed`), plus all
five built-in effects (`Effects.cpp`: delay, Freeverb reverb, chorus, distortion, compressor, ported from the JUCE 8 classes - keep the
attribution). `Song.h`/`Music.h` have no JUCE either. The ports are sample-identical: `tests/GoldenRender.cpp` renders 76 scenarios
(every instrument, voice stealing, every effect, arp, metronome, multi-track) through the real `Sequencer`, and `tests/golden_baseline.txt`
matches bit for bit before and after. `tests/SongEditTest.cpp` compiles the whole engine with no JUCE at all (`cmake -S tests -B build_tests`).
The sequencer core is extracted too: `engine/Core.{h,cpp}` holds transport, playback, recording capture (own ring buffer),
arpeggiators, engines, effects and mixing; `Sequencer` is now only the JUCE adapter (audio device block, `MidiMessageCollector` ->
plain events, VST3 instrument/effect hosting through `engine::InstrumentHost` and `Core::installEffect`). Still 76/76 bit-identical,
and `Core` has a JUCE-free smoke test. Next: live-MIDI timestamping for the browser (the collector's job on the desktop), then the
WASM build spike (Emscripten + AudioWorklet calling `Core::render`).

**Spike result (step 1, done):** `web/spike/` builds the real `engine::Core` to a 131 KB standalone wasm with Emscripten (`build.sh`, no JS
glue; only two imports), runs it in an AudioWorklet and plays the 4-track demo with effects, live notes from the computer keyboard and
Web MIDI. Node benchmark (`bench.js`): 70 us per 128-sample block at 48 kHz for the demo = 2.6 % of the budget. Verdict: go. Still to
check: live MIDI latency feel in Chrome/Firefox, and a tolerance-based golden compare for wasm (libm results may differ from MSVC).
Serve with `python -m http.server 8765 --directory web/spike`.

**Decision: who owns the model (measured with `web/spike/model_bench.cjs`).** The TypeScript side owns the song: UI, editing, undo,
`.dawproj` load/save (JSON is native there). The worklet receives a *flat binary snapshot* (one Float64Array: tracks, clips, notes and the
per-track settings) and builds `engine::Song` from it. Reasons, from the measurements (block budget 2.67 ms; setSong runs on the audio thread):

| song | notes | JSON parsed in wasm | flat array in wasm | JS `JSON.parse` |
|---|---|---|---|---|
| small | 1,024 | 1.2 ms | 0.01 ms | 0.11 ms |
| typical (8x24x32) | 6,144 | 6.2 ms (over budget: audible glitch) | 0.04 ms | 0.6 ms |
| large | 30,720 | 31 ms | 0.14 ms | 3 ms |
| extreme | 153,600 | 158 ms | 0.75 ms | 15 ms |

So sending the project as JSON text to the engine is out; a whole-song flat snapshot per edit is cheap enough to send on every edit
or drag step. Consequences: (1) the JUCE-free `ProjectFile` in C++ is no longer needed for the web (refactoring item 3 dropped); (2) the
editing rules in `SongEdit.h` (~220 lines), `Music.h` and the file format (~280 lines) exist twice, in C++ and TS - keep them honest with
shared fixtures: the same edit scenarios and real `.dawproj` files run against both implementations and the resulting JSON must match,
and files written by either side must load in the other; (3) new item: a `SongSnapshot` reader in `engine/` (flat array -> `Song`) with a
test that round-trips a `Song` through the snapshot writer.

**Song snapshot (done).** `engine/SongSnapshot.{h,cpp}` defines the flat format (layout in the header) with `write`/`read`; `Core::applySettings`
applies levels, pan, mute, tone, envelope, instrument, master volume and built-in effects like the desktop's `syncEngines`. The TypeScript
side is `web/snapshot.mjs` (`.dawproj` -> playback model -> snapshot, a port of `ProjectFile::fromJson` for the engine's fields).
`web/test_snapshot.mjs` checks, bit for bit, that the desktop loader (`SnapshotDump dump`, built from `tests/SnapshotDump.cpp`), the
TypeScript loader and a wasm read/write round trip agree, and that the engine plays the result; it passes for
`tests/fixtures/all_features.dawproj` (all 8 tracks, every setting) and for a real project. `SongEditTest` covers round trip and rejection of
truncated / unknown-version / absurd data. Not in the snapshot: names, colours, collapsed, VST state, lanes, envelope stash (UI-only).

Rough size for full parity: 14-20 weeks for a single developer (engine extraction 3-4, UI canvases 5-7, remainder 4-6, polish 2-3). The estimate is coarse; the spike and step 2 should refine it.

## 10. Testing

- **Golden audio tests:** render fixed songs offline with the desktop adapter and the WASM build of the same `engine/`, compare WAVs (expected near-identical; allow tiny float differences between compilers).
- Model tests (Vitest): `tidyTakes`, clip placement, key detection, transposition, ProjectFile round trip using real project files (e.g. the existing `Orbitally.dawproj`).
- UI interaction tests (Playwright): click/shift-click selection, track highlight toggle, drag clip, open piano roll, Esc closes; a virtual MIDI device is hard to automate, so test MIDI by injecting messages into the handler.
- Latency/glitch check: sustained playback of a heavy song for 10 minutes without underruns; measure `process()` time budget in the worklet (target < 50 % of the 128-frame budget on a mid laptop).

## 11. Risks and open questions

- **Performance in AudioWorklet:** WASM is fine, but many tracks × heavy instruments (ambient/noise with long filters, reverb) must fit the 128-frame real-time budget on low-end machines. Needs a CPU meter and per-instrument profiling early.
- **Browser gaps:** Safari unsupported (no Web MIDI); Firefox lacks File System Access (download/upload fallback). Decided, see section 12.
- **VST3 users:** feature loss on web is permanent; decided: desktop stays in parallel.
- **Project compatibility:** decided: fully compatible both ways (section 12).
- **Licensing:** decided GPLv3 (section 12). A `LICENSE` file already exists in the repo; confirm it is GPLv3 and add licence notices/README text for the web build. JUCE stays desktop-only; `engine/` has no JUCE code.
- **Recording latency compensation** is unknown per device; needs a user-adjustable offset (and a tap-test calibrator).
- **Storage persistence:** call `navigator.storage.persist()` to reduce eviction risk.

## 12. Decisions (made)

1. **Engine:** option A. Reuse the C++ engines, compiled to WASM (JUCE stripped from the engine code).
2. **Browsers:** Chrome, Edge and Firefox. Web MIDI works in all three (Firefox 108+, one permission prompt).
   Firefox has no File System Access API, so open/save uses file picker + download there.
   Safari has no Web MIDI: show a notice and offer computer-keyboard play only (not a supported target).
3. **Desktop app:** stays in parallel (VST3, ASIO). Both builds share the portable `engine/` folder.
4. **Address:** `https://viktorb1988.github.io/loopcake/` (Vite `base: '/loopcake/'`), no custom domain.
5. **Project files:** fully compatible both ways (same `.dawproj`); VST fields are preserved but ignored on the web.
6. **v1 scope:** full parity with the desktop app (except VST3): effects, automation, arpeggiator, envelope editor, take lanes, chord mode, key lock, export. No staged release; work order in section 9 therefore ends with a combined polish pass before the first public release.
7. **Licence:** open source, GPLv3 (public repo). JUCE may stay in the desktop build; the shared `engine/` still avoids JUCE so it stays reusable.

**Worklet host (step 3, done):** `web/host/` has `host.cpp` (C API around `engine::Core`: snapshot load via `applySettings` + `setSong`, transport, metronome,
count-in, armed/solo, live MIDI, meters, recorded events), `worklet.js` (processor `loopcake-engine`), `engine-client.mjs` (main-thread API; protocol described
in its header) and `index.html` (demo: open a `.dawproj`, play/record, keyboard + Web MIDI, meters). Build with `sh web/build.sh` (-> `web/host/engine.wasm`, git-ignored).
Live MIDI uses `engine::LiveQueue`: audio-clock timestamps + a fixed latency (default 8 ms) become sample offsets. `node web/test_host.mjs` runs the real
worklet in Node and checks protocol, transport, solo, live-note onset and recording. Serve the `web` folder and open `/host/`. Open: real-browser latency
measurement, desktop `syncEngines` still has its own copy of `applySettings`.

**TypeScript model (step 4, done):** `web/model.mjs` holds the full song model (all fields of `Song.h`, incl. names, colours, VST slots, env stash, take lanes),
`parseProject`/`serializeProject` (port of `ProjectFile`), all `SongEdit` operations as pure functions (they return a new song, the old one is untouched)
and `History` (undo/redo with merged slider drags). `web/snapshot.mjs` now only turns a model song into the engine snapshot.
`node web/test_model.mjs` checks load+save against the desktop (`SnapshotDump resave`) for two fixtures (`all_features`, hand-made `model_features` with
out-of-range values, VST slots, overlapping clips) and optional extra files, plus edit/undo tests. Found and fixed a desktop bug on the way: a VST instrument
track was saved as "vst" but loaded back as a synth.

**Desktop clean-up before the UI work (done):** `syncEngines` now uses `Core::applyTrackSettings` (the effects part stays in `syncEffects` because of VST handling);
`Song.h`, `SongEdit.h`, `Music.h`, `DrumKit.h` live in `engine/`; `test_model.mjs` runs edit sequences through the desktop `SongEdit` (`SnapshotDump edit`)
and the TS edits and compares the resulting projects. Golden render still 76/76 identical.

## Section markers and repeat section

`Song.markers` (`{beat, name}`, sorted, max 64) is saved in `.dawproj` as optional `"markers": [[beat, "name"]]`. A section runs from a marker to the next one (the last: to the end of the last clip). `SongEdit::repeatSection` / `repeatSection` in `web/model.mjs` (plus add/move/rename/delete marker) are cross-checked against the desktop in `web/test_model.mjs`. The engine ignores markers.

## 13. Status and full parity checklist (updated 2026-12-22)

The plan above was written early. Since then the desktop app gained many features. v1 means full parity (decision 6), so this section is the
authoritative list of what the web app has to do. "Engine" = already in the shared C++ `engine/` (runs in the worklet after snapshot support is added);
"Model" = needs TypeScript model / `.dawproj` support (`web/model.mjs`); "UI" = needs canvas / DOM work.

### 13.1 Done on the web side
- Spike, JUCE-free engine, worklet host + message protocol, flat song snapshot, TS model with undo and `.dawproj` load/save (steps 1-4).
- Section markers and repeat section (model only, no UI).
- **Foundation brought up to date (2026-12-22):** the model, file format, snapshot and edits now cover everything in 13.2 (see the table; all rows are done),
  cross-checked against the desktop (`node web/test_model.mjs`: load/save of `all_features.dawproj`, which now uses lanes, clip settings, muted notes,
  sections, 3/4 time, key and the new instruments, plus 17 edit sequences through the desktop `SongEdit` and the TS edits; `node web/test_snapshot.mjs`:
  desktop dump == TS snapshot bit for bit == wasm round trip). Snapshot format is **version 2** (lanes, clip settings, ARP per clip, muted notes, time signature).
- **wasm render check done:** `node web/test_wasm_render.mjs` renders 83 scenarios (every instrument, every effect, every arp pattern, multi-track, lanes with
  own sound / ARP / effects / volume line, clip settings, muted notes) natively and in wasm: worst max |diff| 5.5e-7, worst relative RMS 4.7e-8.
- **Browser timing measured** (`web/host/latency.html`, Chromium in the Claude desktop app): see 13.5.

### 13.2 Gaps in the foundation (all done on 2026-12-22, see 13.1)
| Feature added on desktop | Engine | Model / file | Snapshot |
|---|---|---|---|
| Take lanes with own settings: tone, envelope, pan, effects, ARP, mute, solo, volume line (`laneSet`, `laneAuto`) | done (slots 0..15) | TS model has lanes, lane settings missing | not in snapshot |
| Per-clip sound overrides `Clip::over` (tone/envelope, pan, ARP, effects), saved as clip `"sound"` | done (slots 16..31, `clipSlot`, `slotCfg`) | missing | missing |
| Per-lane and per-track volume lines (automation) | done | partly | check |
| ARP per clip (`arp` flag), note mute (5th note entry) | done | missing | missing |
| Per-project key (`keyLock`), time signature, per-track voice release, drum pad order | done / model done | check each | check each |
| Sections (named, collapsible, move, duplicate) besides markers | no engine part | missing | n/a |
| 14 new wood / brass / wooden-percussion instruments + 6 bass sounds (instrument enum order is part of the file format) | done (`ToneEngine`) | enum and labels missing | enum |
| `SongEdit::removeRange` (remove bar), clip stretch, combine, keep-only-take, split, paste behind copy, loop clip (`patternLength`) | n/a | port + cross-check against the desktop like the other edits | n/a |
| Effect tails cleared on stop (60 ms fade) | done | n/a | n/a |

Cross-check tests (`web/test_model.mjs`, `SnapshotDump`) must grow with every item: a fixture with lanes, clip overrides, muted notes, sections, and the new instruments.
Also done: wasm vs native render within tolerance, and a real-browser timing measurement (13.5). Still open: a measurement with a real MIDI keyboard in Chrome and Firefox.

### 13.3 Feature list for the UI (steps 5-11)
**Transport and recording**
- Play, stop (fast fade), record, loop button (sample-accurate loop, loop recording = one take lane per pass, last pass trimmed to what was played), metronome with accent, count-in, tempo, time signature, quantize on record.
- Hold Record / R: record without playing the other clips. Step recording (Steps tab). Live loop-take clips while recording.
- **S while recording:** everything played so far becomes a clip on the recording's take lane, recording continues (held keys carry over); live preview is drawn on that lane. Outside recording S = split at playhead.
- Silent-play notice ("Nothing to play: ..."), notices for no MIDI input / no track selected / selected track muted, with action buttons.
- Position line / seek in ruler, follow playhead, loop and highlighted-clips playback rules (a highlighted clip plays alone; highlighting never changes a running loop).

**Tracks and lanes**
- Up to 16 tracks, reorder by dragging headers, colour per track (or automatic per track), collapse, rename (F2), long press = solo, S / M buttons, resizable header width.
- Take lanes (add, delete, mute, solo, per-lane sound settings with "follow the track" fallback, per-lane volume line and background waves).
- Per-track and per-lane volume lines (automation) with a row editor.

**Timeline (step 5)**
- Clips: move (also between tracks and lanes), trim both edges, split, duplicate, combine, loop clip, rename, mute, copy/cut/paste (multi-clip keeps layout and lanes, paste behind copy, cross-project paste), Ctrl+A select all, marquee selection, shift multi-select, middle-click clip solo, "SND" badge for overrides.
- Clip context menu: create section, combine, edit notes, mute, ARP, override sound settings, duplicate, split, loop, transpose by octave, **stretch / shrink (x2, x1.5, x0.75, x0.5)**, copy/cut/paste, keep only this take, delete.
- Ruler: bar.beat numbers, markers, right-click menu with "Add section marker" and **"Remove bar N"** (later material moves left); grid fades when zoomed out; Alt = bar snap; zoom and scroll saved; middle-button panning; ripple option.
- Sections: create from clips, name, collapse with time squeeze, move, duplicate, delete, repeat.

**Piano roll / Notes view (step 6)**
- Note edit (draw, move, trim left/right, Ctrl stretch both ways, split, mute), velocity lane, snap, quantize, equal length, even gaps (template gap), close-gap, chord creation (fits key), arpeggiate chords, crescendo, transpose, copy/paste across tracks, other-clips / other-tracks view, multi-clip group editing (gaps shaded and locked), drum pad order, audition.
- **Alignment guide lines** (dashed) when a moved or resized note lines up with another note's start / end.
- **- bar / + bar buttons**; clip grows by whole bars on mouse release when rippled notes pass the end.
- **Beat ruler menu:** right-click a beat number: that beat is highlighted; "Remove beat" (later notes move left, clip shorter) and the four stretch / shrink items; **"Select all from the position line onward"** in the context menu.
- Steps tab: step grid with unit and zoom, **long press adds a step**, drag paints, velocity and split in the context menu, no overlapping notes.

**Sound (step 8)**
- Instrument picker with preview and categories (incl. new "Wood and brass" and "Wooden percussion"), tone / decay popup, envelope editor, arpeggiator panel (patterns, On, per track / lane / clip), effects panel (delay, reverb, chorus, distortion, compressor; order arrows; count on the FX button).
- **Clip sound side panel:** resizable right-edge panel (width saved), four sections (tone + envelope, pan, arpeggiator, effects), each with an "Override" checkbox; inherited values from lane / track shown greyed and read-only.
- Mixer tab (faders, meters, pan, master), per-track voice release.

**Live input (step 7)**
- Web MIDI (device picker menu in the status row, hotplug), MIDI learn / profiles, chord mode, key lock, sustain.
- **Virtual keyboard:** on-screen piano, 25-88 keys (setting), computer keys `awsedftgyhujkolp;`, Z / X octave; clickable "MIDI:" status text.

**Projects and settings (steps 9-10)**
- Several projects as tabs (rename by double-click, reorder, per-project undo, restore all tabs after reload or crash, backups 1 s after an edit), open / save `.dawproj`, WAV and MIDI export with a busy spinner, autosave, settings (interface size 70-160 % in 5 % steps, track height, colour per track, quantize defaults, saved zoom / scroll / panel sizes), error banners, help and shortcut sheet.
- Themes (light / dark), "Berry" palette, app icon (piano-roll glow) as PWA icon.

**Desktop only (not ported):** VST3 instruments / effects, ASIO, Launchkey pad LEDs (planned, waits for the device; Web MIDI could do it later).

### 13.4 Recommended order from here
1. ~~Foundation (13.2)~~ done.
2. Step 5 timeline + step 6 piano roll, built on the full model (these two are the biggest blocks).
3. Steps 7, 8 (input and sound panels), then 9 and 10 (export, persistence, PWA).
4. Step 11 (Pages workflow, browser matrix, performance pass).

The rough estimate in section 9 (14-20 weeks) predates the features above; add roughly 3-4 weeks for the foundation gaps and the clip / lane override UI.

### 13.5 Findings from the foundation work and the browser measurement
- **Bugs found and fixed on the way:** the engine snapshot clamped instrument indices at `crackle`, so the 20 newest instruments would have played as crackle in the
  browser (now `lastInstrument`); the TS `tidyTakes` closed empty lanes while the desktop keeps them; the TS model dropped lane numbers, clip names, mutes and
  everything else listed in 13.2 on a load/save round trip; the desktop `splitClip` lost a clip's name, mute, ARP and own sound settings (both halves now keep
  them, the title stays on the left); the golden render baseline was stale (engine features since 2026-12-13 changed the output on purpose) and is regenerated
  and now covers all instruments.
- **Engine cost in the browser:** 8 tracks (fixture with effects, arp, lanes) plus metronome: mean 212 us per 128-sample block at 48 kHz = 8 % of the 2.67 ms
  budget, worst 50-block batch 11 %. Plenty of headroom (the plan's target was below 50 %); heavy ambient songs still need a profile once the UI exists.
- **Live note timing:** the audio device here reports an output latency of about 32 ms plus a 10 ms base latency. `EngineClient.midi()` converts the event time with
  `getOutputTimestamp().contextTime`, which is the *heard* clock, while the worklet renders on `currentTime`, which is ahead of it by the output latency. Result:
  every live note is "late" for the queue and plays at the start of the next block (so the 8 ms queue latency has no effect and notes carry up to one block of
  jitter, about 2.7 ms), and **recorded notes land about one output latency (about 30-40 ms) too late** relative to the playback the player hears.
  Recommended fix for step 7: record a note at the position of the heard clock (the engine stamps late events with their negative sample offset instead of 0 for
  recording only), keep playing them at the next block; offer the measured `outputLatency` as the default recording offset with a manual override / tap test.
  Estimated key-to-speaker latency in this setup: roughly 3-6 ms (event to next block) + 32 ms device = under 40 ms, before USB MIDI and OS input.

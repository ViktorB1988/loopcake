// Loopcake web app: ties the timeline view to the song history and the engine.
import { EngineClient } from '../host/engine-client.mjs';
import * as M from '../model.mjs';
import { writeSnapshot } from '../snapshot.mjs';
import { Timeline } from './timeline.mjs';
import { Roll } from './roll.mjs';
import { Steps } from './steps.mjs';
import { Input } from './input.mjs';
import { Picker } from './picker.mjs';
import { ArpPanel } from './arp-panel.mjs';
import { TonePanel } from './tone-panel.mjs';
import { menuBar } from './menu.mjs';
import { Projects } from './projects.mjs';
import { Chords, chordKey, scaleMask, keyName } from './chords.mjs';
import { midiFile, songEndBeat } from './export.mjs';
import { initMobile } from './mobile.mjs';
import { SoundPanel } from './sound-panel.mjs';
import { copyClips, pasteCopied } from './clipboard.mjs';
import { popupMenu, popupText, closePopup } from './popup.mjs';
import { notesFromEvents, addRecordedClip, addLoopTakes, loopRange } from './record.mjs';

const $ = (id) => document.getElementById(id);
let rec = null, engine = null, ctx = null, playing = false, loadSeq = 0, lastBeats = 0, ready = false;

// The open songs (tabs), restored from the last visit. `history` is always the one of the active tab.
const STORE = 'loopcake.tabs';
const stored = () => { try { return localStorage.getItem(STORE); } catch { return null; } };
const projects = Projects.restore(stored()) ?? new Projects(M.parseProject(demoProject()), 'Demo song');
let history = projects.current.history, saveTimer = 0;
let lastSaved = null;   // what this window wrote last: an idle second window must not overwrite the other one's work
function saveNow() {
  clearTimeout(saveTimer); saveTimer = 0;
  if (timeline) { const v = timeline.view; projects.current.view = { ppb: v.ppb, viewStart: v.viewStart, scrollY: v.scrollY }; }
  try { const text = projects.serialize(); if (text !== lastSaved) { localStorage.setItem(STORE, text); lastSaved = text; } }
  catch { setStatus('Autosave failed (the browser storage is full or blocked): use File > Save.', true); }
}
function saveSoon() { clearTimeout(saveTimer); saveTimer = setTimeout(saveNow, 700); }
const app = {
  get history() { return history; }, armed: 0, solo: -1,
  position: () => (ready ? engine.beats : lastBeats),
  notice(text) { setStatus(text, true); },
  commit(song, label, keepRoll = false) { history.commit(song); if (!keepRoll) roll.close(); soundPanel.close(); afterEdit(); },
  openRoll(t, i) { closeSteps(); $('rollwrap').style.display = 'flex'; timeline.resize(); roll.resize(); roll.open(t, i, timeline.sel); },
  rollChanged() { const open = roll.isOpen; $('tabnotes').classList.toggle('on', open); $('rollwrap').style.display = open ? 'flex' : 'none'; if (open) { const tr = history.current.tracks[roll.ref.t]; $('rolltitle').textContent = roll.group ? `Notes: ${roll.group.length} clips` : `Notes: ${tr.name} / clip ${roll.ref.i + 1}`; } timeline.resize(); },
  edit(r, label) { if (r) this.commit(r.song, label); },
  seek(beat) { lastBeats = beat; if (engine) { engine.beats = beat; engine.setPosition(beat); } timeline.redraw(); steps.tick(); },
  // for the step sequencer
  isPlaying: () => playing,
  locked: () => !!rec,
  selectedClip: (t) => timeline.sel.find(([a, b]) => a === t && history.current.tracks[t]?.clips[b])?.[1] ?? -1,
  selectClip(t, i) { timeline.setSelection([[t, i]]); steps.follow(); },
  audition(t, pitch) {
    if (rec) return;
    this.arm(t);
    engine?.midi(0x90, pitch, 90); setTimeout(() => engine?.midi(0x80, pitch, 0), 170);
  },
  addTrack() { if (rec) return; const r = M.addTrack(history.current); if (r) this.commit(r.song, 'Add track'); },
  toggleArm(t) { this.armed = this.armed === t ? -1 : t; engine?.setArmed(this.armed); timeline.redraw(); steps.follow(); },
  selectionChanged() { followRoll(); steps.follow(); },
  // Before an edit that renumbers tracks, lanes or clips: what points at them by number is dropped.
  renumbering() { this.solo = -1; engine?.setSoloTrack(-1); this.soloLanes.clear(); timeline.sel = []; },
  // ---- clipboard (outlives tab changes)
  clipboard: null,
  canPaste() { return !!this.clipboard; },
  copy() { const g = copyClips(history.current, timeline.sel); if (g) { this.clipboard = g; setStatus(g.length === 1 ? 'Clip copied' : g.length + ' clips copied'); } return !!g; },
  cut() { if (rec || !this.copy()) return false; return timeline.key({ key: 'delete' }); },
  paste(at = null) {
    if (rec) return false;
    const r = pasteCopied(history.current, this.clipboard, at);
    if (r) { this.commit(r.song, 'Paste', true); timeline.setSelection(r.placed); timeline.reveal(...r.placed[0]); this.selectionChanged(); }
    return !!r;
  },
  // ---- effects and lane / clip sound
  openSound(at) { if (rec) return; arpPanel.close(); tonePanel.close(); soundPanel.open(at); },
  soundEdit(song, mergeKey) { history.commit(song, mergeKey); afterEdit(); },
  // ---- tracks and lanes
  moveTrack(from, to) {
    if (rec) return;
    const r = M.moveTrack(history.current, from, to);
    if (!r) return;
    const armed = this.armed;
    this.armed = -1; this.solo = -1; engine?.setSoloTrack(-1); this.soloLanes.clear(); timeline.sel = [];
    this.commit(r.song, 'Move track');
    this.arm(armed === from ? to : armed >= 0 ? armed + (armed > from && armed <= to ? -1 : armed >= to && armed < from ? 1 : 0) : to);
  },
  soloLanes: new Set(),   // "track:lane"
  toggleLaneSolo(t, l) { const k = t + ':' + l; if (!this.soloLanes.delete(k)) this.soloLanes.add(k); applyLaneSolo(); timeline.redraw(); },
  // A slider of a track header: one drag (same `drag` number) is one undo step.
  setParam(t, key, value, drag) {
    if (rec) return;
    const v = Math.fround(value);
    if (history.current.tracks[t][key] === v) return;
    const r = M.changeTrack(history.current, t, (tr) => { tr[key] = v; });
    if (r) { history.commit(r.song, `${key}-${t}-${drag}`); afterEdit(true); }   // (keeps the sheet with the slider open)
  },
  arm(t) { if (this.armed !== t) this.toggleArm(t); },
  toggleSolo(t) { this.solo = this.solo === t ? -1 : t; engine?.setSoloTrack(this.solo); timeline.redraw(); },
  toggleArp(t) { const r = M.setTrackArp(history.current, t, { on: !history.current.tracks[t].arp.on }); if (r && !rec) this.commit(r.song, 'Arpeggiator', true); },
  openTone(t, y) {
    if (rec) return;
    this.arm(t);
    const tr = history.current.tracks[t];
    tonePanel.open(tr, M.INSTRUMENTS[tr.instrument] === 'synth', y, (key, value, drag) => this.setParam(t, key, value, drag));
  },
  openArp(t, y) {
    if (rec) return;
    if (this.armed !== t) this.toggleArm(t);   // so that held keys are arpeggiated on this track
    arpPanel.open(history.current.tracks[t].arp, y, (changes, mergeKey) => {
      const r = M.setTrackArp(history.current, t, changes);
      if (r) { history.commit(r.song, mergeKey && mergeKey + t); afterEdit(); }
    });
  },
  pickInstrument(t, y) {
    if (rec) return;
    if (this.armed !== t) this.toggleArm(t);   // so that what is played sounds the instrument being tried
    picker.open(history.current.tracks[t].instrument, y, {
      preview: (i) => sync(M.setTrackInstrument(history.current, t, i)?.song ?? history.current),
      cancel: () => sync(),
      choose: (i) => { const r = M.setTrackInstrument(history.current, t, i); r ? this.commit(r.song, 'Instrument', true) : sync(); },
    });
  },
};
var timeline = new Timeline($('tl'), app);   // (var: saveNow may look before it exists)
const roll = new Roll($('roll'), app);
const steps = new Steps({ wrap: $('stepwrap'), canvas: $('steps'), title: $('steptitle'), hint: $('stephint'), grid: $('sgrid'),
  quantize: $('squant'), clear: $('sclear'), less: $('sless'), more: $('smore') }, app);
const input = new Input({ keyboardEl: $('kb'), statusEl: $('midistat'), onMidi: (st, a, b, ts) => { if (!ready && st === 0x90 && b > 0) soundHint(); chords.midi(st, a, b, ts); } });
// A controller key is no user gesture: a key played while the sound is still off gets a hint instead of silence.
function soundHint() {
  if (audioFailed) return;   // the error is in the status line; the next click tries again, not every note
  startAudio();   // works without a click where the site is already allowed to play sound
  if (ctx?.state !== 'running' && !navigator.userActivation?.hasBeenActive) $('soundhint').hidden = false;   // (no hint for the app's own keys)
}
// Where MIDI access was granted on an earlier visit, listen from the start (this shows no permission prompt).
navigator.permissions?.query({ name: 'midi' }).then((p) => { if (p.state === 'granted') input.startMidi(); }).catch(() => {});
let chordFallback = 0;   // the key for chords while the armed track has no notes
const chords = new Chords((st, a, b, ts) => engine?.midi(st, a, b, ts), () => scaleMask(chordKey(history.current, app.armed, chordFallback)));
const picker = new Picker($('picker'));
const soundPanel = new SoundPanel($('sound'), app);
const arpPanel = new ArpPanel($('arp'));
const tonePanel = new TonePanel($('tone'));
const QUEUE_LATENCY = 0.008;   // the engine delays live notes by this much so that they start on exact samples
window.loopcake = { get engine() { return engine; }, get ctx() { return ctx; }, app, timeline, roll, input, startRecording: () => startRecording(), stopTransport: () => stopTransport() };     // for debugging and tests

function setStatus(text, err = false) { $('status').textContent = text; $('status').className = err ? 'err' : ''; }
function buttons() { $('undo').disabled = !history.canUndo; $('redo').disabled = !history.canRedo; }
// Soloed lanes are played by handing the engine the clips that may sound.
function applyLaneSolo() {
  if (!engine) return;
  const clips = [];
  history.current.tracks.forEach((tr, t) => tr.clips.forEach((c, i) => { if (app.soloLanes.has(t + ':' + c.lane)) clips.push([t, i]); }));
  engine.setSoloClips(app.soloLanes.size && !clips.length ? [[0, -1]] : clips);   // (only empty lanes soloed: silence)
}
// A soloed track or lane that is gone has no button left to switch it off.
function pruneSolo() {
  const tracks = history.current.tracks;
  for (const k of app.soloLanes) { const [t, l] = k.split(':').map(Number); if (!tracks[t] || l >= M.laneCountOf(tracks[t])) app.soloLanes.delete(k); }
  if (app.solo >= tracks.length) { app.solo = -1; engine?.setSoloTrack(-1); }
}
async function sync(song = history.current) {      // hand the song to the engine (playback position survives)
  if (!engine) return;
  const seq = ++loadSeq, at = ready ? engine.beats : null;
  const n = await engine.loadSong(writeSnapshot(song));
  if (n < 0 && seq === loadSeq) setStatus('The engine rejected the song', true);
  else if (playing === false) engine.setPosition(at ?? lastBeats);   // (a new engine knows no position yet; the playhead may move while it loads)
  applyLaneSolo();
}
// The Loop button repeats the highlighted clips, else the whole song. A running loop keeps its clips when the highlight changes.
let loopOn = false, loopSel = [], loopSent = '';
function updateLoop() {
  if (!engine) return;
  let range = null;
  if (rec?.loop) range = rec.loop;   // fixed while recording
  else if (loopOn) {
    if (!(playing && loopSent.startsWith('true'))) loopSel = timeline.sel.map((s) => [...s]);
    range = loopRange(history.current, loopSel);
  }
  const key = range ? `true ${range[0]} ${range[1]}` : 'false';
  if (key === loopSent) return;
  loopSent = key; engine.setLoop(!!range, ...(range ?? []));
  if (range && playing && !rec && engine.beats >= range[1]) engine.setPosition(range[0]);   // the loop changed under the play bar
}
$('loop').onclick = () => { if (rec) return; loopOn = !loopOn; loopSent = ''; $('loop').classList.toggle('on', loopOn); updateLoop(); $('loop').blur(); };
function showSong() {
  if (document.activeElement !== $('bpm')) $('bpm').value = Math.round(history.current.bpm * 100) / 100;
  $('master').value = history.current.master;
  $('timesig').textContent = `${history.current.timeSigNum}/${history.current.timeSigDen}`;
}
function afterEdit(keepPopup = false) { if (!keepPopup) closePopup(); pruneSolo(); timeline.setSong(history.current); if (roll.isOpen) roll.sync(); steps.follow(); soundPanel.refresh(); buttons(); showSong(); updateLoop(); sync(); saveSoon(); }
// ---- project tabs
function showTab(label) {
  history = projects.current.history;
  const v = projects.current.view;
  roll.close(); closeSteps(); soundPanel.close(); app.solo = -1; engine?.setSoloTrack(-1);
  timeline.sel = []; app.soloLanes.clear(); app.armed = Math.max(0, Math.min(app.armed, history.current.tracks.length - 1)); engine?.setArmed(app.armed);
  Object.assign(timeline.view, { ppb: v?.ppb ?? 40, viewStart: v?.viewStart ?? 0, scrollY: v?.scrollY ?? 0 });
  lastBeats = 0; if (engine) { engine.beats = 0; engine.setPosition(0); }
  renderTabs(); afterEdit(); if (label) setStatus(label);
}
// Every change of tab goes through here: the view of the tab being left is kept and recording blocks the change.
function switchTab(change, label) {
  if (rec) return setStatus('Stop the recording first.', true);
  stopTransport(); saveNow();
  if (change() !== false) showTab(label);
}
const openSong = (song, name, label) => switchTab(() => { projects.add(song, name); }, label);
let closing = null, dragTab = -1;
function renderTabs() {
  const strip = $('songtabs'); strip.textContent = '';
  projects.tabs.forEach((tab, i) => {
    const el = document.createElement('span'); el.className = 'tab' + (i === projects.active ? ' on' : ''); el.draggable = true;
    const name = document.createElement('span'); name.textContent = tab.name; name.className = 'name';
    const x = document.createElement('button'); x.type = 'button';
    x.textContent = closing === tab ? 'Close?' : '\u00d7'; x.title = closing === tab ? 'Click again to close: the song is removed from this browser' : 'Close';
    x.onclick = (e) => {
      e.stopPropagation();
      if (e.detail > 1) return;
      if (closing !== tab) { closing = tab; renderTabs(); setTimeout(() => { if (closing === tab) { closing = null; renderTabs(); } }, 4000); return; }
      closing = null; switchTab(() => projects.close(i), 'Project closed');
    };
    el.onclick = () => { if (i !== projects.active) switchTab(() => projects.select(i)); };
    el.ondblclick = (e) => popupText(e.clientX, e.clientY, 'Project name', tab.name, (n) => { if (projects.rename(i, n)) { renderTabs(); saveSoon(); } });
    el.ondragstart = () => { dragTab = i; };
    el.ondragover = (e) => e.preventDefault();
    el.ondrop = (e) => { e.preventDefault(); if (projects.move(dragTab, i)) { renderTabs(); saveSoon(); } };
    el.append(name, x); strip.append(el);
  });
  const add = document.createElement('button'); add.type = 'button'; add.className = 'add'; add.textContent = '+'; add.title = 'New song';
  add.onclick = () => openSong(M.newSong(), 'Untitled', 'New song');
  strip.append(add);
}

// ---- transport
// Browsers only allow sound after a click or key press, so the engine starts on the first one. The promise is true once it is ready.
let starting = null, queued = null, audioFailed = false;
function startAudio() {
  return starting ??= boot().then((ok) => { ready = ok; audioFailed = !ok; $('soundhint').hidden = true; if (!ok) starting = null; return ok; });
}
// Play / record pressed before the engine is ready: only the last press counts, so that an impatient second one does not stop it again.
function whenReady(action) {
  queued = action;
  startAudio().then((ok) => { const a = queued; queued = null; if (ok) a?.(); });
}
async function boot() {
  try {
    ctx = new AudioContext({ latencyHint: 'interactive' }); await ctx.resume();
    engine = await EngineClient.create(ctx, { wasmUrl: '../host/engine.wasm', workletUrl: '../host/worklet.js' });
  } catch (e) { ctx?.close(); ctx = engine = null; setStatus('Audio engine: ' + e.message, true); return false; }
  engine.onError = (e) => setStatus(e.message, true);
  engine.setMidiLatency(QUEUE_LATENCY);
  engine.onRecorded = (ev) => { if (rec) rec.events.push(...ev); };
  engine.onStatus = () => { updateLoop(); if (playing) timeline.follow(engine.beats); timeline.redraw(); roll.redraw(); steps.tick(); showPos(); };
  engine.setArmed(app.armed); engine.setSoloTrack(app.solo);   // (chosen before the engine was started)
  engine.setMetronome($('metro').classList.contains('on'));
  input.startMidi();
  updateLoop();
  await sync(); setStatus('Audio engine running.');
  return true;
}
// The events a browser accepts as a user gesture (Escape and the start of a touch do not count).
const firstGesture = (e) => {
  if (e.key === 'Escape' || (e.type === 'pointerdown' && e.pointerType !== 'mouse')) return;
  startAudio(); $('soundhint').hidden = true;   // (the sound is on its way)
  if (ctx?.state === 'suspended') ctx.resume();   // if the browser did not count an earlier event, the first resume() is still waiting
};
for (const type of ['pointerdown', 'pointerup', 'keydown']) window.addEventListener(type, firstGesture, true);
function showPos() {
  const b = app.position(), bb = history.current.timeSigNum * 4 / history.current.timeSigDen;
  $('pos').textContent = `${Math.floor(b / bb) + 1}.${Math.floor(b % bb) + 1}`;
}
function stopTransport() {
  if (!engine || !playing) return;
  playing = false; engine.stop(); steps.tick();
  $('play').textContent = '\u25b6'; $('play').classList.remove('on'); $('rec').classList.remove('on');
  if (rec) finishRecording();
}
function togglePlay() {
  if (!ready) return whenReady(togglePlay);
  if (playing) return stopTransport();
  updateLoop(); playing = true; engine.setPlaying(true); $('play').textContent = '\u25a0'; $('play').classList.add('on');
}
function startRecording() {
  if (!ready) return whenReady(startRecording);
  if (playing) return;
  if (app.armed < 0) return setStatus('Arm a track first (click its header).', true);
  let startBeat = Math.max(0, Math.floor(app.position() * 4) / 4);
  const loop = loopOn ? loopRange(history.current, timeline.sel) : null;
  if (loop && (startBeat < loop[0] - 1e-9 || startBeat >= loop[1] - 1e-9)) startBeat = loop[0];   // recording starts inside the loop
  rec = { track: app.armed, startBeat, events: [], bpm: history.current.bpm, inputs: input.count, loop };
  roll.close(); updateLoop();
  engine.startRecording(startBeat, loop ? 0 : 3);   // no count-in when recording over a loop
  playing = true; $('play').textContent = '\u25a0'; $('play').classList.add('on'); $('rec').classList.add('on');
  setStatus('Recording on track ' + (rec.track + 1) + (loop ? ' over the loop: every pass becomes its own take.' : ' after a 3-beat count-in. Stop to keep the take.'));
}
function finishRecording() {
  const r = rec, endBeat = r.loop ? engine.beats : Math.max(r.startBeat, engine.beats);
  r.loopEnd = endBeat;
  setTimeout(() => {            // the engine hands over the last block's events a moment after stopping
    if (rec === r) rec = null;
    const latency = Number.isFinite(engine.outputLatency) ? engine.outputLatency : (ctx.outputLatency > 0 ? ctx.outputLatency : ctx.baseLatency || 0);   // (a stale cached engine-client has no outputLatency)
    const offset = latency + QUEUE_LATENCY + (+$('roff').value || 0) / 1000;
    // With a loop the events count on over all passes, so does the end.
    const length = r.loop ? r.loop[1] - r.loop[0] : 0, passes = r.loop ? engine.loopPasses : 0, end = endBeat + passes * length;
    const notes = notesFromEvents(r.events, { bpm: r.bpm, sampleRate: ctx.sampleRate, offsetSeconds: offset, startBeat: r.startBeat, endBeat: end });
    const res = r.loop
      ? addLoopTakes(history.current, r.track, notes, { lo: r.loop[0], length, passes, endBeat: r.loopEnd, quantize: +$('rq').value })
      : addRecordedClip(history.current, r.track, notes, { startBeat: r.startBeat, endBeat, quantize: +$('rq').value });
    if (!res) {
      const seen = input.count - r.inputs;
      return setStatus(seen === 0 ? 'Nothing was played: no key or MIDI note reached the app. ' + input.midiText + '. Press Keys to use the computer keyboard.'
        : `Nothing was kept: ${seen} notes were played but the engine recorded ${r.events.length / 4} events (is track ${r.track + 1} armed? is the song loaded?).`, true);
    }
    app.commit(res.song, 'Record');
    timeline.setSelection([[res.track, res.clip]]); timeline.reveal(res.track, res.clip); steps.follow();
    setStatus(`Recorded ${notes.length} notes${res.takes > 1 ? ` in ${res.takes} takes` : ''} (compensated ${(offset * 1000).toFixed(0)} ms of latency).`);
  }, 200);
}
$('rec').onclick = () => (playing ? stopTransport() : startRecording());
$('metro').onclick = () => { $('metro').classList.toggle('on'); engine?.setMetronome($('metro').classList.contains('on')); };
$('keys').onclick = () => { input.keysOn = !input.keysOn; $('keys').classList.toggle('on', input.keysOn); if (!input.keysOn) input.releaseAll(); showOctave(); };
function showOctave() { $('octave').textContent = input.keysOn ? 'A W S E D F ... Z/X octave ' + input.octave : 'off'; }
setInterval(showOctave, 500);
$('play').onclick = togglePlay;
$('rewind').onclick = () => app.seek(0);
// The step sequencer keeps showing its clip over undo / redo (as in the desktop app): the highlight stays where the clip still exists.
const keptSelection = () => (steps.isOpen || document.body.classList.contains('phone') ? timeline.sel.filter(([t, i]) => history.current.tracks[t]?.clips[i]) : []);
// Over undo / redo the sound panel stays only while its number still means the same track (a clip's number may not).
function travel(step) {
  arpPanel.close(); tonePanel.close();
  const before = history.current;
  if (!history[step]()) return;
  const at = soundPanel.at, was = at && before.tracks[at.t], now = at && history.current.tracks[at.t];
  if (at && (at.clip !== undefined || before.tracks.length !== history.current.tracks.length || was?.name !== now?.name || was?.instrument !== now?.instrument)) soundPanel.close();
  timeline.sel = keptSelection(); afterEdit();
}
$('undo').onclick = () => travel('undo');
$('redo').onclick = () => travel('redo');
$('zin').onclick = () => { timeline.view.zoomAt(1.4, timeline.view.headerW + 200); timeline.redraw(); };
$('zout').onclick = () => { timeline.view.zoomAt(1 / 1.4, timeline.view.headerW + 200); timeline.redraw(); };
$('demo').onclick = () => openSong(M.parseProject(demoProject()), 'Demo song', 'Demo song');
$('file').onchange = async (e) => {
  const f = e.target.files[0]; e.target.value = ''; if (!f) return;
  const song = M.loadProject(await f.text());
  song ? openSong(song, f.name.replace(/\.(dawproj|json)$/i, ''), 'Opened ' + f.name) : setStatus(f.name + ' is not a Loopcake project', true);
};
$('save').onclick = () => {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob([M.serializeProject(history.current)], { type: 'application/json' }));
  a.download = (projects.current.name.replace(/[\\/:*?"<>|]+/g, '_') || 'song') + '.dawproj'; a.click(); URL.revokeObjectURL(a.href); history.markSaved();
};
// ---- export
function download(data, ext, type) {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob([data], { type }));
  a.download = (projects.current.name.replace(/[\\/:*?"<>|]+/g, '_') || 'song') + ext; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 10000);
}
let exporting = null;
function exportSong(kind) {
  if (rec) return setStatus('Stop the recording first.', true);
  const song = history.current, name = projects.current.name;
  if (songEndBeat(song) <= 0) return setStatus('There is nothing to export yet. Record or draw some notes first.', true);
  if (kind === 'mid') { download(midiFile(song), '.mid', 'audio/midi'); return setStatus('Exported ' + name + '.mid'); }
  if (exporting) return setStatus('An export is already running.', true);
  setStatus('Exporting WAV...');
  const worker = exporting = new Worker(new URL('./export-worker.mjs', import.meta.url), { type: 'module' });
  const done = (text, err) => { worker.terminate(); exporting = null; setStatus(text, err); };
  worker.onmessage = ({ data }) => {
    if (data.progress !== undefined) return setStatus(`Exporting WAV... ${Math.round(data.progress * 100)}%`);
    if (data.error) return done('WAV export failed: ' + data.error, true);
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob([data.wav], { type: 'audio/wav' }));
    a.download = (name.replace(/[\\/:*?"<>|]+/g, '_') || 'song') + '.wav'; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 10000);
    done('Exported ' + name + '.wav');
  };
  worker.onerror = (e) => done('WAV export failed: ' + (e.message || 'the worker did not start'), true);
  worker.postMessage({ snapshot: writeSnapshot(song), song, wasmUrl: new URL('../host/engine.wasm', location.href).href });
}
window.addEventListener('keydown', (e) => {
  if (e.target instanceof HTMLInputElement) return;
  const ctrl = e.ctrlKey || e.metaKey, k = e.key.toLowerCase();
  if (ctrl && k === 'z') { e.preventDefault(); (e.shiftKey ? $('redo') : $('undo')).click(); }
  else if (ctrl && k === 'y') { e.preventDefault(); $('redo').click(); }
  else if (ctrl && k === 's') { e.preventDefault(); $('save').click(); }
  else if (ctrl && ['c', 'x', 'v', 'a', 'd'].includes(k)) {   // in the Notes view they work on notes; without any, on clips as usual
    if (document.activeElement === $('roll') ? roll.key(e) || ('cxv'.includes(k) && timeline.key(e)) : timeline.key(e)) e.preventDefault();
  }
  else if (k === ' ') { e.preventDefault(); togglePlay(); }
  else if (!ctrl && !input.keysOn && !e.repeat && k === 'g' && document.activeElement !== $('roll')) toggleSteps();
  else if (!ctrl && !input.keysOn && !e.repeat && k === 'e' && app.armed >= 0) app.openSound({ t: app.armed });
  else if (soundPanel.isOpen && k === 'escape') soundPanel.close();
  else if (steps.isOpen && k === 'escape') steps.menu ? steps.closeMenu() : closeSteps();
  else if (steps.isOpen && steps.key(e)) e.preventDefault();
  else if (!ctrl && !input.keysOn && !e.repeat && k === 'r') $('rec').click();
  else if (!ctrl && !input.keysOn && !e.repeat && k === 'h') toggleChords();
  else if (!ctrl && !input.keysOn && !e.repeat && k === 't') app.addTrack();
  else if (!ctrl && !input.keysOn && k === 'i' && app.armed >= 0) { e.preventDefault(); app.pickInstrument(app.armed, below()); }
  else if (k === 'enter' && !roll.isOpen && document.activeElement === $('tl') && timeline.sel.length) { e.preventDefault(); toggleNotes(); }
  else if (document.activeElement === $('roll') ? roll.key(e) : timeline.key(e)) e.preventDefault();
});
$('snap').onchange = (e) => { roll.view.snapIndex = +e.target.value; e.target.blur(); roll.redraw(); };
$('rq').onchange = (e) => e.target.blur();   // or the computer keys would not play while it has the focus
$('rquant').onclick = () => roll.key({ key: 'q' });
$('requal').onclick = () => roll.tools.startPick('length');
$('rgaps').onclick = () => roll.tools.startPick('gap');
$('rripple').onclick = () => roll.tools.toggleRipple();
$('rothers').onclick = () => { roll.others = (roll.others + 1) % 3; roll.showState(); roll.redraw(); };
$('rless').onclick = () => roll.tools.changeBars(-1);
$('rmore').onclick = () => roll.tools.changeBars(1);
$('rmenu').onclick = (e) => roll.tools.menu(e.clientX, e.clientY);
$('rclose').onclick = () => roll.close();
// ---- tempo, master, bottom tabs, menus, the "no MIDI" banner
let bannerClosed = false;
setInterval(() => { $('banner').hidden = bannerClosed || !engine || input.keysOn || !/no device|not supported|not granted|denied/i.test(input.midiText); }, 500);
$('nobanner').onclick = () => { bannerClosed = true; $('banner').hidden = true; timeline.resize(); };
$('usekeys').onclick = () => { if (!input.keysOn) $('keys').click(); if ($('kbwrap').style.display !== 'flex') toggleKeyboard(); $('usekeys').blur(); };
function changeSong(key, value, mergeKey) {
  if (rec || !Number.isFinite(value) || history.current[key] === value) return showSong();
  const r = M.changeSong(history.current, (s) => { s[key] = value; });
  if (r) { history.commit(r.song, mergeKey); afterEdit(key === 'master'); }
}
$('bpm').onchange = (e) => { const v = +e.target.value; e.target.blur(); changeSong('bpm', v ? Math.min(240, Math.max(40, v)) : NaN, null); showSong(); };
let masterDrag = 0;
$('master').oninput = (e) => { const v = Math.fround(+e.target.value); engine?.setMaster(v); changeSong('master', v, 'master-' + masterDrag); };
$('master').onchange = (e) => { ++masterDrag; e.target.blur(); };

// ---- MIDI devices and chord mode
function toggleChords() {
  chords.on = !chords.on;
  $('chordflag').hidden = !chords.on;
  setStatus(chords.on ? 'Chord mode on: one key plays a chord in ' + keyName(chordKey(history.current, app.armed, chordFallback)) + '.' : 'Chord mode off.');
}
function chordKeyMenu(x, y) {
  popupMenu(x, y, ['Chord key for empty tracks', ...Array.from({ length: 24 }, (_, k) => [keyName(k), () => { chordFallback = k; }, { checked: k === chordFallback }])]);
}
function midiMenu(x, y) {
  popupMenu(x, y, [
    ...(input.devices.length ? input.devices.map((name) => [name, () => { engine?.panic(); input.toggleDevice(name); }, { checked: !input.off.has(name) }])
      : [['No MIDI controller connected', () => {}, { enabled: false }]]),
    null,
    ['Computer keys as piano', () => $('keys').click(), { checked: input.keysOn }],
    ['Chord mode', toggleChords, { checked: chords.on, shortcut: 'H' }],
    ['Chord key for empty tracks...', () => setTimeout(() => chordKeyMenu(x, y))],
  ]);
}
$('midistat').onclick = (e) => midiMenu(e.clientX, e.clientY);
$('chordflag').onclick = toggleChords;
function toggleKeyboard() {
  const show = $('kbwrap').style.display !== 'flex';
  $('kbwrap').style.display = show ? 'flex' : 'none'; $('tabkb').classList.toggle('on', show); timeline.resize();
}
function closeSteps() { if (!steps.isOpen) return; steps.close(); $('tabsteps').classList.remove('on'); timeline.resize(); }
function toggleSteps() {
  if (steps.isOpen) return closeSteps();
  roll.close();
  if (!rec && timeline.sel.length && history.current.tracks[timeline.sel[0][0]]) app.arm(timeline.sel[0][0]);   // opened for the highlighted clip
  steps.open(); $('tabsteps').classList.add('on'); timeline.resize();
}
// An open Notes view shows what is highlighted in the timeline: one clip, or several edited together.
function followRoll() {
  if (!roll.isOpen) return;
  const sel = timeline.sel.filter(([t, i]) => history.current.tracks[t]?.clips[i]);
  if (!sel.length) return;
  const main = sel.find(([t, i]) => t === roll.ref.t && i === roll.ref.i) ?? sel[sel.length - 1];
  const shown = roll.group ?? [[roll.ref.t, roll.ref.i]];
  if (shown.map(String).sort().join(';') !== sel.map(String).sort().join(';')) roll.open(...main, sel, false);
}
function toggleNotes() {
  if (roll.isOpen) return roll.close();
  const sel = timeline.sel[0];
  if (sel && history.current.tracks[sel[0]]?.clips[sel[1]]) app.openRoll(...sel); else setStatus('Select a clip first, then open Notes (or double-click the clip).');
}
$('tabkb').onclick = toggleKeyboard;
$('tabnotes').onclick = toggleNotes;
$('tabsteps').onclick = toggleSteps;
$('sclose').onclick = closeSteps;

const armed = () => app.armed >= 0;
const press = (id) => () => $(id).click();
const below = () => $('tl').getBoundingClientRect().top + 40;
menuBar($('menubar'), [
  ['File', [['New song', '', () => openSong(M.newSong(), 'Untitled', 'New song')], ['Open...', '', press('file')], ['Save', '', press('save')], ['Export MIDI...', '', () => exportSong('mid')], ['Export WAV...', '', () => exportSong('wav')], null, ['Demo song', '', press('demo')]]],
  ['Edit', [['Undo', 'Ctrl+Z', press('undo'), () => history.canUndo], ['Redo', 'Ctrl+Y', press('redo'), () => history.canRedo], null,
    ['Cut', 'Ctrl+X', () => app.cut()], ['Copy', 'Ctrl+C', () => app.copy()], ['Paste', 'Ctrl+V', () => app.paste(), () => app.canPaste()]]],
  ['Track', [['Add track', '', () => app.addTrack()], ['Change instrument...', '', () => app.pickInstrument(app.armed, below()), armed],
    ['Arpeggiator...', '', () => app.openArp(app.armed, below()), armed],
    ['Effects...', 'E', () => app.openSound({ t: app.armed }), armed], ['Chord mode', 'H', toggleChords]]],
  ['Transport', [['Play / stop', 'Space', togglePlay], ['Record', '', press('rec')], ['Back to the start', '', press('rewind')],
    ['Metronome', '', press('metro')], null, ['Play with computer keys', '', press('keys')]]],
  ['View', [['Zoom in', '', press('zin')], ['Zoom out', '', press('zout')], null, ['Notes', '', toggleNotes], ['Step sequencer', 'G', toggleSteps], ['Keyboard', '', toggleKeyboard]]],
]);
timeline.resize(); buttons(); showPos(); showSong(); renderTabs();
const mobile = initMobile({
  app, timeline, roll, steps, input, chords, exportSong, midiMenu, toggleChords, toggleSteps, closeSteps,
  status: (text) => setStatus(text),
  scaleMask: () => scaleMask(chordKey(history.current, app.armed, chordFallback)),
  closePanels: () => { soundPanel.close(); arpPanel.close(); tonePanel.close(); },
  songs: {
    names: () => projects.tabs.map((tab) => tab.name), active: () => projects.active,
    select: (i) => { if (i !== projects.active) switchTab(() => projects.select(i)); },
    add: () => openSong(M.newSong(), 'Untitled', 'New song'),
    rename: (i, n) => { if (projects.rename(i, n)) { renderTabs(); saveSoon(); } },
    close: (i) => switchTab(() => projects.close(i), 'Project closed'),
  },
});
app.drawn = () => mobile.sync();
{ const v = projects.current.view; if (v) { Object.assign(timeline.view, v); timeline.redraw(); } }
{ const v = timeline.view; projects.current.view = { ppb: v.ppb, viewStart: v.viewStart, scrollY: v.scrollY }; lastSaved = projects.serialize(); }
window.addEventListener('pagehide', saveNow);
document.addEventListener('visibilitychange', () => { if (document.visibilityState === 'hidden') saveNow(); });

function demoProject() {
  const clips = (n, fn) => Array.from({ length: n }, (_, bar) => ({ start: bar * 4, length: 4, notes: fn(bar, bar % 2 ? 53 : 57) }));
  const hat = [0.5, 1.5, 2.5, 3.5].map((s) => [s, 0.25, 42, 0.5]);
  return { version: 2, bpm: 110, master: 0.9, tracks: [
    { name: 'Chords', instrument: 'synth', volume: 0.7, colour: 0, clips: clips(8, (b, r) => [[0, 3.5, r, 0.7], [0, 3.5, r + 3, 0.7], [0, 3.5, r + 7, 0.7]]) },
    { name: 'Drums', instrument: 'drums', volume: 0.8, colour: 2, clips: clips(8, () => [[0, 0.25, 36, 1], [1, 0.25, 38, 0.9], [2, 0.25, 36, 1], [3, 0.25, 38, 0.9], ...hat]) },
    { name: 'Bass', instrument: 'bass', volume: 0.8, colour: 5, clips: clips(8, (b, r) => [[0, 1, r - 24, 0.9], [2, 1, r - 24, 0.9], [3, 0.5, r - 17, 0.8]]) },
    { name: 'Keys', instrument: 'piano', volume: 0.6, colour: 7, clips: clips(4, (b, r) => [[0.5, 0.5, r + 12, 0.6], [1.5, 0.5, r + 15, 0.6], [2.5, 1, r + 19, 0.6]]).map((c) => ({ ...c, start: c.start + 8 })) },
    { name: 'Empty', instrument: 'synth', colour: 3, clips: [] },
  ] };
}

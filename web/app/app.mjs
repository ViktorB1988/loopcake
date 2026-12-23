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
import { notesFromEvents, addRecordedClip } from './record.mjs';

const $ = (id) => document.getElementById(id);
let rec = null, engine = null, ctx = null, playing = false, loadSeq = 0, lastBeats = 0, ready = false;

const history = new M.History(M.parseProject(demoProject()));
const app = {
  history, armed: 0, solo: -1,
  position: () => (ready ? engine.beats : lastBeats),
  commit(song, label, keepRoll = false) { history.commit(song); if (!keepRoll) roll.close(); afterEdit(); },
  openRoll(t, i) { closeSteps(); $('rollwrap').style.display = 'flex'; timeline.resize(); roll.resize(); roll.open(t, i); },
  rollChanged() { const open = roll.isOpen; $('tabnotes').classList.toggle('on', open); $('rollwrap').style.display = open ? 'flex' : 'none'; if (open) { const tr = history.current.tracks[roll.ref.t]; $('rolltitle').textContent = `Notes: ${tr.name} / clip ${roll.ref.i + 1}`; } timeline.resize(); },
  edit(r, label) { if (r) this.commit(r.song, label); },
  seek(beat) { lastBeats = beat; engine?.setPosition(beat); timeline.redraw(); steps.tick(); },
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
  selectionChanged() { steps.follow(); },
  // A slider of a track header: one drag (same `drag` number) is one undo step.
  setParam(t, key, value, drag) {
    if (rec) return;
    const v = Math.fround(value);
    if (history.current.tracks[t][key] === v) return;
    const r = M.changeTrack(history.current, t, (tr) => { tr[key] = v; });
    if (r) { history.commit(r.song, `${key}-${t}-${drag}`); afterEdit(); }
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
const timeline = new Timeline($('tl'), app);
const roll = new Roll($('roll'), app);
const steps = new Steps({ wrap: $('stepwrap'), canvas: $('steps'), title: $('steptitle'), hint: $('stephint'), grid: $('sgrid'),
  quantize: $('squant'), clear: $('sclear'), less: $('sless'), more: $('smore') }, app);
const input = new Input({ keyboardEl: $('kb'), statusEl: $('midistat'), onMidi: (st, a, b, ts) => engine?.midi(st, a, b, ts) });
const picker = new Picker($('picker'));
const arpPanel = new ArpPanel($('arp'));
const tonePanel = new TonePanel($('tone'));
const QUEUE_LATENCY = 0.008;   // the engine delays live notes by this much so that they start on exact samples
window.loopcake = { get engine() { return engine; }, get ctx() { return ctx; }, app, timeline, roll, input, startRecording: () => startRecording(), stopTransport: () => stopTransport() };     // for debugging and tests

function setStatus(text, err = false) { $('status').textContent = text; $('status').className = err ? 'err' : ''; }
function buttons() { $('undo').disabled = !history.canUndo; $('redo').disabled = !history.canRedo; }
async function sync(song = history.current) {      // hand the song to the engine (playback position survives)
  if (!engine) return;
  const seq = ++loadSeq, at = ready ? engine.beats : null;
  const n = await engine.loadSong(writeSnapshot(song));
  if (n < 0 && seq === loadSeq) setStatus('The engine rejected the song', true);
  else if (playing === false) engine.setPosition(at ?? lastBeats);   // (a new engine knows no position yet; the playhead may move while it loads)
}
function showSong() {
  if (document.activeElement !== $('bpm')) $('bpm').value = Math.round(history.current.bpm * 100) / 100;
  $('master').value = history.current.master;
  $('timesig').textContent = `${history.current.timeSigNum}/${history.current.timeSigDen}`;
}
function afterEdit() { timeline.setSong(history.current); if (roll.isOpen) roll.sync(); steps.follow(); buttons(); showSong(); sync(); }
function replaceSong(song, label, name = label) {
  roll.close(); closeSteps(); app.solo = -1; engine?.setSoloTrack(-1); $('songname').textContent = name;
  history.reset(song); timeline.sel = []; app.armed = Math.min(app.armed, song.tracks.length - 1);
  timeline.view.viewStart = 0; timeline.view.scrollY = 0; lastBeats = 0;
  afterEdit(); setStatus(label);
}

// ---- transport
// Browsers only allow sound after a click or key press, so the engine starts on the first one. The promise is true once it is ready.
let starting = null, queued = null;
function startAudio() {
  return starting ??= boot().then((ok) => { ready = ok; if (!ok) starting = null; return ok; });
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
  engine.onStatus = () => { if (playing) timeline.follow(engine.beats); timeline.redraw(); roll.redraw(); steps.tick(); showPos(); };
  engine.setArmed(app.armed); engine.setSoloTrack(app.solo);   // (chosen before the engine was started)
  engine.setMetronome($('metro').classList.contains('on'));
  input.startMidi();
  await sync(); setStatus('Audio engine running.');
  return true;
}
// The events a browser accepts as a user gesture (Escape and the start of a touch do not count).
const firstGesture = (e) => {
  if (e.key === 'Escape' || (e.type === 'pointerdown' && e.pointerType !== 'mouse')) return;
  startAudio();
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
  playing = true; engine.setPlaying(true); $('play').textContent = '\u25a0'; $('play').classList.add('on');
}
function startRecording() {
  if (!ready) return whenReady(startRecording);
  if (playing) return;
  if (app.armed < 0) return setStatus('Arm a track first (click its header).', true);
  const startBeat = Math.max(0, Math.floor(app.position() * 4) / 4);
  rec = { track: app.armed, startBeat, events: [], bpm: history.current.bpm, inputs: input.count };
  roll.close();
  engine.startRecording(startBeat, 3);
  playing = true; $('play').textContent = '\u25a0'; $('play').classList.add('on'); $('rec').classList.add('on');
  setStatus('Recording on track ' + (rec.track + 1) + ' after a 3-beat count-in. Stop to keep the take.');
}
function finishRecording() {
  const r = rec, endBeat = Math.max(r.startBeat, engine.beats);
  setTimeout(() => {            // the engine hands over the last block's events a moment after stopping
    if (rec === r) rec = null;
    const latency = Number.isFinite(engine.outputLatency) ? engine.outputLatency : (ctx.outputLatency > 0 ? ctx.outputLatency : ctx.baseLatency || 0);   // (a stale cached engine-client has no outputLatency)
    const offset = latency + QUEUE_LATENCY + (+$('roff').value || 0) / 1000;
    const notes = notesFromEvents(r.events, { bpm: r.bpm, sampleRate: ctx.sampleRate, offsetSeconds: offset, startBeat: r.startBeat, endBeat });
    const res = addRecordedClip(history.current, r.track, notes, { startBeat: r.startBeat, endBeat, quantize: +$('rq').value });
    if (!res) {
      const seen = input.count - r.inputs;
      return setStatus(seen === 0 ? 'Nothing was played: no key or MIDI note reached the app. ' + input.midiText + '. Press Keys to use the computer keyboard.'
        : `Nothing was kept: ${seen} notes were played but the engine recorded ${r.events.length / 4} events (is track ${r.track + 1} armed? is the song loaded?).`, true);
    }
    app.commit(res.song, 'Record');
    timeline.setSelection([[res.track, res.clip]]); timeline.reveal(res.track, res.clip); steps.follow();
    setStatus(`Recorded ${notes.length} notes (compensated ${(offset * 1000).toFixed(0)} ms of latency).`);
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
const keptSelection = () => (steps.isOpen ? timeline.sel.filter(([t, i]) => history.current.tracks[t]?.clips[i]) : []);
$('undo').onclick = () => { arpPanel.close(); tonePanel.close(); if (history.undo()) { timeline.sel = keptSelection(); afterEdit(); } };
$('redo').onclick = () => { arpPanel.close(); tonePanel.close(); if (history.redo()) { timeline.sel = keptSelection(); afterEdit(); } };
$('zin').onclick = () => { timeline.view.zoomAt(1.4, timeline.view.headerW + 200); timeline.redraw(); };
$('zout').onclick = () => { timeline.view.zoomAt(1 / 1.4, timeline.view.headerW + 200); timeline.redraw(); };
$('demo').onclick = () => replaceSong(M.parseProject(demoProject()), 'Demo song');
$('file').onchange = async (e) => {
  const f = e.target.files[0]; e.target.value = ''; if (!f) return;
  const song = M.loadProject(await f.text());
  song ? replaceSong(song, 'Opened ' + f.name, f.name.replace(/\.(dawproj|json)$/i, '')) : setStatus(f.name + ' is not a Loopcake project', true);
};
$('save').onclick = () => {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob([M.serializeProject(history.current)], { type: 'application/json' }));
  a.download = 'song.dawproj'; a.click(); URL.revokeObjectURL(a.href); history.markSaved();
};
window.addEventListener('keydown', (e) => {
  if (e.target instanceof HTMLInputElement) return;
  const ctrl = e.ctrlKey || e.metaKey, k = e.key.toLowerCase();
  if (ctrl && k === 'z') { e.preventDefault(); (e.shiftKey ? $('redo') : $('undo')).click(); }
  else if (ctrl && k === 'y') { e.preventDefault(); $('redo').click(); }
  else if (ctrl && k === 's') { e.preventDefault(); $('save').click(); }
  else if (k === ' ') { e.preventDefault(); togglePlay(); }
  else if (!ctrl && !input.keysOn && !e.repeat && k === 'g') toggleSteps();
  else if (steps.isOpen && k === 'escape') steps.menu ? steps.closeMenu() : closeSteps();
  else if (steps.isOpen && steps.key(e)) e.preventDefault();
  else if (!ctrl && !input.keysOn && !e.repeat && k === 'r') $('rec').click();
  else if (!ctrl && !input.keysOn && !e.repeat && k === 't') app.addTrack();
  else if (!ctrl && !input.keysOn && k === 'i' && app.armed >= 0) { e.preventDefault(); app.pickInstrument(app.armed, below()); }
  else if (k === 'enter' && !roll.isOpen && document.activeElement === $('tl') && timeline.sel.length) { e.preventDefault(); toggleNotes(); }
  else if (document.activeElement === $('roll') ? roll.key(e) : timeline.key(e)) e.preventDefault();
});
$('snap').onchange = (e) => { roll.view.snapIndex = +e.target.value; e.target.blur(); roll.redraw(); };
$('rq').onchange = (e) => e.target.blur();   // or the computer keys would not play while it has the focus
$('rquant').onclick = () => roll.key({ key: 'q' });
$('rclose').onclick = () => roll.close();
// ---- tempo, master, bottom tabs, menus, the "no MIDI" banner
let bannerClosed = false;
setInterval(() => { $('banner').hidden = bannerClosed || !engine || input.keysOn || !/no device|not supported|not granted|denied/i.test(input.midiText); }, 500);
$('nobanner').onclick = () => { bannerClosed = true; $('banner').hidden = true; timeline.resize(); };
$('usekeys').onclick = () => { if (!input.keysOn) $('keys').click(); if ($('kbwrap').style.display !== 'flex') toggleKeyboard(); $('usekeys').blur(); };
function changeSong(key, value, mergeKey) {
  if (rec || !Number.isFinite(value) || history.current[key] === value) return showSong();
  const r = M.changeSong(history.current, (s) => { s[key] = value; });
  if (r) { history.commit(r.song, mergeKey); afterEdit(); }
}
$('bpm').onchange = (e) => { const v = +e.target.value; e.target.blur(); changeSong('bpm', v ? Math.min(240, Math.max(40, v)) : NaN, null); showSong(); };
let masterDrag = 0;
$('master').oninput = (e) => { const v = Math.fround(+e.target.value); engine?.setMaster(v); changeSong('master', v, 'master-' + masterDrag); };
$('master').onchange = (e) => { ++masterDrag; e.target.blur(); };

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
  ['File', [['Open...', '', press('file')], ['Save', '', press('save')], null, ['Demo song', '', press('demo')]]],
  ['Edit', [['Undo', 'Ctrl+Z', press('undo'), () => history.canUndo], ['Redo', 'Ctrl+Y', press('redo'), () => history.canRedo]]],
  ['Track', [['Add track', '', () => app.addTrack()], ['Change instrument...', '', () => app.pickInstrument(app.armed, below()), armed],
    ['Arpeggiator...', '', () => app.openArp(app.armed, below()), armed]]],
  ['Transport', [['Play / stop', 'Space', togglePlay], ['Record', '', press('rec')], ['Back to the start', '', press('rewind')],
    ['Metronome', '', press('metro')], null, ['Play with computer keys', '', press('keys')]]],
  ['View', [['Zoom in', '', press('zin')], ['Zoom out', '', press('zout')], null, ['Notes', '', toggleNotes], ['Step sequencer', 'G', toggleSteps], ['Keyboard', '', toggleKeyboard]]],
]);
timeline.resize(); buttons(); showPos(); showSong();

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

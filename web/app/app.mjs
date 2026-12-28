// Loopcake web app: ties the timeline view to the song history and the engine.
import { uiScale, setUiScale, local, viewWidth } from './scale.mjs';
import { EngineClient } from '../host/engine-client.mjs';
import { spaceBar } from './space-bar.mjs';
import * as M from '../model.mjs';
import { writeSnapshot } from '../snapshot.mjs';
import { Timeline } from './timeline.mjs';
import { Roll } from './roll.mjs';
import { Steps } from './steps.mjs';
import { Input } from './input.mjs';
import { Launchkey, isDawPort } from './launchkey.mjs';
import { Picker } from './picker.mjs';
import { envMarked } from './instruments.mjs';
import * as F from './favourites.mjs';
import { ArpPanel } from './arp-panel.mjs';
import { SoundView } from './sound-view.mjs';
import { menuBar } from './menu.mjs';
import { Projects } from './projects.mjs';
import { Views, captureView, applyView } from './views.mjs';
import { Chords, chordKey, scaleMask, keyName } from './chords.mjs';
import { midiFile, songEndBeat } from './export.mjs';
import { initMobile, PHONE } from './mobile.mjs';
import { SoundPanel } from './sound-panel.mjs';
import { copyClips, copyTracks, pasteCopied, pasteForeign, pasteAtHeld, pastedText, otherTakes } from './clipboard.mjs';
import { popupMenu, popupText, closePopup, popupOpen } from './popup.mjs';
import { notesFromEvents, addRecordedClip, addLoopTakes, liveTakes } from './record.mjs';
import { noMarks, markLoop, marksSet, clearLooped, noteRange, onlyLooped, chosenRange, playingClip, LoopClips } from './loop-follow.mjs';
import { Mixer } from './mixer.mjs';
import { EnvPanel } from './env-panel.mjs';
import { StepRecord } from './step-record.mjs';
import { MidiLearn } from './midi-learn.mjs';
import { LearnPanel } from './learn-panel.mjs';
import { CloudApi } from './cloud-api.mjs';
import { CloudPanel } from './cloud-panel.mjs';
import { CloudAutoSave } from './auto-save.mjs';
import { setTheme, THEME_NAMES, SWATCH_NAMES, trackColour } from './palette.mjs';
import { hasEnvelope } from './env-model.mjs';
import { isDrums } from './steps-model.mjs';
import * as files from './local-file.mjs';
import { heardBeat, clipSounds, trackActivity, canSound, nothingSelected } from './highlight.mjs';
import { splitColumn } from './column.mjs';
import { MelodyUi } from './melody-ui.mjs';
import { KeyHold } from './key-hold.mjs';
import { BeatUi } from './beat-ui.mjs';
import { drumLibrary } from './drum-kit.mjs';
import { loadText } from './load-meter.mjs';
import { loadSettings, saveSettings, scaleCanvasFonts, CLICK_STEPS, FONT_PERCENTS, UI_PERCENTS, TRACK_PERCENTS, DOCK_MIN, DOCK_MAX } from './settings.mjs';

const $ = (id) => document.getElementById(id);
let rec = null, engine = null, ctx = null, playing = false, loadSeq = 0, lastBeats = 0, ready = false, seekCount = 0, soughtAt = 0;
const settings = loadSettings();
setUiScale(settings.uiPct); setTheme(settings.theme); scaleCanvasFonts(settings.fontPct); document.body.style.fontSize = 14 * settings.fontPct / 100 + 'px';

// The open songs (tabs), restored from the last visit. `history` is always the one of the active tab.
const STORE = 'loopcake.tabs';
const stored = () => { try { return localStorage.getItem(STORE); } catch { return null; } };
const projects = Projects.restore(stored()) ?? new Projects(M.parseProject(demoProject()), 'Demo song');
let history = projects.current.history, saveTimer = 0;
let lastSaved = null;   // what this window wrote last: an idle second window must not overwrite the other one's work
// Each project's own view (views.mjs): with its tab, and by cloud project and file for when it is opened again.
const views = new Views();
const screen = () => ({ timeline: timeline.view, roll: roll.view, steps });
const keepView = () => { projects.current.view = captureView({ ...screen(), armed: app.armed, trackPct: settings.trackPct }); };
function showView() {
  const { trackPct, armed } = applyView(projects.current.view, screen());
  if (TRACK_PERCENTS.includes(trackPct)) { set('trackPct', trackPct); setTrackHeight(trackPct); }
  app.armed = Math.max(-1, Math.min(armed ?? Math.max(0, app.armed), history.current.tracks.length - 1));
}
function saveNow() {
  clearTimeout(saveTimer); saveTimer = 0;
  if (timeline) { keepView(); views.remember(projects.current); }
  try { const text = projects.serialize(); if (text !== lastSaved) { localStorage.setItem(STORE, text); lastSaved = text; } }
  catch { setStatus('Autosave failed (the browser storage is full or blocked): use File > Save.', true); }
}
function saveSoon() { clearTimeout(saveTimer); saveTimer = setTimeout(saveNow, 700); }
const app = {
  get history() { return history; }, armed: 0, solo: -1,
  position: () => (ready ? engine.beats : lastBeats),
  // The position as heard: playhead and lit notes wait for the sound to reach the speakers.
  heard() { return playing ? heardBeat(this.position(), engine.outputLatency, history.current.bpm) : this.position(); },
  arpLevel: (t, pitch) => engine?.arpLevel?.(t, pitch) ?? 0,
  // The take(s) being recorded, drawn by the timeline: { t, takes } or null. (Until the clip is made after a stop, too.)
  liveTake() {
    if (!rec || !engine) return null;
    const takes = liveTakes(rec, history.current.tracks[rec.track], { beat: playing ? this.heard() : rec.loopEnd ?? rec.startBeat,
      passes: engine.livePasses, sampleRate: ctx.sampleRate, offsetSeconds: recordingOffset() });
    return { t: rec.track, takes };
  },
  sounds(t, i, song = history.current) { return clipSounds(song, t, i, this.solo, this.soloLanes); },
  notice(text) { setStatus(text, true); },
  nothingSelected() { return nothingSelected(history.current, this.armed, timeline?.sel ?? []); },
  commit(song, label, keepRoll = false) { history.commit(song); if (!keepRoll) roll.close(); soundPanel.close(); envPanel.close(); afterEdit(); },
  openRoll(t, i) { closeSteps(); closeMixer(); soundView.dismiss(); $('rollwrap').style.display = 'flex'; timeline.resize(); roll.resize(); roll.open(t, i, timeline.sel); },
  rollChanged() { const open = roll.isOpen; $('tabnotes').classList.toggle('on', open); $('rollwrap').style.display = open ? 'flex' : 'none'; if (open) { const tr = history.current.tracks[roll.ref.t]; $('rolltitle').textContent = roll.group ? `Notes: ${roll.group.length} clips` : roll.blank ? `Notes: ${tr.name}` : `Notes: ${tr.name} / clip ${roll.ref.i + 1}`; for (const id of ['rquant', 'requal', 'rgaps', 'rless', 'rmore', 'rmenu']) $(id).disabled = roll.blank || roll.nothing; if (roll.nothing) $('rolltitle').textContent = 'Notes'; } timeline.resize(); },
  edit(r, label) { if (r) this.commit(r.song, label); },
  seek(beat) { ++seekCount; soughtAt = performance.now(); lastBeats = beat; if (engine) { engine.beats = beat; engine.setPosition(beat); } timeline.redraw(); steps.tick(); },
  // "Loop section" in a section's menu: highlights its clips and switches Loop on; stopped, the play bar goes to its start.
  loopSection(k) {
    const sec = history.current.sections[k];
    if (!sec || rec) return;
    const clips = M.clipsInSection(history.current, sec);
    if (!clips.length) return;
    timeline.setSelection(clips); this.selectionChanged();
    stopNoteLoop(); marks = noMarks();    // the section replaces a range set by hand
    loop.choose(clips); loop.on = true;    // (also while another loop is running)
    if (!playing) this.seek(sec.start);
    updateLoop();
  },
  // ---- Loop on a whole track or take lane (track header menu, the LOOP chip)
  toggleLoopScope: (t, lane) => toggleLoopScope(t, lane),
  loopScope: () => ({ t: timeline.loopTrack, lane: timeline.loopLane }),
  // ---- the loop range of the beat-number menu, and looping single notes on their own
  // the bar in the rulers: only a range set by hand, and not while notes are looped (it is not in effect then)
  loopBar: () => (noteLoop ? noMarks() : marks),
  setLoopMark(beat, what) {
    if (rec) return;
    stopNoteLoop();
    marks = markLoop(marks, beat, what); loopTab = projects.current;
    if (what !== 'clear' && marksSet(marks)) {   // both ends set: loop it
      loop.tag = 0; loop.on = true;
      if (!playing) this.seek(marks.from);
    }
    updateLoop(); redrawRulers();
  },
  get noteLooping() { return noteLoop; },
  silenced: (n) => noteLoop && !n.looped,   // muted by a note loop: not lit
  startNoteLoop(t, i, notes) {
    const clip = history.current.tracks[t]?.clips[i];
    if (rec || !clip || !notes.length) return;
    dropLoopedMarks();
    for (const k of notes) if (clip.notes[k]) clip.notes[k].looped = true;   // (in place: no undo step, nothing to save)
    const range = noteRange(history.current);
    if (!range) return;
    noteLoop = true; loopTab = projects.current; loop.tag = 0; loop.on = true;
    sync(); updateLoop(); this.seek(range[0]); redrawRulers();
    if (!playing) togglePlay();
    setStatus('Looping only the selected notes. Switch Loop off to hear everything again.');
  },
  stopNoteLoop: () => stopNoteLoop(),
  // ---- the two view toggles
  setFollow(key, on) { set(key, on); showFollow(); followed = null; },
  get follow() { return settings; },
  followsLine: () => settings.followLine && playing && !pointersDown.size,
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
  addTrack() { if (rec) return; const r = M.addTrack(history.current, this.armed); if (r) this.commit(r.song, 'Add track'); },
  toggleArm(t) { picker.cancel(); dock.restore(); this.armed = this.armed === t ? -1 : t; engine?.setArmed(this.armed); showNotesForTrack(); soundView.follow(-1); timeline.redraw(); steps.follow(); mixer.refresh(); soundView.refresh(); refreshDock(); },
  selectionChanged() { followRoll(); steps.follow(true); },
  // A clicked clip highlights its track too (where recording and live notes go), except while recording; an open Sound view
  // shows the clip's sound (a click on a track's header brings the highlighted track back).
  clipClicked(t, i) {
    const c = history.current.tracks[t]?.clips[i];
    if (!c) return;
    if (!rec && !stepRec.on && this.armed !== t) { this.arm(t); followRoll(); }   // (several clips stay edited together)
    if (soundView.isOpen) soundView.follow(t, c.lane);
  },
  selectTrack(t) { this.arm(t); soundView.follow(-1); },
  // Before an edit that renumbers tracks, lanes or clips: what points at them by number is dropped.
  renumbering() { soundView.follow(-1); this.solo = -1; engine?.setSoloTrack(-1); this.soloLanes.clear(); timeline.sel = []; },
  // ---- clipboard (outlives tab changes)
  clipboard: null, clipboardFrom: null,   // { tab, tracks }: the project the clips were copied in and its tracks
  canPaste() { return !!this.clipboard; },
  addToMelodies() { melodies?.addSelection(timeline.sel); },
  addToBeats() { melodies?.addSelection(timeline.sel, true); },
  editBeatClip(t, i) { beatUi?.editClip(t, i); },
  copy() {
    const g = copyClips(history.current, timeline.sel);
    if (!g) { setStatus('Highlight a clip to copy it'); return false; }
    this.clipboard = g; this.clipboardFrom = { tab: projects.current, tracks: copyTracks(history.current) };
    setStatus(g.length === 1 ? 'Clip copied' : g.length + ' clips copied');
    return true;
  },
  cut() { if (rec || !this.copy()) return false; return timeline.key({ key: 'delete' }); },
  paste(at = null) {
    if (rec) { setStatus("Can't paste while recording"); return false; }
    if (!this.clipboard) { setStatus('Nothing copied yet'); return false; }
    // While the position bar is held, the clips land where it is and the ones there make room.
    const held = at ? null : timeline.heldBeat(), foreign = this.clipboardFrom.tab !== projects.current;
    // One clip copied and a different one highlighted: ask where it goes.
    if (!at && held === null && this.clipboard.length === 1 && timeline.sel.length) {
      const [t, i] = timeline.sel[0], target = history.current.tracks[t]?.clips[i];
      if (target && !M.sameNotes(this.clipboard[0][1], target)) {
        popupMenu(window.innerWidth / 2 - 170, window.innerHeight / 3, ['Paste the copied notes into the highlighted clip, or paste the copied clip after it?', null,
          ['Into the clip', () => this.pasteAtClip(t, i, true)], ['After the clip', () => this.pasteAtClip(t, i, false)], ['Cancel', () => {}]]);
        return true;
      }
    }
    // (copied in another project: same place, on the highlighted track)
    const r = held !== null ? pasteAtHeld(history.current, this.clipboard, held, this.armed, foreign ? this.clipboardFrom.tracks : null)
      : !at && foreign ? pasteForeign(history.current, this.clipboard, this.clipboardFrom.tracks, this.armed)
      : pasteCopied(history.current, this.clipboard, at);
    if (!r) { setStatus('Nothing could be pasted'); return false; }
    this.commit(r.song, 'Paste', true); timeline.setSelection(r.placed); timeline.reveal(...r.placed[0]); this.selectionChanged();
    if (!at) setStatus(pastedText(r.song, r.placed));
    return true;
  },
  // The answer to the question of paste().
  pasteAtClip(t, i, into) {
    const marked = history.current.tracks[t]?.clips[i];
    if (rec || !this.clipboard || !marked) return;
    const source = this.clipboard[0][1];
    const r = into ? M.pasteNotesInto(history.current, source, t, i) : M.pasteClip(history.current, source, t, marked.start + marked.length, marked.lane);
    if (!r) return;
    this.commit(r.song, 'Paste', true); timeline.setSelection([[r.track, r.clip]]); timeline.reveal(r.track, r.clip); this.selectionChanged();
    setStatus(!into ? pastedText(r.song, [[r.track, r.clip]]) : r.all ? 'Notes pasted into the clip' : 'Notes pasted into the clip; those past its end are silent (no room to make it longer)');
  },
  // ---- "Copy sound" / "Paste sound" of a track or lane (lane -1: the track); outlives tab changes like the clipboard
  soundClip: null,
  canPasteSound() { return !!this.soundClip; },
  copySound(t, lane = -1) {
    const copy = M.copySound(history.current, t, lane);
    if (!copy) return;
    this.soundClip = copy;
    setStatus(`Sound copied from ${history.current.tracks[t].name}${lane >= 0 ? ', lane ' + (lane + 1) : ''}.`);
  },
  pasteSound(t, lane = -1) {
    if (rec) return;
    const r = M.pasteSound(history.current, this.soundClip, t, lane);
    if (!r) return;
    this.commit(r.song, 'Paste sound', true);
    setStatus(r.instrumentTaken ? 'Sound pasted.' : lane >= 0 ? "Sound settings pasted. A lane plays its track's instrument."
      : 'Settings pasted, but Novation Play can only run on one track.');
  },
  // ---- favourite sounds (favourites.mjs): a track's, under a name asked for
  saveFavourite(t, x, y) {
    const tr = history.current.tracks[t];
    if (rec || !tr) return;
    const suggested = tr.instrument === M.INSTRUMENT_VST ? tr.vstName : tr.name;
    popupText(x, y, 'Save as favourite: name of the sound', suggested.slice(0, F.NAME_MAX), (name) => {
      const r = F.addFavourite(F.loadFavourites(), history.current, t, name);
      if (r && storeFavourites(r.list)) setStatus(r.name + (r.replaced ? ' updated in the favourites.' : ' saved to the favourites.'));
    }, F.NAME_MAX);
  },
  // ---- effects and lane / clip sound
  openSound(at) { if (rec) return; arpPanel.close(); envPanel.close(); soundView.dismiss(); soundPanel.open(at); },
  // the "Sound" button of a track header and Track > Sound...
  openSoundView(t, lane = -1) {
    if (rec || !history.current.tracks[t]) return;
    const same = this.armed >= 0 && soundView.shownTrack() === t && soundView.shownLane() === lane;
    this.arm(t);
    arpPanel.close(); envPanel.close(); soundPanel.close();
    soundView.toggle(t, same, lane);
  },
  // a click into the empty note grid made a clip (on a phone a highlight would bring up the edit bar)
  clipStarted(t, i) { if (!document.body.classList.contains('phone')) { timeline.setSelection([[t, i]]); steps.follow(); } this.rollChanged(); },
  soundEdit(song, mergeKey, keepVoices = false) { history.commit(song, mergeKey); afterEdit(false, keepVoices); },
  // ---- tracks and lanes
  moveTrack(from, to) {
    if (rec) return;
    const r = M.moveTrack(history.current, from, to);
    if (!r) return;
    const armed = this.armed;
    soundView.follow(-1); this.armed = -1; this.solo = -1; engine?.setSoloTrack(-1); this.soloLanes.clear(); timeline.sel = [];
    const modes = Array.from({ length: history.current.tracks.length }, (_, i) => timeline.autoModes[i]);
    modes.splice(to, 0, ...modes.splice(from, 1)); timeline.autoModes = modes;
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
  // The fader of a take lane (below the first), one drag one undo step like setParam.
  setLaneVolume(t, lane, value, drag) {
    if (rec) return;
    const r = M.setLaneVolume(history.current, t, lane, value);
    if (r) { history.commit(r.song, `lanevol-${t}-${lane}-${drag}`); afterEdit(true); }
  },
  arm(t) { if (this.armed !== t) this.toggleArm(t); },
  toggleSolo(t) { this.solo = this.solo === t ? -1 : t; engine?.setSoloTrack(this.solo); timeline.redraw(); mixer.refresh(); },
  toggleMute(t) { if (!rec) this.edit(M.changeTrack(history.current, t, (tr) => { tr.mute = !tr.mute; }), 'Mute'); },
  setMaster(v, drag) { if (rec) return; engine?.setMaster(Math.fround(v)); changeSong('master', Math.fround(v), 'master-' + drag); },
  // the envelope of a track, lane or clip
  openEnv(at, y) {
    if (rec) return;
    if (!hasEnvelope(history.current.tracks[at.t].instrument)) return setStatus('Drums, piano and plugins have no envelope to edit.', true);
    soundPanel.close(); arpPanel.close(); envPanel.open(at, y);
  },
  toggleArp(t) { const r = M.setTrackArp(history.current, t, { on: !history.current.tracks[t].arp.on }); if (r && !rec) this.commit(r.song, 'Arpeggiator', true); },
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
    if (docked()) {   // it is open already, or was closed: then it comes back
      if (settings.instrumentDockClosed) { set('instrumentDockClosed', false); refreshDock(); }
      return dock.input?.focus();
    }
    picker.open(history.current.tracks[t].instrument, y, { ...instrumentHooks(t), pin: () => setTimeout(() => setDock(true)), pinBottom: () => setTimeout(() => setDock(true, true)) });
  },
};
// The instrument list of track t, with the favourites as they are when it opens.
const instrumentHooks = (t) => {
  const favourites = F.loadFavourites();
  return {
    first: F.favouriteItems(favourites),
    env: envMarked(history.current.tracks[t]),
    // (a favourite is tried with its whole sound, at the track's own volume and balance)
    preview: (i) => {
      if (t !== app.armed) return;
      const r = i >= F.FIRST_ID ? F.applyFavourite(history.current, favourites[i - F.FIRST_ID], t) : M.setTrackInstrument(history.current, t, i);
      sync(r?.song ?? { ...history.current });   // (a copy: not the song itself)
    },
    cancel: () => sync(),
    choose: (i) => {
      if (i >= F.FIRST_ID) return applyFavourite(t, favourites[i - F.FIRST_ID]);
      const r = M.setTrackInstrument(history.current, t, i); if (rec) return sync(); r ? app.commit(r.song, 'Instrument', true) : sync();
    },
    menu: (i, x, y) => i >= F.FIRST_ID && favouriteMenu(x, y, { k: i - F.FIRST_ID, name: favourites[i - F.FIRST_ID].name }),
  };
};
function applyFavourite(t, favourite) {
  const r = !rec && F.applyFavourite(history.current, favourite, t);
  if (!r) return sync();
  dockShown = '';   // (the docked list marks the track's instrument again, not the favourite)
  app.commit(r.song, 'Favourite sound', true);
  setStatus(r.instrumentTaken ? favourite.name + ' applied.' : 'Settings pasted, but Novation Play can only run on one track.');
}
// false (and a message): the browser would not keep them.
function storeFavourites(list) {
  const stored = F.saveFavourites(list);
  if (!stored) setStatus('Could not store the favourites (the browser storage is full or blocked).', true);
  favouritesChanged();
  return stored;
}
function favouritesChanged() { ++favouritesRevision; refreshDock(); }
window.addEventListener('storage', (e) => { if (e.key === 'loopcake.favourites') favouritesChanged(); });   // another window
// Right click (or long press) on a favourite in the instrument list. `at`: { k, name }.
function favouriteMenu(x, y, at) {
  const change = (fn) => { picker.cancel(); const list = fn(F.loadFavourites()); if (list) storeFavourites(list); };
  popupMenu(x, y, [at.name,
    ['Rename...', () => { picker.cancel(); popupText(x, y, 'Rename favourite', at.name, (name) => change((l) => {
      if (F.nameTaken(l, at, name)) setStatus('There is already a favourite called ' + name + '.', true);
      return F.renameFavourite(l, at, name);
    }), F.NAME_MAX); }],
    ["Overwrite with this track's sound", () => change((l) => F.overwriteFavourite(l, at, history.current, app.armed)), { enabled: !!history.current.tracks[app.armed] }],
    ['Delete', () => change((l) => F.removeFavourite(l, at))],
  ]);
  return true;
}
var timeline = new Timeline($('tl'), app);   // (var: saveNow may look before it exists)
const roll = new Roll($('roll'), app);
const steps = new Steps({ wrap: $('stepwrap'), canvas: $('steps'), title: $('steptitle'), hint: $('stephint'), grid: $('sgrid'),
  quantize: $('squant'), clear: $('sclear'), less: $('sless'), more: $('smore') }, app);
const midiLearn = new MidiLearn(runMidiAction);
const input = new Input({ keyboardEl: $('kb'), statusEl: $('midistat'), onControl: (...m) => midiLearn.handle(...m), onMidi: (st, a, b, ts) => { if (!ready && st === 0x90 && b > 0) soundHint(); chords.midi(st, a, b, ts); } });
// A controller key is no user gesture: a key played while the sound is still off gets a hint instead of silence.
function soundHint() {
  if (audioFailed) return;   // the error is in the status line; the next click tries again, not every note
  startAudio();   // works without a click where the site is already allowed to play sound
  if (ctx?.state !== 'running' && !navigator.userActivation?.hasBeenActive) $('soundhint').hidden = false;   // (no hint for the app's own keys)
}
// Where MIDI access was granted on an earlier visit, listen from the start (this shows no permission prompt).
navigator.permissions?.query({ name: 'midi' }).then((p) => { if (p.state === 'granted') input.startMidi(); }).catch(() => {});
let chordFallback = 0;   // the key for chords while the armed track has no notes
const chords = new Chords(sendNote, () => scaleMask(chordKey(history.current, app.armed, chordFallback)),
  // (not for drums: their pitches are sounds, not notes of a key)
  () => { const song = history.current, tr = song.tracks[app.armed]; return song.keyLock >= 0 && !(tr && isDrums(tr)) ? scaleMask(song.keyLock) : 0; });
// Every note that sounds (after key lock and chord mode): to the engine, and into the step being recorded.
function sendNote(status, pitch, velocity, time) {
  if (melodies?.recording) return melodies.midi(status, pitch, velocity, time);
  if (beatUi?.isOpen) return beatUi.midi(status, pitch, velocity, time);
  engine?.midi(status, pitch, velocity, time);
  if (!stepRec.on) return;
  if ((status & 0xf0) === 0x90 && velocity > 0) stepRec.noteOn(pitch, velocity / 127);
  else if ((status & 0xf0) === 0x80 || (status & 0xf0) === 0x90) stepRec.noteOff(pitch);
}
const stepRec = new StepRecord({
  song: () => history.current,
  commit: (song, key) => { history.commit(song, key); afterEdit(); },
  position: () => app.position(), seek: (beat) => app.seek(beat),
  target: () => steps.ref ?? { t: -1, i: -1 }, setTarget: (t, i) => { timeline.setSelection([[t, i]]); steps.follow(); },
  grid: () => steps.unit,
});
const mixer = new Mixer($('mixer'), app);
const envPanel = new EnvPanel($('env'), app);
const learnPanel = new LearnPanel($('learn'), midiLearn);
// A knob or button bound by MIDI learn.
function runMidiAction(action, v) {
  const t = app.armed, song = history.current, step = (d) => app.arm(Math.max(0, Math.min(song.tracks.length - 1, t + d)));
  if (v !== undefined && action !== 'tempo') {
    if (t >= 0) app.setParam(t, action, action === 'pan' ? (Math.abs(v - 0.5) < 0.03 ? 0 : v * 2 - 1) : action === 'volume' ? M.faderToGain(v) : v, 'midi');
    return;
  }
  if (action === 'tempo') { if (!playing) { changeSong('bpm', Math.round(40 + v * 200), 'midi-bpm'); showSong(); } }
  else if (action === 'playStop') togglePlay();
  else if (action === 'record') $('rec').click();
  else if (action === 'rewind') app.seek(0);
  else if (action === 'metronome') $('metro').click();
  else if (action === 'nextTrack') step(1);
  else if (action === 'previousTrack') step(-1);
}
// ---- Novation Launchkey in DAW mode (launchkey.mjs); it comes and goes with the other MIDI devices
const launchkey = new Launchkey({
  get song() { return history.current; }, get armed() { return app.armed; }, arm: (t) => app.arm(t), get locked() { return !!rec; },
  get beat() { return beatUi?.isOpen ? beatUi : null; },
  playPad: (status, pitch, velocity) => sendNote(status, pitch, velocity, performance.now()),
  selectedClip: (t) => timeline.sel.find(([at]) => at === t)?.[1] ?? -1,
  get stepsOpen() { return steps.isOpen; }, openSteps: () => { if (!steps.isOpen) toggleSteps(); }, closeSteps: () => closeSteps(),
  get stepsClip() { return steps.ref && steps.ref.i >= 0 ? steps.ref : null; }, get unit() { return steps.unit; },
  get rowUses() { return steps.rowUses; }, get usedPitch() { return steps.usedPitch; }, showRow: (pitch) => steps.showRow(pitch),
  commit: (song, key) => app.soundEdit(song, key), selectClip: (t, i) => app.selectClip(t, i),
  get position() { return app.position(); }, get playing() { return playing; }, get recording() { return !!rec || stepRec.on; },
  togglePlay: () => togglePlay(), stopAndRewind: () => { stopTransport(); app.seek(0); }, record: () => $('rec').click(),
  undo: () => { if (!rec) travel('undo'); }, toggleLoop: () => $('loop').click(), toggleMetronome: () => $('metro').click(),
  toggleArm: (t) => app.toggleArm(t), toggleMute: (t) => app.toggleMute(t),
  addTrack: () => { const n = history.current.tracks.length; app.addTrack(); if (history.current.tracks.length > n) app.arm(n); },
  get latency() { return engine?.outputLatency ?? 0; },
  activity: (t) => (playing && !history.current.tracks[t]?.mute ? trackActivity(noteLoop ? onlyLooped(history.current) : history.current, t, app.heard(), (a, i) => app.sounds(a, i), app.arpLevel) : 0),
  canSound: (t) => canSound(history.current, t, app.solo, app.soloLanes),
  jumpTo: (beat) => { if (!rec) { app.seek(beat); showPlayhead(); } },
  colour: (t) => trackColour(history.current.tracks[t]),
  say: (text) => setStatus(text), now: () => performance.now(),
});
let launchkeyPorts = '';
input.onPorts = async (access) => {
  const daw = (ports) => [...ports.values()].find((p) => isDawPort(p.name) && p.state !== 'disconnected');
  const inp = daw(access.inputs), out = daw(access.outputs), ids = inp && out ? inp.id + ' ' + out.id : '';
  if (ids === launchkeyPorts) return;   // (opening a port reports a change too)
  launchkeyPorts = ids;
  launchkey.disconnect(false);
  if (!ids) return;
  try {
    await inp.open(); await out.open();
    if (ids !== launchkeyPorts) return;   // (unplugged meanwhile)
    inp.onmidimessage = (m) => launchkey.message(...m.data);
    launchkey.connect((bytes) => out.send(bytes));
    launchkeySysex(out.name, ids);
  } catch { launchkeyPorts = ''; setStatus('Launchkey: its ports cannot be opened. Close other music programs (also the Loopcake desktop app) and reload.', true); }
};
// Sysex (full-colour pads, the knobs' texts on the keyboard's screen) is a permission of its own, asked for only when a
// Launchkey is there. Refused: everything else keeps working.
let sysexAccess = null;
async function launchkeySysex(name, ids) {
  try {
    const access = await (sysexAccess ??= navigator.requestMIDIAccess({ sysex: true }));
    const out = [...access.outputs.values()].find((p) => p.name === name && p.state !== 'disconnected');
    if (!out) { sysexAccess = null; return; }
    await out.open();
    if (ids === launchkeyPorts) launchkey.enableSysex((bytes) => out.send(bytes));
  } catch { /* refused */ }
}
setInterval(() => launchkey.update(), 60);
// Settings menu: connect anew, for when another program has taken the keyboard out of DAW mode.
function reconnectLaunchkey() {
  launchkey.disconnect(false); launchkeyPorts = '';
  input.startMidi(); input.rehook?.();
}
window.addEventListener('pagehide', () => { launchkey.disconnect(); launchkeyPorts = ''; });
window.addEventListener('pageshow', (e) => { if (e.persisted) input.rehook?.(); });
// Back in front: take the keyboard back (another program that closed meanwhile took it out of DAW mode).
window.addEventListener('focus', () => launchkey.enterDawMode());
// (not merely visible: an uncovered window must not repaint the pads while another program is being used)
document.addEventListener('visibilitychange', () => { if (document.visibilityState === 'visible' && document.hasFocus()) launchkey.enterDawMode(); });
const picker = new Picker($('picker'));
const dock = new Picker($('dock'), true);
const soundPanel = new SoundPanel($('sound'), app);
const arpPanel = new ArpPanel($('arp'));
const soundView = new SoundView($('soundview'), app, {
  onClip: (e) => timeline.clipUnder(e),
  anchor: (t, lane) => $('tl').getBoundingClientRect().top + ((lane >= 1 ? timeline.view.clipTop(t, lane) : timeline.view.trackTop(t)) + 36) * uiScale,
  pinned: (on, side) => { set('soundPinned', on); set('soundRight', side); },
  // (a phone closes it on its own: not remembered)
  shown: (open) => { if (!matchMedia(PHONE).matches) set('soundOpen', open); },
  phone: () => matchMedia(PHONE).matches,
  resized: () => { placeColumn(); timeline.resize(); },
  filled: () => placeColumn(),
});
// ---- the instrument list stuck to the right side ("Dock right"); not on a phone
const docked = () => settings.instrumentDock && !document.body.classList.contains('phone');
const dockShowing = () => docked() && !settings.instrumentDockClosed;   // (closed with its x: the instrument name or I brings it back)
let dockShown = '', favouritesRevision = 0;
function setDock(on, bottom = false) {
  set('instrumentDock', on); set('instrumentDockBottom', on && bottom); set('instrumentDockClosed', false); picker.cancel(); dockShown = '';
  refreshDock();
  timeline.resize();
}
// Follows the highlighted track and what it plays.
function refreshDock() {
  const on = dockShowing(), tr = history.current.tracks[app.armed];
  document.body.classList.toggle('docked', on);
  document.body.classList.toggle('docklow', on && settings.instrumentDockBottom);
  document.body.style.setProperty('--dockh', settings.dockHeight + 'px');
  if (!on) { dock.restore(); if (dock.hooks) dock.close(); dockShown = ''; placeColumn(); return; }
  placeColumn();
  const where = settings.instrumentDockBottom ? 'bottom' : 'right';
  const now = JSON.stringify([projects.active, where, app.armed, tr?.instrument, favouritesRevision, [...envMarked(tr)]]);
  if (!tr || (now === dockShown && dock.hooks)) return;
  dockShown = now;
  dock.open(tr.instrument, 0, { ...instrumentHooks(app.armed), where, pin: () => setTimeout(() => setDock(where !== 'right')), pinBottom: () => setTimeout(() => setDock(where !== 'bottom', true)), shut: () => setTimeout(closeDock), leave: () => { document.activeElement?.blur(); $('tl').focus(); } });
}
function closeDock() {
  dock.restore();   // (an instrument still being tried out)
  set('instrumentDockClosed', true); refreshDock(); $('tl').focus();
}
// What is docked at the right is as wide as each other: dragged at the left edge, remembered; never more than half the window.
function sizeDock() {
  const wide = Math.min(settings.dockWidth, Math.max(DOCK_MIN, viewWidth() / 2));
  document.body.style.setProperty('--dockw', Math.round(wide) + 'px');
}
function widthEdge(el, active) {
  const onEdge = (e) => active() && local(e.clientX - el.getBoundingClientRect().left) < 8;
  let from = null;   // { x, width } while the edge is dragged
  el.addEventListener('pointerdown', (e) => {
    if (e.button || !onEdge(e)) return;
    e.preventDefault(); e.stopPropagation(); el.setPointerCapture(e.pointerId);
    from = { x: e.clientX, width: el.offsetWidth };
  }, true);
  el.addEventListener('pointermove', (e) => {
    el.classList.toggle('sizing', !!from || onEdge(e));
    if (!from) return;
    e.stopPropagation();
    settings.dockWidth = Math.round(Math.min(DOCK_MAX, Math.max(DOCK_MIN, from.width - local(e.clientX - from.x))));
    placeColumn();
  }, true);
  const done = () => { if (from) { from = null; saveSettings(settings); } };
  el.addEventListener('pointerup', done); el.addEventListener('pointercancel', done);
}
widthEdge($('dock'), () => !settings.instrumentDockBottom);
$('soundview').before($('dock'));   // (docked at the bottom it lies in the page, above the Sound view)
// Docked at the bottom, its height is dragged at its top edge.
{
  const el = $('dock');
  const onEdge = (e) => settings.instrumentDockBottom && local(e.clientY - el.getBoundingClientRect().top) < 8;
  let from = null;
  el.addEventListener('pointerdown', (e) => {
    if (e.button || !onEdge(e)) return;
    e.preventDefault(); e.stopPropagation(); el.setPointerCapture(e.pointerId);
    from = { y: e.clientY, height: el.offsetHeight };
  }, true);
  el.addEventListener('pointermove', (e) => {
    if (!settings.instrumentDockBottom) return;
    el.classList.toggle('sizing', !!from || onEdge(e));
    if (!from) return;
    e.stopPropagation();
    settings.dockHeight = Math.round(Math.min(DOCK_LOW_MAX, Math.max(DOCK_LOW_MIN, from.height - local(e.clientY - from.y))));
    document.body.style.setProperty('--dockh', settings.dockHeight + 'px');
    timeline.resize(); placeColumn();
  }, true);
  const done = () => { if (from) { from = null; saveSettings(settings); } };
  el.addEventListener('pointerup', done); el.addEventListener('pointercancel', done);
}
widthEdge($('soundview'), () => soundView.right);
// Between the top bar and the bottom tabs: the instrument list, the Sound view docked right, or the one above the other.
function placeColumn() {
  melodies?.layout();
  const listed = dockShowing() && !settings.instrumentDockBottom, right = soundView.isOpen && soundView.right;
  document.body.classList.toggle('column', listed || right);
  const grip = $('sidegrip');
  grip.style.display = listed && right ? 'block' : 'none';
  if (!listed && !right) return;
  sizeDock();
  const top = local($('tl').getBoundingClientRect().top), bottom = local($('tabs').getBoundingClientRect().top), box = $('soundview');
  let content = 0, scrolled = 0;
  if (right) {   // as high as its content, to begin with
    scrolled = box.scrollTop; box.style.height = 'auto'; content = box.offsetHeight;
  }
  const h = splitColumn(Math.max(0, bottom - top), content, settings.sideSoundHeight, listed, right);
  if (listed) { const s = $('dock').style; s.top = top + 'px'; s.height = h.list + 'px'; }
  if (right) {
    box.style.top = bottom - h.sound + 'px'; box.style.height = h.sound + 'px'; box.scrollTop = scrolled;
    box.style.setProperty('--sbw', Math.max(0, box.offsetWidth - box.clientWidth - 2) + 'px');
    if (listed) grip.style.top = bottom - h.sound - 3 + 'px';
  }
}
// The handle between the two: dragging up makes the Sound view taller.
{
  const el = $('sidegrip');
  let from = null;
  el.addEventListener('pointerdown', (e) => {
    if (e.button) return;
    e.preventDefault(); el.setPointerCapture(e.pointerId);
    from = { y: e.clientY, height: $('soundview').offsetHeight - 1 };
  });
  el.addEventListener('pointermove', (e) => {
    if (!from) return;
    settings.sideSoundHeight = Math.max(1, Math.round(from.height - local(e.clientY - from.y)));
    placeColumn();
  });
  const done = () => { if (from) { from = null; saveSettings(settings); } };
  el.addEventListener('pointerup', done); el.addEventListener('pointercancel', done);
}
window.addEventListener('resize', placeColumn);
const QUEUE_LATENCY = 0.008;   // the engine delays live notes by this much so that they start on exact samples
window.loopcake = { get beat() { return beatUi; }, get melodies() { return melodies; }, get engine() { return engine; }, get ctx() { return ctx; }, app, timeline, roll, input, steps, stepRec, mixer, midiLearn, startRecording: () => startRecording(), stopTransport: () => stopTransport() };     // for debugging and tests

function setStatus(text, err = false) { $('status').textContent = text; $('status').className = err ? 'err' : ''; }
// The load meter next to the MIDI devices; hidden while there is nothing true to show.
function showLoad(load) {
  const { text, level } = loadText(load, engine?.dropouts ?? 0), el = $('cpu');
  el.hidden = !text; el.textContent = text; el.className = level;
}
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
  if (app.armed >= tracks.length) { app.armed = tracks.length - 1; engine?.setArmed(app.armed); }   // (undo of an added track)
}
async function sync(song = history.current, keepVoices = false) {      // hand the song to the engine (playback position survives)
  if (!engine) return;
  const seq = ++loadSeq, at = ready ? engine.beats : null, seeks = seekCount;
  const n = await engine.loadSong(writeSnapshot(noteLoop ? onlyLooped(song) : song), keepVoices);
  if (n < 0 && seq === loadSeq) setStatus('The engine rejected the song', true);
  // (a new engine knows no position yet; the playhead may move while it loads, and a seek made meanwhile counts)
  else if (playing === false) engine.setPosition(seeks === seekCount ? at ?? lastBeats : lastBeats);
  applyLaneSolo();
  if (song === history.current) { picker.reapply(); dock.reapply(); }   // an edit must not end the trying out of an instrument
}
// The Loop button repeats the highlighted clips (a section's clips: the section from its start to its end), else the whole song. A running loop keeps its clips when the highlight changes.
const loop = new LoopClips();
let loopSent = '';
const loopUi = () => ({ sel: timeline.sel, armed: app.armed, headerPicked: timeline.headerPicked, pickedLane: timeline.pickedLane });
// A range of its own (beat-number menu) or looped notes; both belong to the tab they were set in.
let marks = noMarks(), noteLoop = false, loopTab = null;
function redrawRulers() { timeline.redraw(); roll.redraw(); }
function dropLoopedMarks() {   // in every state of every song, so that an undo cannot bring old ones back
  for (const { history: h } of projects.tabs) for (const song of [...h.past, h.current, ...h.future]) clearLooped(song);
}
// Looped notes end with Loop off: everything else comes back.
function stopNoteLoop() {
  if (!noteLoop) return;
  noteLoop = false; loop.on = false;
  dropLoopedMarks(); sync(); updateLoop(); redrawRulers();
}
function updateLoop() {
  if (loopTab && loopTab !== projects.current) { stopNoteLoop(); marks = noMarks(); loopTab = null; }
  if (noteLoop && !noteRange(history.current)) stopNoteLoop();   // the looped notes are gone
  let range = null;
  if (!engine) { loop.follow(history.current, projects.current, timeline.sel); showLoop(loop.on); return; }
  if (rec?.loop) range = rec.loop;   // fixed while recording
  else {
    loop.follow(history.current, projects.current, timeline.sel);
    if (loop.on) range = chosenRange(history.current, loop.clips, noteLoop, marks, loop.tag !== 0);
  }
  showLoop(!!range);
  const key = range ? `true ${range[0]} ${range[1]}` : 'false';
  if (key === loopSent) return;
  loopSent = key; engine.setLoop(!!range, ...(range ?? []));
  if (range && playing && !rec && engine.beats >= range[1]) engine.setPosition(range[0]);   // the loop changed under the play bar
}
// The LOOP labels on the clips the loop is taken from and in the header of a looped track or lane; the button's light.
function showLoop(active) {
  const fromClips = active && !noteLoop && !marksSet(marks), head = active && !noteLoop ? loop.trackOf(history.current) : -1;
  const clips = fromClips && !rec ? loop.clips : [], lane = head >= 0 ? loop.lane : -1;
  const key = JSON.stringify([clips, head, lane]);
  if (key !== timeline.loopKey) {
    timeline.loopKey = key; timeline.loopClips = clips; timeline.loopTrack = head; timeline.loopLane = lane; timeline.redraw();
  }
  $('loop').classList.toggle('on', rec ? loop.on : loop.lit(history.current, loopUi(), clips.length > 0));
}
function toggleLoopScope(t, lane) {
  if (rec) return;
  const h = history, r = loop.toggleScope(h.current, t, lane, [...h.past, h.current, ...h.future]);
  if (!r) return;
  if (r === 'on') {
    stopNoteLoop(); loop.on = true;   // (stopNoteLoop switches Loop off)
    marks = noMarks();   // replaces a range set by hand
    timeline.headerPicked = false;   // (the Loop button now switches this off again)
    timeline.setSelection(M.clipsOfLane(h.current, t, lane)); app.selectionChanged();
  }
  loopSent = ''; updateLoop(); redrawRulers();
  const range = chosenRange(h.current, loop.clips, noteLoop, marks, loop.tag !== 0);
  if (r === 'on' && !playing && range) app.seek(range[0]);
}
$('loop').onclick = () => {
  if (rec) return;
  if (noteLoop) stopNoteLoop();
  else {
    loop.follow(history.current, projects.current, timeline.sel);
    const r = loop.press(history.current, loopUi(), marksSet(marks));
    if (r) toggleLoopScope(...r.scope);
    else { loopSent = ''; updateLoop(); }
  }
  $('loop').blur();
};
// ---- "Follow line" and "Follow clip"
const pointersDown = new Set();   // the views stay put while something is held
window.addEventListener('pointerdown', (e) => { if (e.isPrimary) pointersDown.clear(); pointersDown.add(e.pointerId); }, true);
for (const type of ['pointerup', 'pointercancel']) window.addEventListener(type, (e) => pointersDown.delete(e.pointerId), true);
window.addEventListener('pointermove', (e) => { if (e.pointerType === 'mouse' && !e.buttons) pointersDown.delete(e.pointerId); }, true);
window.addEventListener('blur', () => pointersDown.clear());
function showFollow() {
  $('followline').classList.toggle('on', settings.followLine); $('followclip').classList.toggle('on', settings.followClip);
}
let followed = null;   // [track, clip] "Follow clip" went to last: it only moves on when this changes
// While the song plays, the open Notes / Steps view moves to the clip of the selected track under the line.
function followPlayingClip() {
  if (!settings.followClip || !(roll.isOpen || steps.isOpen) || !playing || rec || stepRec.on) { followed = null; return; }
  const t = app.armed;
  if (t < 0 || timeline.sel.length > 1 || pointersDown.size || popupOpen() || steps.menu) return;   // (several clips are edited together: stay on them)
  if (performance.now() - soughtAt < 150) return;   // (a report from before the seek may still arrive)
  const view = steps.isOpen ? steps.ref : roll.ref, shown = view?.t === t ? view.i : -1;
  const i = playingClip(history.current, t, app.position(), followed?.[0] === t ? followed[1] : -1, shown);
  if (i < 0 || (followed?.[0] === t && followed[1] === i)) return;   // a gap, or nothing new: a clip clicked meanwhile stays
  followed = [t, i];
  // The highlight on the tracks moves along (not with Loop on: the loop is taken from it). On a phone, where a highlight
  // brings up the edit bar, only one that is there already moves.
  const mark = !loop.on && (timeline.sel.length > 0 || !document.body.classList.contains('phone'));
  if (mark) timeline.setSelection([[t, i]]);
  if (shown === i) return;
  if (steps.isOpen) steps.show(t, i, mark);
  if (roll.isOpen) roll.open(t, i, null, false);
}
function showSong() {
  if (document.activeElement !== $('bpm')) $('bpm').value = Math.round(history.current.bpm * 100) / 100;
  $('master').value = history.current.master;
  $('timesig').textContent = `${history.current.timeSigNum}/${history.current.timeSigDen}`;
  $('keylock').textContent = 'Key: ' + (history.current.keyLock >= 0 ? keyName(history.current.keyLock) : 'off');
}
function afterEdit(keepPopup = false, keepVoices = false) { if (!keepPopup) closePopup(); pruneSolo(); timeline.setSong(history.current); if (roll.isOpen) roll.sync(); steps.follow(); soundPanel.refresh(); soundView.refresh(); refreshDock(); envPanel.refresh(); mixer.refresh(); buttons(); showSong(); updateLoop(); sync(history.current, keepVoices); saveSoon(); }
// ---- project tabs
function showTab(label) {
  history = projects.current.history;
  roll.close(); closeSteps(); soundPanel.close(); soundView.dismiss(); soundView.follow(-1); envPanel.close(); timeline.autoModes = []; app.solo = -1; engine?.setSoloTrack(-1);
  timeline.sel = []; app.soloLanes.clear(); showView(); engine?.setArmed(app.armed);
  lastBeats = 0; if (engine) { engine.beats = 0; engine.setPosition(0); }
  renderTabs(); afterEdit(); if (label) setStatus(label);
}
// Every change of tab goes through here: the view of the tab being left is kept and recording blocks the change.
function switchTab(change, label) {
  if (rec) return setStatus('Stop the recording first.', true);
  stopTransport(); saveNow(); picker.cancel(); dock.restore();
  if (change() !== false) showTab(label);
}
// `from`: where the song comes from ({ cloud } or { fileId } or { fileName }), so that it is shown as it was left.
const openSong = (song, name, label, from = {}) => switchTab(() => { const tab = Object.assign(projects.add(song, name), from); tab.view = views.recall(tab); }, label);
const closeSong = (i) => switchTab(() => { if (projects.tabs[i]) views.remember(projects.tabs[i]); return projects.close(i); }, 'Project closed');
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
      closing = null; closeSong(i);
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
  engine.onLoad = showLoad;
  ctx.addEventListener('statechange', () => { if (ctx.state !== 'running') $('cpu').hidden = true; });   // (no audio, no load)
  engine.setMidiLatency(QUEUE_LATENCY);
  engine.onRecorded = (ev) => { if (rec) rec.events.push(...ev); };
  engine.onStatus = (m) => {
    updateLoop(); followPlayingClip();
    if (app.followsLine()) { timeline.centre(app.heard()); roll.followHead(); }
    else if (playing && !settings.followLine) timeline.follow(engine.beats);
    timeline.redraw(); roll.redraw(); steps.tick(); showPos(); mixer.meters(m.peaks); timeline.meters(m.peaks);
    for (const list of [picker, dock]) list.sounding(m.peaks?.[app.armed] > 0.01);
  };
  engine.setArmed(app.armed); engine.setSoloTrack(app.solo);   // (chosen before the engine was started)
  engine.setMetronome($('metro').classList.contains('on'));
  engine.setClickStep(settings.clickStep);
  drumsTo(engine);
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
  if (beatUi?.isOpen) return beatUi.togglePlay();
  if (melodies?.recording) return melodies.recorderPlay();   // (the controller's transport works the recorder then)
  if (!ready) return whenReady(togglePlay);
  if (playing) return stopTransport();
  stopStepRecording();
  updateLoop(); playing = true; engine.setPlaying(true); $('play').textContent = '\u25a0'; $('play').classList.add('on');
}
function startRecording(silent = false) {
  if (!ready) return whenReady(() => startRecording(silent));
  const punchIn = playing;   // only a long press records into a running playback: from where it is, without a count-in
  if (punchIn && (!silent || rec)) return;
  if (app.armed < 0) return setStatus('Arm a track first (click its header).', true);
  let startBeat = Math.max(0, punchIn ? app.position() : Math.floor(app.position() * 4) / 4);
  updateLoop();
  const range = loop.on ? chosenRange(history.current, loop.clips, noteLoop, marks, loop.tag !== 0) : null;
  if (range && (startBeat < range[0] - 1e-9 || startBeat >= range[1] - 1e-9)) startBeat = range[0];   // recording starts inside the loop
  rec = { track: app.armed, startBeat, events: [], bpm: history.current.bpm, inputs: input.count, loop: range };
  roll.close(); updateLoop(); soundView.refresh();
  const countIn = range || punchIn || !settings.countIn ? 0 : 3;   // no count-in when recording over a loop
  engine.startRecording(startBeat, countIn, silent);
  playing = true; $('play').textContent = '\u25a0'; $('play').classList.add('on'); $('rec').classList.add('on');
  setStatus('Recording on track ' + (rec.track + 1) + (range ? ' over the loop: every pass becomes its own take.' : (countIn ? ' after a 3-beat count-in.' : '.') + ' Stop to keep the take.') + (silent ? ' The other clips are not played.' : ''));
}
// How much later than the key press the engine stamps a recorded event, in seconds.
function recordingOffset() {
  const latency = Number.isFinite(engine.outputLatency) ? engine.outputLatency : (ctx.outputLatency > 0 ? ctx.outputLatency : ctx.baseLatency || 0);   // (a stale cached engine-client has no outputLatency)
  return latency + QUEUE_LATENCY + (+$('roff').value || 0) / 1000;
}
function finishRecording() {
  const r = rec, endBeat = r.loop ? engine.beats : Math.max(r.startBeat, engine.beats);
  r.loopEnd = endBeat;
  setTimeout(() => {            // the engine hands over the last block's events a moment after stopping
    if (rec === r) rec = null;
    soundView.refresh();
    const offset = recordingOffset();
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
// With the step sequencer open, Record enters steps instead of recording in time.
function toggleStepRecording() {
  if (stepRec.on) return stopStepRecording();
  if (!ready) startAudio();
  if (playing) stopTransport();
  if (app.armed < 0 && steps.ref) app.arm(steps.ref.t);
  if (!stepRec.start()) return;
  steps.recording = true; $('rec').classList.add('on'); steps.redraw();
  setStatus('Step recording: play a note or chord for each step. Space = rest, Backspace = take back, Record again to stop.');
}
function stopStepRecording() {
  if (!stepRec.on) return;
  stepRec.stop(); steps.recording = false; $('rec').classList.remove('on'); steps.redraw(); setStatus('Step recording stopped.');
}
// A short press on Record (or R) records as usual (stops while playing); holding it records without playing the existing clips.
const REC_HOLD_MS = 500;
let recTimer = 0, recKey = false, recHeld = false, recPointer = null;
function holdRecord(key) {
  if (recTimer || rec || steps.isOpen) return false;   // stopping and step entry happen at once
  recKey = key; recTimer = setTimeout(() => { recTimer = 0; recHeld = !recKey; startRecording(true); }, REC_HOLD_MS);
  return true;
}
function dropRecordHold() { clearTimeout(recTimer); recTimer = 0; }
$('rec').onpointerdown = (e) => { recHeld = false; if (e.button) return; recPointer = e.pointerId; holdRecord(false); };
// Sliding off the button gives up the long press, coming back starts it again. (A finger sends no pointerleave before it is lifted.)
$('rec').onpointermove = (e) => {
  if (e.pointerId !== recPointer || recHeld) return;
  const r = $('rec').getBoundingClientRect();
  if (e.clientX >= r.left && e.clientX <= r.right && e.clientY >= r.top && e.clientY <= r.bottom) holdRecord(false);
  else if (!recKey) dropRecordHold();
};
$('rec').onpointerleave = () => { if (!recKey) dropRecordHold(); };
for (const type of ['pointerup', 'pointercancel']) window.addEventListener(type, (e) => { if (e.pointerId !== recPointer) return; recPointer = null; if (!recKey) dropRecordHold(); });
$('rec').oncontextmenu = (e) => e.preventDefault();   // (a finger held on it)
window.addEventListener('keyup', (e) => { if (e.key.toLowerCase() === 'r' && recTimer && recKey) { dropRecordHold(); $('rec').click(); } });
window.addEventListener('blur', dropRecordHold);
$('rec').onclick = (e) => {
  const endsHold = recHeld && e.detail > 0;   // the click that ends a long press (not a later R, menu or controller "click")
  recHeld = false;
  if (endsHold) return;
  dropRecordHold();
  if (beatUi?.isOpen) return;
  if (melodies?.recording) return melodies.record();
  if (playing) stopTransport(); else if (steps.isOpen) toggleStepRecording(); else startRecording();
};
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
  arpPanel.close();
  picker.cancel(); dock.restore();   // (the track may be another one afterwards)
  const before = history.current, target = stepRec.on && steps.ref ? { ...steps.ref } : null;
  if (!history[step]()) return;
  // Volume-line modes go by track number: dropped when the numbers no longer mean the same tracks.
  const names = (song) => JSON.stringify(song.tracks.map((t) => t.name));
  if (names(before) !== names(history.current)) timeline.autoModes = [];
  const at = soundPanel.at, was = at && before.tracks[at.t], now = at && history.current.tracks[at.t];
  envPanel.close();
  // the same for a clip or lane the Sound view follows
  const shown = soundView.shownTrack(), old = before.tracks[shown], cur = history.current.tracks[shown];
  if (before.tracks.length !== history.current.tracks.length || old?.name !== cur?.name || old?.instrument !== cur?.instrument
    || (old && M.laneCountOf(old) !== M.laneCountOf(cur))) soundView.follow(-1);
  if (at && (at.clip !== undefined || before.tracks.length !== history.current.tracks.length || was?.name !== now?.name || was?.instrument !== now?.instrument)) soundPanel.close();
  timeline.sel = keptSelection(); afterEdit();
  // Step recording stops when its clip is gone, or the next notes would go into another pattern.
  if (target && (steps.ref?.t !== target.t || steps.ref.i !== target.i || before.tracks[target.t]?.clips.length !== history.current.tracks[target.t]?.clips.length)) stopStepRecording();
}
$('undo').onclick = () => travel('undo');
$('redo').onclick = () => travel('redo');
$('zin').onclick = () => { timeline.view.zoomAt(1.4, timeline.view.headerW + 200); timeline.redraw(); };
$('zout').onclick = () => { timeline.view.zoomAt(1 / 1.4, timeline.view.headerW + 200); timeline.redraw(); };
$('demo').onclick = () => openSong(M.parseProject(demoProject()), 'Demo song', 'Demo song');
// ---- files. A tab remembers its file: Save writes into it, and into the cloud when the song is stored there too.
const handles = new Map();   // fileId -> handle
const fileHandle = async (tab) => (tab.fileId ? handles.get(tab.fileId) ?? (await files.recall(tab.fileId))?.handle ?? null : null);
function openText(text, fileNameOf, from = { fileName: fileNameOf }) {
  const song = M.loadProject(text);
  if (!song) { setStatus(fileNameOf + ' is not a Loopcake project', true); return false; }
  openSong(song, fileNameOf.replace(/\.(dawproj|json)$/i, ''), 'Opened ' + fileNameOf, from);
  return !rec;
}
async function openFile() {
  if (rec) return setStatus('Stop the recording first.', true);
  if (!files.canWrite()) return $('file').click();
  try {
    const handle = await files.pickOpen();
    if (!handle) return;
    const known = await files.find(handle), at = known ? projects.tabs.findIndex((t) => t.fileId === known.id) : -1;
    if (at >= 0) return switchTab(() => projects.select(at), handle.name + ' is open already');
    const id = known?.id ?? crypto.randomUUID(), link = known?.link ?? null;
    if (!openText(await (await handle.getFile()).text(), handle.name, { fileId: id, cloud: link })) return;
    handles.set(id, handle);
    await files.remember(id, handle, link); saveSoon();
  } catch (e) { setStatus('The file could not be opened: ' + e.message, true); }
}
$('file').onchange = async (e) => {
  const f = e.target.files[0]; e.target.value = ''; if (f) openText(await f.text(), f.name);
};
// One save after the other, so that a press during a running one is not lost. Each is for the tab it was pressed on.
let saving = Promise.resolve();
function save(as = false) {
  if (document.activeElement === $('bpm')) $('bpm').blur();   // a tempo still being typed counts
  const tab = projects.current;
  return saving = saving.then(() => saveTab(tab, as));
}
async function saveTab(tab, as) {
  const name = tab.name;
  try {
    const old = await fileHandle(tab);
    let handle = as ? null : old, song = null, where = '', copy = false;
    if (!handle && (as || !tab.cloud)) {   // (a song that is only in the cloud stays there until "Save as")
      if (!files.canWrite()) {
        song = tab.history.current;
        download(M.serializeProject(song), '.dawproj', 'application/json');
        where = 'your downloads';
        tab.fileName = files.fileName(name);
      } else {
        handle = await files.pickSave(name);
        if (!handle) return;
        copy = !!old && !await old.isSameEntry(handle);
      }
    }
    if (handle) {
      song = tab.history.current;
      await files.write(handle, M.serializeProject(song));
      where = 'the file';
      // Only now that it is written does the tab belong to the file.
      if (handle !== old) {
        const id = (await files.find(handle))?.id ?? crypto.randomUUID();
        for (const other of projects.tabs) if (other !== tab && other.fileId === id) other.fileId = null;   // overwritten: no longer theirs
        handles.set(id, handle); tab.fileId = id;
        if (copy) tab.cloud = null;   // a copy under another name has its own life
        renderTabs();
      }
      await files.remember(tab.fileId, handle, tab.cloud);
    }
    if (where) { tab.history.savedSong = song; setStatus(`Saved "${name}" to ${where}.`); saveSoon(); }
    if (tab.cloud) await cloud.save({ tab, written: where, where: where ? where + ' and the cloud' : 'the cloud' });
  } catch (e) { setStatus('Not saved: ' + e.message, true); }
}
$('save').onclick = () => save();
$('open').onclick = () => openFile();
// Ctrl+S everywhere, also in text fields and dialogs: otherwise the browser would save the web page.
window.addEventListener('keydown', (e) => {
  if (!(e.ctrlKey || e.metaKey) || e.altKey || e.key.toLowerCase() !== 's') return;
  e.preventDefault(); e.stopPropagation();
  if (!e.repeat) save(e.shiftKey);
}, true);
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
  stopNoteLoop();   // (an export always has everything)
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
  worker.postMessage({ snapshot: writeSnapshot(song), song, kit: drumLibrary.sounds(), wasmUrl: new URL('../host/engine.wasm', location.href).href });
}
// M: pressed shortly it does what it does where the focus is (on release), held it opens the melody recorder.
const mHold = new KeyHold(() => melodies.openRecorder());
function pressM(e) {
  if (shortcut(e, 'm', false)) return;
  if (document.activeElement === $('roll')) roll.key(e); else timeline.key(e);
}
window.addEventListener('keyup', (e) => { if (e.key.toLowerCase() === 'm') mHold.up(); });
window.addEventListener('blur', () => mHold.drop());
spaceBar(window, () => (beatUi?.isOpen ? beatUi.togglePlay() : melodies?.recording ? melodies.space() : stepRec.on ? stepRec.advance(1) : togglePlay()));   // Space: from anywhere in the app
window.addEventListener('keydown', (e) => {
  if (e.target instanceof HTMLInputElement) return;
  const ctrl = e.ctrlKey || e.metaKey, k = e.key.toLowerCase();
  if (stepRec.on && !ctrl && (k === ' ' || k === 'backspace')) { e.preventDefault(); k === ' ' ? stepRec.advance(1) : stepRec.back(); return; }
  if (k === 'm' && !ctrl && !e.altKey) { e.preventDefault(); if (!e.repeat) mHold.down(() => pressM(e)); return; }
  if (shortcut(e, k, ctrl)) return e.preventDefault();
  if (ctrl && k === 'z') { e.preventDefault(); (e.shiftKey ? $('redo') : $('undo')).click(); }
  else if (ctrl && k === 'y') { e.preventDefault(); $('redo').click(); }
  else if (ctrl && ['c', 'x', 'v', 'a', 'd'].includes(k)) {   // in the Notes view they work on notes; without any, on clips as usual
    if (document.activeElement === $('roll') ? roll.key(e) || ('cxv'.includes(k) && timeline.key(e)) : timeline.key(e)) e.preventDefault();
  }
  else if (k === ' ') { e.preventDefault(); togglePlay(); }
  else if (!ctrl && !input.keysOn && !e.repeat && k === 'g' && document.activeElement !== $('roll')) toggleSteps();
  else if (!ctrl && !input.keysOn && !e.repeat && k === 'e' && app.armed >= 0) app.openSound({ t: app.armed });
  else if (soundPanel.isOpen && k === 'escape') soundPanel.close();
  else if (soundView.isOpen && !soundView.pinned && k === 'escape') soundView.close();
  else if (steps.isOpen && k === 'escape') steps.menu ? steps.closeMenu() : closeSteps();
  else if (steps.isOpen && steps.key(e)) e.preventDefault();
  else if (!ctrl && !input.keysOn && !e.repeat && k === 'r') { if (!holdRecord(true) && !recTimer) $('rec').click(); }
  else if (!ctrl && !input.keysOn && !e.repeat && k === 'h') toggleChords();
  else if (!ctrl && !input.keysOn && !e.repeat && k === 't') app.addTrack();
  else if (!ctrl && !input.keysOn && k === 'i' && app.armed >= 0) { e.preventDefault(); app.pickInstrument(app.armed, below()); }
  else if (k === 'enter' && !roll.isOpen && document.activeElement === $('tl') && timeline.sel.length) { e.preventDefault(); toggleNotes(); }
  else if (document.activeElement === $('roll') ? roll.key(e) : timeline.key(e)) e.preventDefault();
  else if (k === 'escape' && app.armed >= 0 && !roll.isOpen && !rec) app.toggleArm(app.armed);   // no track is highlighted any more
});
// The shortcuts of the desktop app that are about the song as a whole (the notes view keeps its own keys).
function shortcut(e, k, ctrl) {
  if (ctrl && k === 'o') { openFile(); return true; }
  if (ctrl && k === 'l') { addLane(); return true; }
  if (ctrl || e.altKey) return false;
  const song = history.current, at = document.activeElement, onSong = !at || at === document.body || at === $('tl');
  if (k === 'escape' && mixer.isOpen) { closeMixer(); return true; }
  if (k === 'f2' && armed()) { renameTrack(app.armed); return true; }
  if (!onSong) return false;
  if ((k === 'tab' && !e.shiftKey) || (k === 'arrowdown' && !timeline.sel.length)) { app.arm((app.armed + 1) % song.tracks.length); return true; }
  if ((k === 'tab' && e.shiftKey) || (k === 'arrowup' && !timeline.sel.length)) { app.arm(app.armed > 0 ? app.armed - 1 : song.tracks.length - 1); return true; }
  if ((k === 'home' || k === 'end') && armed()) { goToEdge(k === 'end'); return true; }
  if (k === 'j') { showPlayhead(); return true; }
  if (k === '+' || k === '=') { $('zin').click(); return true; }
  if (k === '-') { $('zout').click(); return true; }
  if (k === '0') { resetZoom(); return true; }
  if (input.keysOn || e.repeat) return false;   // letters play notes
  if (k === 'x') { toggleMixer(); return true; }
  if (k === 'k') { addMarker(); return true; }
  if (k === 'm' && !timeline.sel.length) { $('metro').click(); return true; }   // (with clips highlighted, M mutes them)
  return false;
}
function resetZoom() { timeline.view.zoomAt(40 / timeline.view.ppb, timeline.view.headerW + 200); timeline.redraw(); }
function showPlayhead() { const v = timeline.view; v.viewStart = Math.max(0, v.warp(app.position()) - 1); timeline.redraw(); }
function renameTrack(t) {
  const r = $('tl').getBoundingClientRect();
  popupText(r.left + 10, r.top + Math.max(30, timeline.view.trackTop(t)) * uiScale, 'Track name', history.current.tracks[t].name,
    (n) => { if (n && !rec) app.edit(M.changeTrack(history.current, t, (o) => { o.name = n; }), 'Rename track'); });
}
function addLane() {
  const t = app.armed, tr = history.current.tracks[t];
  if (rec || !tr || M.laneCountOf(tr) >= M.MAX_LANES) return;
  app.edit(M.changeTrack(history.current, t, (o) => { o.minLanes = M.laneCountOf(tr) + 1; o.collapsed = false; }), 'Add lane');
}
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
$('master').oninput = (e) => app.setMaster(+e.target.value, masterDrag);
// ---- time signature and key lock
const TIME_SIGS = [[2, 4], [3, 4], [4, 4], [5, 4], [6, 4], [6, 8], [7, 8], [9, 8], [12, 8]];
function changeMeter(change, label) {
  if (rec) return;
  app.edit(M.changeSong(history.current, change), label); showPos();
}
$('timesig').onclick = (e) => {
  if (playing) return setStatus('Stop the playback to change the time signature.', true);
  const song = history.current;
  popupMenu(e.clientX, e.clientY, TIME_SIGS.map(([n, d]) => [`${n}/${d}`, () => changeMeter((s) => { s.timeSigNum = n; s.timeSigDen = d; }, 'Time signature'),
    { checked: song.timeSigNum === n && song.timeSigDen === d }]));
};
$('keylock').onclick = (e) => {
  const now = history.current.keyLock;
  popupMenu(e.clientX, e.clientY, [-1, ...Array.from({ length: 24 }, (_, k) => k)].map((k) => [k < 0 ? 'Off' : keyName(k),
    () => changeMeter((s) => { s.keyLock = k; }, 'Key lock'), { checked: now === k }]));
};
$('master').onchange = (e) => { ++masterDrag; e.target.blur(); };

// ---- MIDI devices and chord mode
function toggleChords() {
  chords.on = !chords.on;
  $('chordflag').hidden = !chords.on;
  setStatus(chords.on ? 'Chord mode on: one key plays a chord in ' + keyName(chordKey(history.current, app.armed, chordFallback)) + '.' : 'Chord mode off.');
}
function midiMenu(x, y) {
  popupMenu(x, y, [
    ...(input.devices.length ? input.devices.map((name) => [name, () => { engine?.panic(); input.toggleDevice(name); }, { checked: !input.off.has(name) }])
      : [['No MIDI controller connected', () => {}, { enabled: false }]]),
    null,
    ['Computer keys as piano', () => $('keys').click(), { checked: input.keysOn }],
    ['Chord mode', toggleChords, { checked: chords.on, shortcut: 'H' }],
    ['Chord key for empty tracks', { sub: Array.from({ length: 24 }, (_, k) => [keyName(k), () => { chordFallback = k; }, { checked: k === chordFallback }]) }],
  ]);
}
$('midistat').onclick = (e) => midiMenu(e.clientX, e.clientY);
$('chordflag').onclick = toggleChords;
function toggleKeyboard() {
  const show = $('kbwrap').style.display !== 'flex';
  $('kbwrap').style.display = show ? 'flex' : 'none'; $('tabkb').classList.toggle('on', show); timeline.resize();
}
function closeMixer() { if (!mixer.isOpen) return; mixer.close(); $('tabmixer').classList.remove('on'); timeline.resize(); }
function toggleMixer() {
  if (mixer.isOpen) return closeMixer();
  roll.close(); closeSteps(); soundView.dismiss(); mixer.open(); $('tabmixer').classList.add('on'); timeline.resize();
}
function closeSteps() { if (!steps.isOpen) return; stopStepRecording(); steps.close(); $('tabsteps').classList.remove('on'); timeline.resize(); }
function toggleSteps() {
  if (steps.isOpen) return closeSteps();
  roll.close(); closeMixer();
  if (!rec && timeline.sel.length && history.current.tracks[timeline.sel[0][0]]) app.arm(timeline.sel[0][0]);   // opened for the highlighted clip
  soundView.dismiss(); steps.open(); $('tabsteps').classList.add('on'); timeline.resize();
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
  if (sel && history.current.tracks[sel[0]]?.clips[sel[1]]) return app.openRoll(...sel);
  // only a track is chosen: the notes of its clip at (or next to) the position line, or the empty grid
  const tr = history.current.tracks[app.armed];
  if (tr) app.openRoll(app.armed, M.defaultClip(tr.clips, app.position())); else setStatus('Select a track or a clip first, then open Notes.');
}
// Another track was chosen while Notes is open: it shows that track.
function showNotesForTrack() {
  const tr = history.current.tracks[app.armed];
  if (tr && roll.isOpen && roll.ref.t !== app.armed && !rec) roll.open(app.armed, M.defaultClip(tr.clips, app.position()), null, false);
}
$('tabkb').onclick = toggleKeyboard;
$('tabnotes').onclick = toggleNotes;
$('tabsteps').onclick = toggleSteps;
$('tabmixer').onclick = toggleMixer;
$('tabmelodies').onclick = (e) => { melodies.toggle(false); e.currentTarget.blur(); };
for (const [id, key] of [['followline', 'followLine'], ['followclip', 'followClip']]) $(id).onclick = (e) => { app.setFollow(key, !settings[key]); e.currentTarget.blur(); };
showFollow();
$('sclose').onclick = closeSteps;

const armed = () => app.armed >= 0;
const press = (id) => () => $(id).click();
const below = () => $('tl').getBoundingClientRect().top + 40;
// ---- cloud storage
const cloudApi = new CloudApi();
const rememberLink = (tab, link) => fileHandle(tab).then((handle) => handle && files.remember(tab.fileId, handle, link));
const cloud = new CloudPanel($('cloud'), cloudApi, {
  current: (tab = projects.current) => { const song = tab.history.current; return { tab, name: tab.name, song, data: M.serializeProject(song), link: tab.cloud }; },
  isOpen: (tab) => projects.tabs.includes(tab),
  saved: (tab, link, song) => {
    tab.cloud = link; tab.history.savedSong = song; autoSave.saved(tab, link.id, song); saveSoon();   // (edits made during the upload stay unsaved)
    rememberLink(tab, link);
  },
  open: (project, link) => {
    if (rec) return false;
    const song = M.loadProject(project.data);
    if (!song) return false;
    openSong(song, project.name, `Opened "${project.name}" from the cloud.${link.old ? ' It is an earlier version: auto-save is off until you save it.' : ''}`, { cloud: link });
    saveSoon();
    return true;
  },
  status: (text, err) => setStatus(text, err),
});
// ---- auto-save of projects stored in the cloud (auto-save.mjs)
const autoSave = new CloudAutoSave(cloudApi, {
  enabled: () => settings.cloudAutoSave,
  busy: () => playing || !!rec || stepRec.on || [...document.querySelectorAll('[role="dialog"], .menu')].some((e) => e.getClientRects().length > 0),
  current: () => projects.current,
  isOpen: (tab) => projects.tabs.includes(tab),
  queue: (job) => cloud.after(job),
  data: (tab, song) => M.serializeProject(song),
  uploaded: (tab, link, song) => {
    if (tab.cloud?.id !== link.id) return;   // "Save as" made it another project meanwhile
    tab.cloud = link; tab.cloudSong = song; saveSoon();
    setStatus(`Auto-saved "${tab.name}" to the cloud.`);
    if (!tab.fileId) { tab.history.savedSong = song; return; }
    // Its file on this computer too, after any save that is running; not part of the upload queue, which such a save waits for.
    // The file's link moves on only when the file holds the song, else it would pass for the latest version.
    saving = saving.then(async () => {
      const handle = await fileHandle(tab);
      if (!handle || tab.cloud?.id !== link.id) return;
      if (projects.tabs.includes(tab)) {
        if (!await files.writable(handle)) return;
        const now = tab.history.current;
        await files.write(handle, M.serializeProject(now));
        tab.history.savedSong = now;
      } else if (tab.history.dirty) return;   // closed: its file is not touched
      await files.remember(tab.fileId, handle, tab.cloud);
    }).catch((e) => setStatus(`Auto-saved to the cloud, but not to the file: ${e.message}`, true));
  },
  status: (text, err) => setStatus(text, err),
});
setInterval(() => autoSave.tick(), 1000);
// An invite link: ...#invite=<token>. The token leaves the address bar at once.
function takeInvite() {
  const token = /^#invite=([\w-]+)$/.exec(location.hash)?.[1];
  if (!token) return;
  window.history.replaceState(null, '', location.pathname + location.search);   // (`history` is the song's undo history here)
  cloud.invite(token);
}
window.addEventListener('hashchange', takeInvite);
takeInvite();
// The parts of the menus (as in Source/MainMenu.cpp) that need more than one line.
const chosenClips = () => timeline.sel.filter(([t, i]) => history.current.tracks[t]?.clips[i]);
const hasClip = () => !rec && chosenClips().length > 0;
const clipKey = (key) => () => timeline.key({ key });
function moreClipActions() {
  const song = history.current, sel = chosenClips(), one = !rec && sel.length === 1 ? sel[0] : null;
  return [
    ['Combine highlighted clips', () => { const r = M.combineClips(history.current, sel); if (r) timeline.menus.place(r, 'Combine clips', [[r.track, r.clip]]); }, { enabled: !rec && M.canCombine(song, sel) }],
    ['Keep only this take', () => timeline.menus.keepTake(...one), { enabled: !!one && otherTakes(song, ...one).length > 0 }],
  ];
}
function addMarker() { if (!rec) app.edit(M.addMarker(history.current, app.position(), `Part ${history.current.markers.length + 1}`), 'Add marker'); }
function sectionItems() {
  const sec = M.sectionAt(history.current, app.position());
  const repeat = [[1, 'once more'], [2, '2 more times'], [3, '3 more times'], [7, '7 more times']].map(([times, label]) =>
    [label, () => { if (!rec) app.edit(M.repeatSection(history.current, sec.start, sec.end, times), 'Repeat part'); }]);
  return [['Add marker at playhead', addMarker, { shortcut: 'K', enabled: !rec }],
    ['Repeat section at playhead', { sub: repeat }, { enabled: !!sec && !rec }]];
}
// The start / end of the highlighted track (Home / End).
function goToEdge(end) {
  const clips = history.current.tracks[app.armed]?.clips;
  if (!clips) return;
  const beat = !clips.length ? 0 : end ? Math.max(...clips.map((c) => c.start + c.length)) : Math.min(...clips.map((c) => c.start));
  app.seek(beat); showPlayhead();
}
const toggleMetronome = () => $('metro').click();
function metronomeItems() {
  return [['On', toggleMetronome, { checked: $('metro').classList.contains('on'), shortcut: 'M' }], null,
    ...choices(CLICK_STEPS, 'clickStep', (v) => engine?.setClickStep(v)).sub()];
}
let quantizeGrid = '0.25';
function setQuantize(value) { if (value !== '0') quantizeGrid = value; $('rq').value = value; }
function recordingItems() {
  const now = $('rq').value;
  return [['Count-in first', () => set('countIn', !settings.countIn), { checked: settings.countIn }],
    ['Quantize notes', () => { if (now !== '0') quantizeGrid = now; setQuantize(now === '0' ? quantizeGrid : '0'); }, { checked: now !== '0' }],
    'Quantize grid',
    ...[['1', '1/4 note'], ['0.5', '1/8 note'], ['0.25', '1/16 note'], ['0.125', '1/32 note']].map(([v, label]) => [label, () => setQuantize(v), { checked: now === v }])];
}
function chordItems() {
  return [['Chord mode', toggleChords, { checked: chords.on, shortcut: 'H' }],
    ['Key for empty tracks', { sub: Array.from({ length: 24 }, (_, k) => [keyName(k), () => { chordFallback = k; }, { checked: k === chordFallback }]) }]];
}
const theme = () => choices(THEME_NAMES.map((n, i) => [i, n]), 'theme', (v) => { setTheme(v); repaint(); });
const appearanceItems = () => [['Theme', theme()],
  ['Interface size', choices(UI_PERCENTS.map((p) => [p, p + ' %']), 'uiPct', (v) => { setUiScale(v); repaint(); })],
  ['Font size', choices(FONT_PERCENTS.map((p) => [p, p + ' %']), 'fontPct', (v) => { scaleCanvasFonts(v); document.body.style.fontSize = 14 * v / 100 + 'px'; repaint(); })],
  ['Track height', choices(TRACK_PERCENTS.map((p) => [p, p + ' %']), 'trackPct', applyTrackHeight)]];
menuBar($('menubar'), [
  ['File', [['New song', '', () => openSong(M.newSong(), 'Untitled', 'New song')], ['Open...', 'Ctrl+O', press('open')], ['Save', 'Ctrl+S', press('save')],
    ['Save as', '', { sub: [['On this computer...', () => save(true), { shortcut: 'Ctrl+Shift+S' }], ['In cloud', () => cloud.save()]] }],
    ['Cloud', '', { sub: () => [['Open...', () => cloud.openList()],
      ['Auto-save', () => set('cloudAutoSave', !settings.cloudAutoSave), { checked: settings.cloudAutoSave }], null, ['Account...', () => cloud.account()]] }],
    ['Export', '', { sub: [['MIDI file...', () => exportSong('mid')], ['WAV (audio)...', () => exportSong('wav')]] }],
    null, ['Demo song', '', press('demo')]]],
  ['Edit', [['Undo', 'Ctrl+Z', press('undo'), () => history.canUndo], ['Redo', 'Ctrl+Y', press('redo'), () => history.canRedo], null,
    ['Cut', 'Ctrl+X', () => app.cut(), hasClip], ['Copy', 'Ctrl+C', () => app.copy(), hasClip], ['Paste', 'Ctrl+V', () => app.paste(), () => app.canPaste()],
    ['Duplicate', 'D', clipKey('d'), hasClip], ['Delete', 'Del', clipKey('delete'), hasClip], null,
    ['Edit notes', 'Enter', () => app.openRoll(...chosenClips()[0]), hasClip], ['Split at playhead', 'S', clipKey('s'), hasClip],
    ['Loop clip', 'L', clipKey('l'), hasClip, () => chosenClips().some(([t, i]) => history.current.tracks[t].clips[i].loop > 0)],
    ['More clip actions', '', { sub: moreClipActions }], null, ['Sections', '', { sub: sectionItems }]]],
  ['Track', [['Add track', 'T', () => app.addTrack()], ['Add lane', 'Ctrl+L', addLane, armed], null,
    ['Instrument...', 'I', () => app.pickInstrument(app.armed, below()), armed], ['Sound...', '', () => app.openSoundView(app.armed), armed],
    ['Add effect...', 'E', () => app.openSound({ t: app.armed }), armed], ['Arpeggiator...', '', () => app.openArp(app.armed, below()), armed], null,
    ['Rename', 'F2', () => renameTrack(app.armed), armed], ['Colour', '', { sub: () => colourItems() }, armed],
    ['Next track', 'Tab', () => app.arm((app.armed + 1) % history.current.tracks.length)], null, ['Chords', '', { sub: chordItems }]]],
  ['Transport', [['Play / stop', 'Space', togglePlay], ['Record', 'R', press('rec')], ['Loop', '', press('loop'), null, () => loop.on], null,
    ['Go to start', 'Home', () => goToEdge(false), armed], ['Go to end', 'End', () => goToEdge(true), armed], ['Show position line', 'J', showPlayhead], null,
    ['Metronome', '', { sub: metronomeItems }], ['Recording', '', { sub: recordingItems }]]],
  ['View', [['Piano roll', 'Enter', toggleNotes, () => roll.isOpen || hasClip(), () => roll.isOpen],
    ['Step sequencer', 'G', toggleSteps, null, () => steps.isOpen], ['Mixer', 'X', toggleMixer, null, () => mixer.isOpen],
    ['Keyboard', '', toggleKeyboard, null, () => $('kbwrap').style.display === 'flex'],
    ['Melodies for inspiration', '', () => melodies.toggle(false), null, () => melodies.isOpen && !melodies.beats],
    ['Beats for inspiration', '', () => melodies.toggle(true), null, () => melodies.isOpen && melodies.beats],
    ['Beat builder...', '', () => beatUi.open()], null,
    ['Zoom', '', { sub: [['In', press('zin'), { shortcut: '+' }], ['Out', press('zout'), { shortcut: '-' }], ['Reset', resetZoom, { shortcut: '0' }]] }],
    ['Appearance', '', { sub: appearanceItems }]]],
  ['Settings', [['MIDI input devices...', '', () => { input.startMidi(); const r = $('menubar').getBoundingClientRect(); midiMenu(r.left + r.width / 3, r.bottom + 2); }],
    ['Reconnect Launchkey', '', reconnectLaunchkey],
    ['MIDI learn...', '', () => { input.startMidi(); learnPanel.open(); }], ['Virtual keyboard', '', press('keys'), null, () => input.keysOn]]],
]);
function set(key, value) { settings[key] = value; saveSettings(settings); }
// The second level of a menu item: the values of one setting, or the track colours. (A declaration: the menu bar is built above.)
function choices(options, key, apply) {
  return { sub: () => options.map(([v, label]) => [label, () => { set(key, v); apply(v); }, { checked: settings[key] === v }]) };
}
function colourItems() {
  const t = app.armed, now = history.current.tracks[t].colour;
  const colour = (k) => { if (!rec) app.edit(M.changeTrack(history.current, t, (o) => { o.colour = k; }), 'Colour'); };
  return [['Default', () => colour(-1), { checked: now < 0 }], ...SWATCH_NAMES.map((name, k) => [name, () => colour(k), { checked: now === k }])];
}
function setTrackHeight(pct) {
  const v = timeline.view; v.baseH = Math.round(80 * pct / 100);
  if (!v.rail) v.trackH = v.baseH;
}
function applyTrackHeight(pct) { setTrackHeight(pct); timeline.view.clampScroll(); timeline.redraw(); }
function repaint() { timeline.resize(); if (roll.isOpen) roll.redraw(); steps.redraw(); envPanel.refresh(); }
applyTrackHeight(settings.trackPct);
timeline.resize(); buttons(); showPos(); showSong(); renderTabs();
const mobile = initMobile({
  app, timeline, roll, steps, input, chords, cloud, saveAs: () => save(true), exportSong, midiMenu, toggleChords, toggleSteps, closeSteps,
  autoSave: { on: () => settings.cloudAutoSave, toggle: () => set('cloudAutoSave', !settings.cloudAutoSave) },
  status: (text) => setStatus(text),
  scaleMask: () => scaleMask(chordKey(history.current, app.armed, chordFallback)),
  closePanels: () => { soundPanel.close(); soundView.close(); arpPanel.close(); envPanel.close(); learnPanel.close(); },
  closeMixer,
  songs: {
    names: () => projects.tabs.map((tab) => tab.name), active: () => projects.active,
    select: (i) => { if (i !== projects.active) switchTab(() => projects.select(i)); },
    add: () => openSong(M.newSong(), 'Untitled', 'New song'),
    rename: (i, n) => { if (projects.rename(i, n)) { renderTabs(); saveSoon(); } },
    close: closeSong,
  },
});
// The Notes and Steps views empty themselves when the last highlight goes, and come back with the next one.
let wasNothing = false;
function showNothing() {
  const nothing = app.nothingSelected();
  if (nothing === wasNothing) return;
  wasNothing = nothing;
  if (roll.isOpen) { app.rollChanged(); roll.redraw(); }
  steps.redraw();
}
app.drawn = () => { showNothing(); mobile.sync(); };
// The bottom tab of the list that is showing: melodies or beats.
function lightLists() {
  $('tabmelodies').classList.toggle('on', !!settings.melodiesOpen && !settings.melodiesBeats);
  $('tabbeats').classList.toggle('on', !!settings.melodiesOpen && !!settings.melodiesBeats);
}
// The app's drum kit, for an engine.
function drumsTo(e) { drumLibrary.sounds().forEach((sound, pad) => e.setDrum?.(pad, sound)); }
// ---- "Melodies for inspiration" (melody-ui.mjs)
var melodies = new MelodyUi({
  app, timeline, api: cloudApi, box: $('melodies'), recorderBox: $('recorder'), settings, midiLatency: QUEUE_LATENCY,
  set: (key, value) => { set(key, value); lightLists(); },
  layout: () => placeColumn(),
  status: (text, err) => setStatus(text, err),
  startAudio: () => startAudio(),
  newEngine: () => EngineClient.create(ctx, { wasmUrl: '../host/engine.wasm', workletUrl: '../host/worklet.js' }).then((e) => { drumsTo(e); return e; }),
  sampleRate: () => ctx.sampleRate,
  offset: () => recordingOffset(),
  quantize: () => +$('rq').value,
  prepareRecorder: () => { stopTransport(); stopStepRecording(); picker.cancel(); dock.restore(); input.releaseAll(); engine?.panic(); closePopup(); },
  computerKeys: () => input.keysOn,
  beatBuilder: () => beatUi.open(),
  editBeat: (entry) => beatUi.editBeat(entry),
  phone: () => matchMedia(PHONE).matches,
});
// ---- the Beat builder (beat-ui.mjs); it plays on the melodies' second engine
var beatUi = new BeatUi({
  app, timeline, box: $('beat'), midiLatency: QUEUE_LATENCY,
  status: (text, err) => setStatus(text, err),
  engine: () => melodies.engine(),
  prepare: () => { melodies.stopPreview(); if (melodies.recording) melodies.closeRecorder(false); stopTransport(); stopStepRecording(); picker.cancel(); dock.restore(); input.releaseAll(); engine?.panic(); closePopup(); },
  sampleRate: () => ctx.sampleRate,
  offset: () => recordingOffset(),
  clickStep: () => settings.clickStep,
  keepBeat: (sound, id) => melodies.keepBeat(sound, id),
  drumsChanged: () => { timeline.redraw(); steps.follow(); steps.redraw(); roll.redraw(); },
});
drumLibrary.onApply = () => { for (const e of [engine, melodies.side]) if (e?.setDrum) drumsTo(e); };
$('tabbeatbuilder').onclick = (e) => { beatUi.open(); e.currentTarget.blur(); };
$('tabbeats').onclick = (e) => { melodies.toggle(true); e.currentTarget.blur(); };
lightLists();
// The tabs of the last visit, the one in front as it was left.
projects.tabs.forEach((tab) => views.seen(tab));
if (projects.current.view) { showView(); timeline.view.clampScroll(); timeline.redraw(); }
soundView.docked = settings.soundPinned; soundView.side = settings.soundPinned && settings.soundRight;
if (settings.soundPinned && settings.soundOpen && !matchMedia(PHONE).matches) soundView.open(app.armed);
refreshDock();
melodies.start();
new ResizeObserver(() => placeColumn()).observe($('tl'));
matchMedia(PHONE).addEventListener('change', () => { if (matchMedia(PHONE).matches) soundView.close(); refreshDock(); });
keepView(); lastSaved = projects.serialize();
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

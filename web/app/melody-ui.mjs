// "Melodies for inspiration" in the app (as Source/MainMelodies.cpp): the panel and where it is docked, listening to a
// kept melody, the recorder, and keeping the collection the same as the one in the cloud. Listening and recording use an
// engine of their own beside the project's, which is not touched.
import * as M from '../model.mjs';
import { writeSnapshot } from '../snapshot.mjs';
import { local, viewWidth } from './scale.mjs';
import { popupMenu, popupText, closePopup, popupOpen } from './popup.mjs';
import { heardBeat } from './highlight.mjs';
import { MelodyStore, readAll, addMelodies, replaceSound, renameMelody, setCategory, moveMelody, removeMelody, melodySound } from './melodies.mjs';
import { syncStore } from './melody-sync.mjs';
import { Take, recorderSound, clampBpm, COUNT_BEATS } from './melody-take.mjs';
import { MelodiesPanel } from './melodies-panel.mjs';
import { RecorderPanel } from './recorder-panel.mjs';

export const MELODY_MIN = 230, MELODY_MAX = 700;
const NO_COUNT_IN = -1e9;

export class MelodyUi {
  // h: { app, timeline, api (cloud), box, recorderBox, settings, set(key, value), layout(), status(text, err),
  //      startAudio() -> promise of true, newEngine() -> promise of an EngineClient, sampleRate(), offset() (recording latency in s),
  //      quantize() (grid in beats, 0: off), prepareRecorder() (stops what runs and closes what is open), phone() }
  constructor(h) {
    this.h = h; this.store = new MelodyStore(); this.list = [];
    this.side = null;   // the second engine, made when first needed
    this.token = 0; this.playing = null;
    this.recorder = null; this.opening = false;
    this.syncAt = Date.now() + 3000; this.syncing = false; this.warned = false; this.user = h.api.user;
    this.panel = new MelodiesPanel(h.box, {
      close: () => this.show(false),
      dock: () => { h.set('melodiesRight', !h.settings.melodiesRight); this.layout(); },
      record: () => (this.beats ? h.beatBuilder() : this.openRecorder()),
      open: (id) => { const m = this.find(id); if (m) { if (m.beat) h.editBeat(m); else this.openRecorder(m); } },
      preview: (id) => (this.playing === id ? this.stopPreview() : this.play(id)),
      play: (id) => this.play(id),
      add: (id) => this.addToActive(id),
      rename: (id, x, y) => { const m = this.find(id); if (m) popupText(x, y, 'Rename melody', m.name, (name) => this.edit((d) => renameMelody(d, id, name)), 200); },
      newCategory: (id, x, y) => popupText(x, y, 'Name of the new category', '', (name) => { if (name) this.edit((d) => setCategory(d, id, name)); }),
      category: (id, name) => this.edit((d) => setCategory(d, id, name)),
      reorder: (id, toId) => this.edit((d) => moveMelody(d, id, toId)),
      remove: (id, x, y) => {
        const m = this.find(id);
        if (m) popupMenu(x, y, [`Delete "${m.name}" from your melodies? This cannot be undone.`, ['Delete', () => this.edit((d) => removeMelody(d, id))], ['Cancel', () => {}]]);
      },
      drag: (id, x, y) => {
        const m = this.find(id), spot = m && h.timeline.dropSpot(x, y);
        h.timeline.showDrop(spot ? { ...spot, length: m.clip.length } : null);
      },
      dragEnd: () => h.timeline.showDrop(null),
      drop: (id, x, y) => { const spot = h.timeline.dropSpot(x, y); if (spot) this.addToTrack(id, spot.t, spot.lane, spot.beat); },
    });
    this.recorderPanel = new RecorderPanel(h.recorderBox, {
      close: () => this.closeRecorder(),
      save: () => this.saveRecording(),
      record: () => this.record(false),
      more: () => this.record(true),
      seek: (beat, select, free) => this.seek(beat, select, free),
      release: () => { if (this.recorder) this.seek(this.recorder.cursor); },
      move: (index, start) => this.moveClip(index, start),
      endMove: (index) => this.endMove(index),
      cut: () => this.cutAtBar(),
      remove: () => this.removeSelected(),
      undo: () => this.undoStep(false),
      play: () => this.recorderPlay(),
      click: () => { const r = this.recorder; if (!r) return; this.clickOn = !this.clickOn; if (!r.playing) this.side.setMetronome(this.clickOn); this.renderRecorder(); },
      instrument: (index) => this.chooseInstrument(index),
      tempo: (value) => this.setTempo(value),
    });
    this.clickOn = false;
    this.widthEdge(h.box);
    setInterval(() => this.tick(), 1000);
    window.addEventListener('focus', () => { if (this.isOpen) this.reload(); });   // (another window may have changed them)
    // While the recorder is open it has Space (space-bar.mjs), R and Esc; only the computer keys as a piano work beside them.
    window.addEventListener('keydown', (e) => {
      if (!this.recording) return;
      e.stopImmediatePropagation();
      if (e.key === 'Escape') { e.preventDefault(); this.closeRecorder(); }
      else if (popupOpen()) return;
      // R records and stops (from the tempo field too); a held key counts once.
      else if (e.key.toLowerCase() === 'r' && !e.ctrlKey && !e.metaKey && !e.altKey && !e.shiftKey && (e.target.type === 'number' || !/^(INPUT|TEXTAREA)$/.test(e.target.tagName))) {
        e.preventDefault();
        if (!e.repeat) { this.recorderPanel.commitTempo(); this.record(); }
      } else if (/^(INPUT|TEXTAREA)$/.test(e.target.tagName)) return;
      else if (e.key === 'Delete' || e.key === 'Backspace') { e.preventDefault(); this.removeSelected(); }
      else if ((e.ctrlKey || e.metaKey) && ['z', 'y', 'o', 'l', 's'].includes(e.key.toLowerCase())) {
        e.preventDefault();
        const k = e.key.toLowerCase();
        if (k === 'z' || k === 'y') this.undoStep(k === 'y' || e.shiftKey);
      } else if (e.key.toLowerCase() === 's' && !e.altKey && !h.computerKeys()) this.cutAtBar();
    }, true);
  }

  // ---- the panel
  get isOpen() { return !!this.h.settings.melodiesOpen && !this.h.phone(); }
  // True while the recorder is open: play, record and live notes are its.
  get recording() { return !!this.recorder; }
  find(id) { return this.list.find((m) => m.id === id); }
  show(open) {
    this.stopPreview();
    this.h.set('melodiesOpen', open);
    this.layout();
    if (open) { this.reload(); this.syncSoon(); }
  }
  // The panel shows either the melodies or the beats of the collection.
  get beats() { return !!this.h.settings.melodiesBeats; }
  // Opens it at that kind; asked again for the kind it shows, closes it.
  toggle(beats = false) {
    if (this.isOpen && this.beats === beats) return this.show(false);
    this.h.set('melodiesBeats', beats);
    this.show(true);
    this.refreshPanel();
  }
  // Puts the panel in its place: its own column left of what is docked right, or a strip above the bottom tabs.
  layout() {
    const open = this.isOpen, right = open && this.h.settings.melodiesRight, box = this.h.box;
    box.style.display = open ? 'flex' : 'none';
    box.classList.toggle('right', right);
    document.body.classList.toggle('melright', right);
    if (right) {
      const wide = Math.min(this.h.settings.melodiesWidth, Math.max(MELODY_MIN, viewWidth() / 3));
      document.body.style.setProperty('--melw', Math.round(wide) + 'px');
      const top = local(document.getElementById('tl').getBoundingClientRect().top), bottom = local(document.getElementById('tabs').getBoundingClientRect().top);
      box.style.top = top + 'px'; box.style.height = Math.max(0, bottom - top) + 'px';
    } else box.style.top = box.style.height = '';
    if (open && (right !== this.panel.right || this.barShown !== this.bar())) this.refreshPanel();
  }
  widthEdge(box) {
    const onEdge = (e) => box.classList.contains('right') && local(e.clientX - box.getBoundingClientRect().left) < 8;
    let from = null;
    box.addEventListener('pointerdown', (e) => {
      if (e.button || !onEdge(e)) return;
      e.preventDefault(); e.stopPropagation(); box.setPointerCapture(e.pointerId);
      from = { x: e.clientX, width: box.offsetWidth };
    }, true);
    box.addEventListener('pointermove', (e) => {
      box.classList.toggle('sizing', !!from || onEdge(e));
      if (!from) return;
      e.stopPropagation();
      this.h.set('melodiesWidth', Math.round(Math.min(MELODY_MAX, Math.max(MELODY_MIN, from.width - local(e.clientX - from.x)))));
      this.h.layout();
    }, true);
    const done = () => { from = null; };
    box.addEventListener('pointerup', done); box.addEventListener('pointercancel', done);
  }
  bar() { return M.barBeats(this.h.app.history.current); }
  refreshPanel() { this.barShown = this.bar(); this.panel.refresh(this.list, this.barShown, !!this.h.settings.melodiesRight, this.beats); }
  apply(doc) {
    this.list = readAll(doc);
    if (this.playing && !this.find(this.playing)) this.stopPreview();
    if (this.isOpen) this.refreshPanel();
  }
  async reload() {
    try { this.apply(await this.store.load()); }
    catch (e) { this.h.status('The melodies cannot be read: ' + e.message, true); }
  }
  // One change of the collection; fn(doc) returns the new document, or null. False: it could not be saved.
  async edit(fn) {
    try {
      let changed = false;
      const doc = await this.store.update((d) => { const next = fn(d); changed = !!next; return next; });
      this.apply(doc);
      if (changed) this.syncSoon(2000);   // (a few changes in a row go up together)
      return true;
    } catch (e) { this.h.status('The melodies could not be saved: ' + e.message, true); return false; }
  }

  async addSelection(sel, beats = false) {
    const song = this.h.app.history.current;
    const sounds = sel.filter(([t, i]) => song.tracks[t]?.clips[i] && (!beats || M.INSTRUMENTS[song.tracks[t].instrument] === 'drums'))
      .map(([t, i]) => melodySound(song.tracks[t], i));
    if (!sounds.length || !await this.edit((d) => addMelodies(d, sounds, Date.now(), beats))) return;
    this.h.set('melodiesBeats', beats);
    if (!this.h.phone()) this.show(true);
    const where = beats ? ' added to Beats for inspiration' : ' added to Melodies for inspiration';
    this.h.status(sounds.length === 1 ? 'Clip' + where : sounds.length + ' clips' + where);
  }
  // A beat from the Beat builder: a new one, or the one with `id` rewritten. Returns its id; null: not saved.
  async keepBeat(sound, id) {
    let kept = id;
    const saved = await this.edit((d) => {
      const next = id ? replaceSound(d, id, sound) : null;
      if (next) return next;
      const added = addMelodies(d, [sound], Date.now(), true);
      kept = added.entries[0].id;
      return added;
    });
    return saved ? kept : null;
  }
  addToActive(id) {
    const song = this.h.app.history.current, armed = this.h.app.armed;
    this.addToTrack(id, song.tracks[armed] ? armed : song.tracks.length, 0, this.h.app.position());
  }
  // track == number of tracks: a new one, with the melody's own instrument and sound.
  addToTrack(id, track, lane, beat) {
    const app = this.h.app, m = this.find(id), song = app.history.current;
    if (app.locked()) return this.h.status("Can't add while recording or exporting");
    if (!m) return;
    let next, t, i;
    if (song.tracks[track]) {
      const r = M.pasteClip(song, m.clip, track, beat, lane);
      if (!r) return;
      next = r.song; t = r.track; i = r.clip;
    } else {
      const n = song.tracks.length;
      if (n >= M.MAX_TRACKS) return this.h.status('No room for another track');
      const sources = []; sources[n] = m.sound;
      const r = M.pasteFromProject(song, [[n, { ...M.copyClip(m.clip), start: Math.max(0, beat) }]], sources);
      if (!r?.placed.length) return;
      next = r.song; [t, i] = r.placed[0];
    }
    app.commit(next, 'Add melody', true);
    app.arm(t);
    this.h.timeline.setSelection([[t, i]]); this.h.timeline.reveal(t, i); app.selectionChanged();
    this.h.status(`"${m.name}" added`);
  }

  // ---- the second engine
  async engine() {
    if (!await this.h.startAudio()) return null;
    return this.side ??= this.h.newEngine().catch((e) => { this.side = null; this.h.status('Audio engine: ' + e.message, true); return null; })
      .then((engine) => (this.side = engine));
  }

  // ---- listening to one melody
  async play(id) {
    const m = this.find(id);
    if (!m) return;
    this.stopPreview();
    if (m.sound.instrument === M.INSTRUMENT_VST) return this.h.status('Plugin instruments cannot be played here: add the melody to a track to hear it');
    const token = this.token, engine = await this.engine();
    if (!engine || token !== this.token || this.recorder) return;
    const now = this.h.app.history.current, from = this.panel.from.get(id) ?? 0;
    const song = { ...M.newSong(), bpm: now.bpm, timeSigNum: now.timeSigNum, timeSigDen: now.timeSigDen, master: now.master,
      tracks: [{ ...m.sound, mute: false, clips: [{ ...m.clip, muted: false }] }] };
    const end = m.clip.length + song.bpm / 60 * 2;   // two seconds for it to ring out
    let started = false;
    this.playing = id; this.panel.setPlaying(id);
    engine.onRecorded = null;
    engine.onStatus = (s) => {
      if (this.playing !== id) return;
      if (s.beats < end) { if (s.beats >= from - 0.5) started = true; this.panel.setPosition(heardBeat(s.beats, engine.outputLatency, song.bpm)); }
      else if (started) this.stopPreview();   // (not a report from before the start)
    };
    engine.setPlaying(false);
    engine.loadSong(writeSnapshot(song));
    engine.setArmed(-1); engine.setMetronome(false); engine.setCountInEnd(NO_COUNT_IN);
    engine.setPosition(from); engine.setPlaying(true);
  }
  stopPreview() {
    ++this.token;
    if (!this.playing) return;
    this.playing = null; this.panel.setPlaying(null);
    this.side.onStatus = null;
    this.side.stop(); this.side.panic();
  }

  // ---- the recorder
  // `entry`: a saved melody, to be edited.
  async openRecorder(entry = null) {
    const app = this.h.app;
    if (this.recorder || this.opening) return;
    if (app.locked()) return this.h.status("Can't open the recorder while recording or exporting");
    this.opening = true;
    try {
      this.h.prepareRecorder();
      this.stopPreview();
      const engine = await this.engine();
      if (!engine) return;
      const song = app.history.current, tr = entry ? entry.sound : song.tracks[app.armed];
      const plugin = tr?.instrument === M.INSTRUMENT_VST;
      if (plugin && !entry) this.h.status('Plugin instruments are not available in the recorder');
      const take = new Take(M.barBeats(song));
      if (entry) take.load(entry.clip);
      this.recorder = { sound: recorderSound(tr), bpm: song.bpm, num: song.timeSigNum, den: song.timeSigDen, take,
        entry, soundChanged: false, plugin: !!(entry && plugin), playing: false, position: 0, cursor: 0, selected: -1, seen: false, finishing: false, timer: 0 };
      engine.onRecorded = (events) => { this.recorder?.take.events.push(...events); };
      engine.onStatus = (s) => this.recorderStatus(s);
      engine.stop(); engine.panic(); engine.setArmed(0); engine.setClickStep(this.h.settings.clickStep); engine.setMetronome(this.clickOn);
      engine.setMidiLatency(this.h.midiLatency);
      this.publish();
      this.recorderPanel.show(true);
      this.renderRecorder();
    } finally { this.opening = false; }
  }
  // The engine gets the recorder's one track, with the clips of the take.
  publish() {
    const r = this.recorder;
    this.side.loadSong(writeSnapshot({ ...M.newSong(), bpm: r.bpm, timeSigNum: r.num, timeSigDen: r.den, tracks: [{ ...r.sound, clips: r.take.clips }] }), true);
  }
  renderRecorder() {
    const r = this.recorder;
    if (!r) return;
    const busy = r.finishing, recording = r.take.recording && !busy;
    if (r.selected >= r.take.clips.length || r.take.recording) r.selected = -1;
    this.recorderPanel.buttons({ recording, playing: r.playing, has: r.take.has || r.take.recording, clickOn: this.clickOn,
      instrument: r.sound.instrument, busy, bpm: r.bpm, changed: r.take.changed(r.soundChanged), clips: r.take.clips.length,
      selected: r.selected >= 0, canUndo: r.take.canUndo, editing: !!r.entry, keepsPlugin: r.plugin && !r.soundChanged });
    this.drawRecorder();
  }
  drawRecorder() {
    const r = this.recorder;
    this.recorderPanel.draw({ notes: r.take.all(r.position), clips: r.take.clips, sound: r.sound, bar: r.take.bar,
      position: r.take.recording || r.playing ? r.position : r.cursor, from: r.take.from, selected: r.selected,
      recording: r.take.recording && !r.finishing, playing: r.playing, editing: !!r.entry });
  }
  recorderStatus(s) {
    const r = this.recorder;
    if (!r || r.finishing || (!r.playing && !r.take.recording)) return;
    r.position = s.beats;
    if (r.playing) {
      if (s.beats <= r.take.length() + 0.5) r.seen = true;
      else if (r.seen) { this.recorderStop(); r.cursor = 0; }   // played to the end
    }
    this.drawRecorder();
  }
  // The position bar (in quarter beats; `free`: not snapped, while it is dragged) and the clip it was put on.
  seek(beat, select, free = false) {
    const r = this.recorder;
    if (!r || r.finishing || r.take.recording || !r.take.clips.length) return false;
    const to = Math.max(0, Math.min(r.take.length(), free ? beat : Math.round(beat * 4) / 4));
    const moved = to !== r.cursor;
    r.cursor = to;
    if (select !== undefined) r.selected = r.take.clips.findIndex((c) => select >= c.start && select < c.start + c.length);
    if (r.playing) { r.position = r.cursor; r.seen = false; this.side.panic(); this.side.setPosition(r.cursor); }
    if (free && select === undefined) { if (moved) this.drawRecorder(); }   // (a drag: only the track changes)
    else this.renderRecorder();
    return true;
  }
  moveClip(index, start) {
    const r = this.recorder;
    if (r && !r.finishing && r.take.move(index, start)) this.drawRecorder();
  }
  endMove(index) {
    const r = this.recorder;
    if (!r) return;
    const at = r.take.endMove(index);
    if (at !== null) {
      if (r.selected === index) r.selected = at;
      this.side.panic(); this.publish();
    }
    r.cursor = Math.max(0, Math.min(r.take.length(), Math.round(r.cursor * 4) / 4));
    this.renderRecorder();
  }
  barAt() { const r = this.recorder; return r.playing ? r.position : r.cursor; }
  edited(done) {
    const r = this.recorder;
    if (!done) return;
    r.selected = -1;
    r.cursor = Math.min(r.cursor, r.take.length());
    this.publish(); this.renderRecorder();
  }
  cutAtBar() { this.recorderPanel.endDrag(); const r = this.recorder; if (r && !r.finishing) this.edited(r.take.cut(this.barAt())); }
  removeSelected() { this.recorderPanel.endDrag(); const r = this.recorder; if (r && !r.finishing && r.take.remove(r.selected)) { this.side.panic(); this.edited(true); } }
  undoStep(redo) { this.recorderPanel.endDrag(); const r = this.recorder; if (r && !r.finishing && (redo ? r.take.redo() : r.take.undo())) { this.side.panic(); this.edited(true); } }
  // Record (a new take, or `append`: more of it), or stop.
  record(append = true) {
    this.recorderPanel.endDrag();
    const r = this.recorder, engine = this.side;
    if (!r || r.finishing) return;
    if (r.take.recording) return this.recorderStop();
    this.recorderStop();
    const from = r.take.start(append, { bpm: r.bpm, sampleRate: this.h.sampleRate(), offsetSeconds: this.h.offset() });
    this.publish();
    r.position = from - COUNT_BEATS;
    engine.setMetronome(this.clickOn);
    engine.beats = r.position;
    engine.startRecording(from, COUNT_BEATS);
    this.renderRecorder();
  }
  recorderStop() {
    const r = this.recorder, engine = this.side;
    if (!r || r.finishing) return;
    const end = r.position;
    engine.stop(); engine.panic();
    if (r.playing) r.cursor = Math.max(0, Math.min(r.take.length(), end));   // (the bar stays where it was stopped)
    r.playing = false;
    if (r.take.recording) {
      r.finishing = true;   // the engine hands over the last block's events a moment after stopping
      r.timer = setTimeout(() => {
        r.take.stop(end, this.h.quantize());
        r.finishing = false; r.position = 0; r.cursor = 0;
        this.publish(); this.renderRecorder();
      }, 200);
    }
    this.renderRecorder();
  }
  recorderPlay() {
    const r = this.recorder, engine = this.side;
    if (!r || r.finishing) return;
    if (r.take.recording || r.playing) return this.recorderStop();
    if (!r.take.clips.length) return;
    this.publish();
    const from = r.cursor < r.take.length() - 1e-6 ? r.cursor : 0;
    r.playing = true; r.seen = false; r.position = from;
    engine.setMetronome(false); engine.setCountInEnd(NO_COUNT_IN); engine.setPosition(from); engine.setPlaying(true);
    this.renderRecorder();
  }
  // Space: plays or stops (stops a recording too), never records.
  space() {
    const r = this.recorder;
    this.recorderPanel.commitTempo();
    if (r.take.recording || r.playing || r.take.has) this.recorderPlay();
  }
  // With nothing recorded yet (and no saved melody open), the first note starts the recording, without a count-in.
  recordFromNote() {
    const r = this.recorder;
    if (!r || r.entry || r.finishing || r.playing || r.take.recording || r.take.clips.length) return;
    this.recorderPanel.commitTempo();
    r.take.start(false, { bpm: r.bpm, sampleRate: this.h.sampleRate(), offsetSeconds: this.h.offset(), fromNote: true });
    r.position = 0;
    this.side.setMetronome(this.clickOn);
    this.side.beats = 0;
    this.side.startRecording(0, 0);
    this.renderRecorder();
  }
  // Live notes go to the recorder while it is open.
  midi(status, pitch, velocity, time) {
    if ((status & 0xf0) === 0x90 && velocity > 0) this.recordFromNote();   // (before the note, so that it is recorded)
    this.side.midi(status, pitch, velocity, time);
  }

  chooseInstrument(index) {
    const r = this.recorder;
    if (!r || r.finishing || r.take.recording) return;
    // that instrument as it comes, without the old one's settings
    const tr = M.newTrack();
    r.sound = M.setTrackInstrument({ ...M.newSong(), tracks: [tr] }, 0, index)?.song.tracks[0] ?? tr;
    r.soundChanged = true;
    this.publish(); this.renderRecorder();
  }
  // The recorder's tempo (the project's stays as it is); not while it records or plays.
  setTempo(value) {
    const r = this.recorder;
    if (!r || r.finishing || r.playing || r.take.recording) return;
    r.bpm = clampBpm(value, r.bpm);
    this.publish(); this.renderRecorder();
  }
  async saveRecording() {
    this.recorderPanel.endDrag();
    const r = this.recorder;
    if (!r || r.saving || r.finishing || r.take.recording || !r.take.has || !r.take.changed(r.soundChanged)) return;
    // an edited plugin melody keeps its plugin unless another instrument was chosen
    const sound = r.take.withClip(r.entry && r.plugin && !r.soundChanged ? { ...r.entry.sound, clips: [] } : r.sound);
    r.saving = true;   // (a second click must not add it twice)
    const saved = await this.edit((d) => (r.entry && replaceSound(d, r.entry.id, sound)) || addMelodies(d, [sound]));
    r.saving = false;
    if (!saved) return;   // (the recorder stays: nothing is lost)
    this.closeRecorder(false);
    this.h.status(r.entry ? 'Melody saved' : 'Recording saved to Melodies for inspiration');
  }
  closeRecorder(ask = true) {
    this.recorderPanel.endDrag();
    const r = this.recorder;
    if (!r) return;
    if (ask && (r.take.recording || r.take.changed(r.soundChanged))) {
      this.recorderStop();
      const box = this.h.recorderBox.firstElementChild.getBoundingClientRect();
      return popupMenu(box.left + box.width / 3, box.top + box.height / 3,
        [r.entry ? 'Close without saving? The changes will be lost.' : 'Close without saving? The recording will be lost.',
          ['Discard', () => this.closeRecorder(false)], ['Keep', () => {}]]);
    }
    clearTimeout(r.timer);
    closePopup();
    this.side.onStatus = null; this.side.onRecorded = null;
    this.side.stop(); this.side.panic(); this.side.setArmed(-1);
    this.recorder = null;
    this.recorderPanel.show(false);
  }

  // ---- the cloud (in the background and without questions; without a sign-in or a server the melodies stay here)
  syncSoon(ms = 0) { this.syncAt = Math.min(this.syncAt, Date.now() + ms); }
  async tick() {
    const user = this.h.api.user;
    if (user !== this.user) { this.user = user; this.warned = false; this.syncSoon(); }
    if (this.isOpen && this.barShown !== this.bar()) this.refreshPanel();
    if (!user || this.syncing || Date.now() < this.syncAt) return;
    this.syncing = true;
    this.syncAt = Date.now() + (this.isOpen ? 60000 : 600000);   // (for what other computers change)
    try {
      const { changed, again } = await syncStore(this.h.api, this.store);
      this.warned = false;
      if (again) this.syncSoon(2000);   // changed here meanwhile: that goes up next
      if (changed) { await this.reload(); this.h.status('Melodies updated from the cloud.'); }
    } catch (e) {
      if (!this.warned && this.isOpen) {
        this.warned = true;
        this.h.status(e.status === 404 ? 'Melodies stay in this browser: the cloud server does not store them yet.' : 'Melodies not synced with the cloud: ' + e.message, true);
      }
    } finally { this.syncing = false; }
  }
  // Called once, when the page is ready.
  start() { this.layout(); this.reload(); }
}

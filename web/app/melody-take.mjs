// The take of the melody recorder (the logic of Source/MelodyRecorder.h): a list of clips, each recording its own one,
// appended behind the last bar, whole bars long; they can be cut, removed and undone. The engine only plays and reports; no DOM here: tested by web/test_melodies.mjs.
import * as M from '../model.mjs';
import { notesFromEvents } from './record.mjs';
import { pitchName } from './roll-geometry.mjs';

export const COUNT_BEATS = 3;   // three clicks before the take, as in the project

// The recorder's own tempo, from what was typed or stepped to: whole beats from 40 to 240, else `old`.
export function clampBpm(value, old) {
  const n = String(value).trim() === '' ? NaN : Number(value);
  return Number.isFinite(n) ? Math.min(240, Math.max(40, Math.round(n))) : old;
}

export class Take {
  constructor(bar = 4) {
    this.bar = bar; this.clips = []; this.events = []; this.from = 0; this.recording = false; this.options = null;
    this.undos = []; this.redos = []; this.before = []; this.editing = false;
  }
  // A saved melody is taken up to be edited: its clip, with the loop written out.
  load(clip) {
    const c = M.copyClip(clip);
    M.bakeLoop(c);
    c.start = 0; c.lane = 0; c.muted = false;
    this.clips = [c]; this.undos = []; this.redos = []; this.editing = true;
  }
  // All notes where they are in the take, in the order of the clips.
  get notes() { return this.clips.flatMap((c) => c.notes.map((n) => ({ ...n, start: n.start + c.start }))); }
  get has() { return this.clips.some((c) => c.notes.length > 0); }
  get canUndo() { return this.undos.length > 0; }
  // Is there something that would be lost?
  changed(soundChanged = false) { return this.editing ? soundChanged || this.canUndo : this.has; }
  // Where the take ends (a bar, when there is nothing).
  length() {
    const end = this.clips.reduce((a, c) => Math.max(a, c.start + c.length), 0);
    return end > 0 ? end : this.bar;
  }
  // A new take, or (`append`) more of it. options: { bpm, sampleRate, offsetSeconds }. Returns where recording starts.
  start(append, options) {
    this.before = this.clips;
    if (!append) this.clips = [];
    this.from = this.clips.length ? Math.ceil(this.length() / this.bar - 1e-6) * this.bar : 0;
    this.events = []; this.options = options; this.recording = true;
    return this.from;
  }
  fresh(beat) {
    return notesFromEvents(this.events, { ...this.options, startBeat: this.from, endBeat: Math.max(this.from, beat) })
      .map((n) => M.newNote(n.start, n.length, n.pitch, Math.fround(n.velocity)));
  }
  // The notes, while recording with those played so far (keys still down as long as they are by `beat`).
  all(beat = this.from) { return this.recording ? [...this.notes, ...this.fresh(beat)] : this.notes; }
  // Ends the recording at `beat`. `grid` > 0: the new notes are quantized to it (what was there before stays as it is).
  stop(beat, grid = 0) {
    if (!this.recording) return;
    const notes = this.fresh(beat);
    if (grid > 0)
      for (const n of notes) { n.start = Math.max(this.from, Math.round(n.start / grid) * grid); n.length = Math.max(grid, Math.round(n.length / grid) * grid); }
    if (notes.length) {
      const end = notes.reduce((a, n) => Math.max(a, n.start + n.length), this.from + this.bar);
      const clip = M.newClip(this.from, Math.ceil((end - this.from) / this.bar - 1e-6) * this.bar);
      clip.notes = notes.map((n) => ({ ...n, start: n.start - this.from }));
      this.clips = [...this.clips, clip];
    }
    if (notes.length || this.clips.length !== this.before.length) this.remember(this.before);   // (else nothing is different)
    this.events = []; this.before = []; this.recording = false;
  }
  remember(was) { this.undos.push(was); this.redos = []; }
  step(back, forth) {
    if (this.recording || !back.length) return false;
    forth.push(this.clips);
    this.clips = back.pop();
    return true;
  }
  undo() { return this.step(this.undos, this.redos); }
  redo() { return this.step(this.redos, this.undos); }
  // Cuts the clip under `beat` in two (to a quarter beat). False: there is nothing to cut there.
  cut(beat) {
    if (this.recording) return false;
    for (let i = 0; i < this.clips.length; ++i) {
      const r = M.splitClip({ ...M.newSong(), tracks: [{ ...M.newTrack(), clips: this.clips }] }, 0, i, beat);
      if (!r) continue;
      this.remember(this.clips);
      this.clips = r.song.tracks[0].clips.slice().sort((a, b) => a.start - b.start);
      return true;
    }
    return false;
  }
  // Removes a clip; the others stay where they are.
  remove(index) {
    if (this.recording || !(index >= 0 && index < this.clips.length)) return false;
    this.remember(this.clips);
    this.clips = this.clips.filter((c, i) => i !== index);
    return true;
  }
  // The sound (a track) with all clips joined into its one, which starts where the first does.
  withClip(sound) {
    if (!this.clips.length) return { ...sound, clips: [M.newClip(0, this.bar)] };
    const first = this.clips[0].start;
    const clip = { ...structuredClone(this.clips[0]), start: 0, length: this.length() - first };
    clip.notes = this.clips.flatMap((c) => c.notes.map((n) => ({ ...n, start: n.start + c.start - first })));
    return { ...sound, clips: [clip] };
  }
}

// The names of the notes that are there, each once, from the lowest up: { pitch, name, y, column }. Where two would
// overlap, one goes to column 1, further from the track, and a third is left out. yOf(pitch): where the note is drawn.
// Named as in the piano roll (middle C is C4).
export function noteLabels(notes, yOf) {
  const taken = [Infinity, Infinity];   // the lowest free edge of each column, going up
  return [...new Set(notes.map((n) => n.pitch))].sort((a, b) => a - b).flatMap((pitch) => {
    const y = yOf(pitch), column = taken.findIndex((edge) => y + 6 <= edge);
    if (column < 0) return [];
    taken[column] = y - 6;
    return [{ pitch, name: pitchName(pitch), y, column }];
  });
}

// The sound the recorder starts with: that of a track, without what belongs to its place in the song.
export function recorderSound(tr) {
  if (!tr) return M.newTrack();
  const sound = { ...structuredClone({ ...tr, clips: [] }), volumeAuto: [], laneAuto: [], mute: false, autoSlot: -1 };
  if (sound.instrument === M.INSTRUMENT_VST) { sound.instrument = 0; sound.vstId = sound.vstName = sound.vstState = ''; }
  return sound;
}

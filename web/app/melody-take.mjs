// The take of the melody recorder (the logic of Source/MelodyRecorder.h): the notes recorded so far, more of it appended
// behind its last bar, whole bars long. The engine only plays and reports; no DOM here: tested by web/test_melodies.mjs.
import * as M from '../model.mjs';
import { notesFromEvents } from './record.mjs';

export const COUNT_BEATS = 3;   // three clicks before the take, as in the project

// The recorder's own tempo, from what was typed or stepped to: whole beats from 40 to 240, else `old`.
export function clampBpm(value, old) {
  const n = String(value).trim() === '' ? NaN : Number(value);
  return Number.isFinite(n) ? Math.min(240, Math.max(40, Math.round(n))) : old;
}

export class Take {
  constructor(bar = 4) { this.bar = bar; this.notes = []; this.events = []; this.from = 0; this.recording = false; this.options = null; }
  get has() { return this.notes.length > 0; }
  // Whole bars up to the last note's end (at least one).
  length(notes = this.notes) {
    const end = notes.reduce((a, n) => Math.max(a, n.start + n.length), 0);
    return Math.max(1, Math.ceil(end / this.bar - 1e-6)) * this.bar;
  }
  // A new take, or (`append`) more of it. options: { bpm, sampleRate, offsetSeconds }. Returns where recording starts.
  start(append, options) {
    if (!append) this.notes = [];
    this.from = this.notes.length ? this.length() : 0;
    this.events = []; this.options = options; this.recording = true;
    return this.from;
  }
  // The notes, while recording with those played so far (keys still down as long as they are by `beat`).
  all(beat = this.from) {
    if (!this.recording) return this.notes;
    const fresh = notesFromEvents(this.events, { ...this.options, startBeat: this.from, endBeat: Math.max(this.from, beat) });
    return [...this.notes, ...fresh.map((n) => M.newNote(n.start, n.length, n.pitch, Math.fround(n.velocity)))];
  }
  // Ends the recording at `beat`. `grid` > 0: the new notes are quantized to it (what was there before stays as it is).
  stop(beat, grid = 0) {
    if (!this.recording) return;
    const kept = this.notes.length, all = this.all(beat);
    if (grid > 0)
      for (const n of all.slice(kept)) { n.start = Math.max(0, Math.round(n.start / grid) * grid); n.length = Math.max(grid, Math.round(n.length / grid) * grid); }
    this.notes = all; this.events = []; this.recording = false;
  }
  // The sound (a track) with the notes as its one clip.
  withClip(sound) {
    const clip = M.newClip(0, this.length());
    clip.notes = this.notes.map((n) => ({ ...n }));
    return { ...sound, clips: [clip] };
  }
}

// The sound the recorder starts with: that of a track, without what belongs to its place in the song.
export function recorderSound(tr) {
  if (!tr) return M.newTrack();
  const sound = { ...structuredClone({ ...tr, clips: [] }), volumeAuto: [], laneAuto: [], mute: false, autoSlot: -1 };
  if (sound.instrument === M.INSTRUMENT_VST) { sound.instrument = 0; sound.vstId = sound.vstName = sound.vstState = ''; }
  return sound;
}

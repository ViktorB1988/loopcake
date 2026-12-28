// The loop of the Beat builder (the model of Source/BeatMaker.h): hits on a drum loop of a few bars, what is played while it
// runs included. The engine is driven by beat-ui.mjs; no DOM here: tested by web/test_beat.mjs.
import * as M from '../model.mjs';
import { DRUM_PADS } from './drum-kit.mjs';

export const STEP = 0.25;   // a 16th, in beats
const EARLY = STEP * 0.25, FIRST = 36;
export const STARTERS = ['Empty', 'Rock', 'House', 'Hip-hop'];
const f = Math.fround, clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const drumOf = (pitch) => ((pitch - FIRST) % DRUM_PADS + DRUM_PADS) % DRUM_PADS;
// The step a hit belongs to: the one the line is in, or the next one when it was only just too early for that.
const stepOf = (at) => Math.floor((at + EARLY) / STEP);

// hit: { drum, at (as played, beats from the loop's start), velocity, liveFrom (while running: not in the loop's song before
// this, else it would sound twice), kept (of an edited clip: stays where it was), muted, length (0: the usual), tone }
const newHit = (drum, at, velocity, more) => ({ drum, at, velocity, liveFrom: 0, kept: false, muted: false, length: 0, tone: 0, ...more });

export class BeatMaker {
  // `sound`: a drum track (its clips are dropped).
  constructor(sound, { bpm = 120, num = 4, den = 4 } = {}) {
    this.sound = { ...structuredClone({ ...sound, clips: [] }), volumeAuto: [], laneAuto: [], mute: false, autoSlot: -1 };
    this.bpm = bpm; this.num = num; this.den = den; this.bars = 1;
    this.hits = []; this.history = []; this.changes = 0; this.undoPass = -1;
    this.swing = 0; this.loose = 0; this.strength = 1;   // late off-beats 0..1, as played (not snapped) 0..1, loudness 0.4..1.3
  }
  get barBeats() { return this.num * 4 / this.den; }
  get length() { return this.bars * this.barBeats; }
  get steps() { return Math.round(this.length / STEP); }
  get stepsPerBar() { return Math.round(this.barBeats / STEP); }

  // A beat that exists is taken up, `bars` of it.
  load(clip, bars) {
    this.bars = bars;
    for (const n of clip.notes)
      if (n.start >= 0 && n.start < this.length - 1e-6)
        this.hits.push(newHit(drumOf(n.pitch), n.start, n.velocity, { kept: true, muted: n.muted, length: n.length, tone: n.tone || 0 }));
  }
  find(drum, step) { return this.hits.findIndex((h) => h.drum === drum && stepOf(h.at) === step); }
  has(drum, step) { return this.find(drum, step) >= 0; }
  hasDrum(drum) { return this.hits.some((h) => h.drum === drum); }
  get isEmpty() { return !this.hits.length; }
  // How loud a hit sounds (0..1); below 0: there is none.
  velocity(drum, step) { const i = this.find(drum, step); return i < 0 ? -1 : this.noteOf(this.hits[i]).velocity; }
  tone(drum, step) { return this.hits[this.find(drum, step)]?.tone ?? 0; }

  remember() { this.history.push(this.hits.map((h) => ({ ...h }))); this.undoPass = -1; ++this.changes; }
  // Call beginVolume() once, then setVelocity() / setTone() as often as the pointer moves: that is one undo step.
  beginVolume() { this.remember(); }
  setVelocity(drum, step, v) { const h = this.hits[this.find(drum, step)]; if (h) { h.velocity = clamp(v, 0.05, 1) / this.strength; ++this.changes; } }
  setTone(drum, step, tone) { const h = this.hits[this.find(drum, step)]; if (h) { h.tone = tone; ++this.changes; } }
  toggle(drum, step) {
    this.remember();
    const i = this.find(drum, step);
    if (i >= 0) this.hits.splice(i, 1); else this.hits.push(newHit(drum, step * STEP, 0.8));
  }
  // A hit goes to another step and / or drum, keeping how hard and how exactly it was played. One there is replaced.
  move(drum, step, toDrum, toStep) {
    let i = this.find(drum, step);
    if (i < 0 || (drum === toDrum && step === toStep) || toDrum < 0 || toDrum >= DRUM_PADS || toStep < 0 || toStep >= this.steps) return;
    this.remember();
    const h = this.hits[i], old = this.find(toDrum, toStep);
    if (old >= 0) this.hits.splice(old, 1);
    h.drum = toDrum; h.at += (toStep - step) * STEP; h.liveFrom = 0;
  }
  erase(drum) {
    if (!this.hasDrum(drum)) return;
    this.remember();
    this.hits = this.hits.filter((h) => h.drum !== drum);
  }
  // A basic beat to start from (index into STARTERS), in place of what there is.
  starter(k) {
    this.remember();
    this.hits = [];
    const every = (drum, at, velocity) => {
      for (let bar = 0; bar < this.bars; ++bar)
        for (const i of at) if (i < this.stepsPerBar) this.hits.push(newHit(drum, (bar * this.stepsPerBar + i) * STEP, velocity));
    };
    const [kick, snare, clap, closed, open] = [0, 1, 3, 4, 5], evens = [0, 2, 4, 6, 8, 10, 12, 14];
    if (k === 1) { every(kick, [0, 8, 10], 0.85); every(snare, [4, 12], 0.85); every(closed, evens, 0.65); }
    else if (k === 2) { every(kick, [0, 4, 8, 12], 0.9); every(clap, [4, 12], 0.8); every(open, [2, 6, 10, 14], 0.65); }
    else if (k === 3) { every(kick, [0, 7, 10], 0.9); every(snare, [4, 12], 0.85); every(closed, evens, 0.55); }
  }
  // A longer loop repeats what there is; a shorter one keeps its beginning.
  setBars(count) {
    if (count === this.bars) return;
    this.remember();
    const old = this.length, before = this.hits.map((h) => ({ ...h }));
    this.bars = count;
    for (let k = 1; k * old < this.length - 1e-6; ++k) for (const h of before) this.hits.push({ ...h, at: h.at + k * old });
    this.hits = this.hits.filter((h) => stepOf(h.at) < this.steps && h.at < this.length);
  }
  get canUndo() { return !!this.history.length; }
  undo() {
    if (!this.history.length) return;
    this.hits = this.history.pop().map((h) => ({ ...h, liveFrom: 0 }));
    this.undoPass = -1; ++this.changes;
  }
  // knob 0 swing, 1 loose, 2 strength; v 0..1
  setFeel(knob, v) { if (knob === 0) this.swing = v; else if (knob === 1) this.loose = v; else this.strength = 0.4 + 0.9 * v; ++this.changes; }
  feel(knob) { return knob === 0 ? this.swing : knob === 1 ? this.loose : (this.strength - 0.4) / 0.9; }

  startOf(h) {
    if (h.kept) return h.at;
    const s = stepOf(h.at);
    const start = s * STEP + this.loose * (h.at - s * STEP) + (s % 2 !== 0 ? this.swing * STEP * 0.5 : 0);
    return start < 0 ? start + this.length : start;
  }
  noteOf(h) {
    const start = this.startOf(h);
    const n = M.newNote(start, h.length > 0 ? h.length : Math.max(0.0625, Math.min(STEP * 0.8, this.length - start)), FIRST + h.drum, f(clamp(h.velocity * this.strength, 0.05, 1)));
    n.muted = h.muted; n.tone = h.tone;
    return n;
  }
  // The loop as a clip, the notes as they sound. `heardOnly`: without the live hits that are still to come round.
  clip(heardOnly = false) {
    const c = M.newClip(0, this.length);
    c.notes = this.hits.filter((h) => !heardOnly || h.liveFrom <= 0).map((h) => this.noteOf(h)).sort((a, b) => a.start - b.start);
    return c;
  }
  // What the engine plays.
  song() { return { ...M.newSong(), bpm: this.bpm, timeSigNum: this.num, timeSigDen: this.den, tracks: [{ ...this.sound, clips: [this.clip(true)] }] }; }

  // What was played while the loop ran: the engine's events (samplePos, status, d1, d2), the position counting on over the
  // passes. `offsetSeconds`: how late the engine stamped them. True: the loop changed.
  record(events, { sampleRate, offsetSeconds = 0 }) {
    const perBeat = 60 / this.bpm * sampleRate, latency = offsetSeconds * this.bpm / 60, len = this.length;
    let changed = false;
    for (let i = 0; i + 3 < events.length; i += 4) {
      const status = events[i + 1], velocity = events[i + 3];
      if ((status & 0xf0) !== 0x90 || velocity <= 0 || (status & 0x0f) === 15) continue;   // (channel 16: only listened to)
      const beat = Math.max(0, events[i] / perBeat - latency), pass = Math.floor((beat + EARLY) / len);
      if (pass !== this.undoPass) { this.history.push(this.hits.map((h) => ({ ...h }))); this.undoPass = pass; }   // one undo step for each time round
      const h = newHit(drumOf(events[i + 2]), beat - pass * len, velocity / 127);
      h.liveFrom = pass * len + this.startOf(h) + 0.03;
      const old = this.find(h.drum, stepOf(h.at));
      if (old >= 0) this.hits[old] = h; else this.hits.push(h);
      ++this.changes; changed = true;
    }
    return changed;
  }
  // The position counting on over the passes has reached `now`: hits played live join the loop. True: some did.
  due(now) {
    let due = false;
    for (const h of this.hits) if (h.liveFrom > 0 && h.liveFrom <= now) { h.liveFrom = 0; due = true; }
    return due;
  }
  stopped() { for (const h of this.hits) h.liveFrom = 0; this.undoPass = -1; }
}

// The bars the builder shows for a clip (a looped one: its pattern).
export const barsOf = (clip, barBeats) => Math.max(1, Math.ceil((clip.loop > 0 ? clip.loop : clip.length) / barBeats - 1e-6));
export const MAX_EDIT_BARS = 8;   // more would not fit the grid

// The made loop back into the clip it came from: { song } or { error }.
export function putBack(song, t, i, beat) {
  if (!song.tracks[t]?.clips[i]) return { error: 'That clip is not there any more' };
  const s = structuredClone(song), clips = s.tracks[t].clips, c = clips[i], made = beat.clip();
  if (beat.bars !== barsOf(c, M.barBeats(s))) {   // another length was chosen
    if (c.loop > 0) { c.loop = made.length; c.length = Math.max(c.length, made.length); }
    else {
      const [a, b] = M.clampClipExtent(clips, i, c.start, c.start + made.length);
      if (b - a < made.length - 1e-6) return { error: 'There is a clip right behind this one: choose fewer bars' };
      c.length = made.length;
    }
  }
  const room = c.loop > 0 ? c.loop : c.length;
  c.notes = made.notes.filter((n) => n.start < room - 1e-6);
  return { song: s };
}

// The step sequencer's rules without any drawing (port of Source/StepSequencer.cpp): which rows a clip shows and what a cell does.
// A "step" is one column of `unit` beats. The functions that edit take a clip and change it in place (the caller works on a clone).
import * as M from '../model.mjs';
import { drumName } from './drum-kit.mjs';

export const UNITS = [0.125, 0.25, 0.5, 1];
export const UNIT_NAMES = ['1/32', '1/16', '1/8', '1/4'];
export const DRUM_FIRST = 36, DRUM_PADS = 16;
export const DRUM_NAMES = ['Kick', 'Snare', 'Rim', 'Clap', 'Closed Hat', 'Open Hat', 'Low Tom', 'Mid Tom',
  'High Tom', 'Crash', 'Ride', 'Cowbell', '808 Kick', 'Snare 2', 'Conga', 'Shaker'];
export const VELOCITY = { soft: Math.fround(0.45), normal: Math.fround(0.787), loud: 1 };
const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
const EPS = 1e-6;

export const drumIndex = (pitch) => ((pitch - DRUM_FIRST) % DRUM_PADS + DRUM_PADS) % DRUM_PADS;
export const isDrums = (track) => M.INSTRUMENTS[track?.instrument] === 'drums';
export const pitchLabel = (pitch) => NOTE_NAMES[pitch % 12] + (Math.floor(pitch / 12) - 1);

// Pitch classes of the chosen key as a bit mask (0 = no key lock). keyIndex: -1 off, 0..11 major, 12..23 minor.
export function keyMask(keyIndex) {
  if (!(keyIndex >= 0)) return 0;
  const steps = keyIndex >= 12 ? [0, 2, 3, 5, 7, 8, 10] : [0, 2, 4, 5, 7, 9, 11];
  return steps.reduce((mask, s) => mask | (1 << ((keyIndex + s) % 12)), 0);
}

// What the grid shows: one pattern of a looped clip, else the whole clip; without a clip one bar.
export const contentBeats = (song, clip) => (clip ? (clip.loop > 0 ? clip.loop : clip.length) : M.barBeats(song));
export const stepCount = (song, clip, unit) => Math.max(1, Math.ceil(contentBeats(song, clip) / unit - EPS));

// Rows from top to bottom: the drum pads (in the track's order), or pitches C2..C7 of the key plus any pitch the clip uses.
export function buildRows(song, track, clip) {
  if (isDrums(track)) {
    const rows = [];
    for (let slot = DRUM_PADS - 1; slot >= 0; --slot) {
      const pad = track.drumOrder?.length === DRUM_PADS ? track.drumOrder[slot] : slot;
      rows.push({ pitch: DRUM_FIRST + pad, label: drumName(pad), drum: true });
    }
    return rows;
  }
  const mask = keyMask(song.keyLock), pitches = new Set(), end = contentBeats(song, clip);
  for (let p = 36; p <= 96; ++p) if (!mask || (mask >> (p % 12)) & 1) pitches.add(p);
  for (const n of clip?.notes ?? []) if (n.start >= -EPS && n.start < end - EPS) pitches.add(n.pitch);
  return [...pitches].sort((a, b) => b - a).map((pitch) => ({ pitch, label: pitchLabel(pitch), drum: false }));
}

export const onRow = (row, pitch) => (row.drum ? drumIndex(pitch) === drumIndex(row.pitch) : pitch === row.pitch);

// The note that starts in this cell, else a longer one reaching into it, else -1. (A note that ends where the cell begins does
// not count, so steps can sit side by side.)
export function findNote(clip, row, step, unit) {
  if (!clip || !row) return -1;
  const lo = step * unit - unit / 2, hi = step * unit + unit / 2;
  const i = clip.notes.findIndex((n) => onRow(row, n.pitch) && n.start >= lo && n.start < hi);
  return i >= 0 ? i : clip.notes.findIndex((n) => onRow(row, n.pitch) && n.start < lo && n.start + n.length > step * unit + EPS);
}

export function addNote(song, clip, row, step, unit) {
  const start = step * unit, end = contentBeats(song, clip);
  if (start >= end - EPS || findNote(clip, row, step, unit) >= 0) return false;
  let length = Math.min(unit, end - start);
  for (const n of clip.notes) if (n.pitch === row.pitch && n.start > start + EPS) length = Math.min(length, n.start - start);
  clip.notes.push(M.newNote(start, length, row.pitch, VELOCITY.normal));
  return true;
}

// Moves note `index` to another row / step; refused when it would leave the pattern or land on a note of that pitch.
export function moveNote(song, clip, index, row, step, unit) {
  const n = clip.notes[index], start = step * unit, end = contentBeats(song, clip);
  if (!n || step < 0 || start >= end - EPS) return false;
  const length = Math.min(n.length, end - start);
  if (clip.notes.some((o, i) => i !== index && onRow(row, o.pitch) && o.start < start + length - EPS && o.start + o.length > start + EPS)) return false;
  n.pitch = row.pitch; n.start = start; n.length = length;
  return true;
}

// Double click: soft -> normal -> loud -> soft.
export const nextVelocity = (v) => (v < 0.6 ? VELOCITY.normal : v < 0.9 ? VELOCITY.loud : VELOCITY.soft);

export function splitNote(clip, index, parts) {
  const n = clip.notes[index];
  if (!n || n.length / parts < 0.124) return false;
  const length = n.length / parts;
  n.length = length;
  for (let k = 1; k < parts; ++k) clip.notes.push({ ...n, start: n.start + k * length });
  return true;
}

// Moves every step onto a column. Two steps of one pitch never end up on top of each other.
export function quantize(song, clip, unit) {
  const end = contentBeats(song, clip);
  for (const n of clip.notes) {
    n.start = Math.min(Math.max(0, end - unit), Math.max(0, Math.round(n.start / unit) * unit));
    n.length = Math.max(unit, Math.round(n.length / unit) * unit);
  }
  clip.notes.sort((a, b) => a.pitch - b.pitch || a.start - b.start);
  const kept = [];
  for (const n of clip.notes) {
    const last = kept[kept.length - 1];
    if (last && last.pitch === n.pitch) {
      if (Math.abs(last.start - n.start) < EPS) continue;
      last.length = Math.min(last.length, n.start - last.start);
    }
    kept.push(n);
  }
  clip.notes = kept;
}

// One bar longer (+1) or shorter (-1); refused below one bar or when the next clip is in the way. `clips` = the track's clips.
export function changeBars(song, clips, index, delta) {
  const c = clips[index], bar = M.barBeats(song), wanted = Math.max(bar, c.length + bar * delta);
  if (Math.abs(wanted - c.length) < EPS) return false;
  const [start, end] = M.clampClipExtent(clips, index, c.start, c.start + wanted);
  if (end - start < wanted - EPS) return false;
  c.length = wanted;
  return true;
}

// Puts the drum pad of row `from` on row `to` (rows count from the top), shifting the ones in between.
export function movePad(track, from, to) {
  if (from === to || from < 0 || to < 0 || from >= DRUM_PADS || to >= DRUM_PADS) return false;
  const order = track.drumOrder?.length === DRUM_PADS ? [...track.drumOrder] : Array.from({ length: DRUM_PADS }, (_, i) => i);
  const [pad] = order.splice(DRUM_PADS - 1 - from, 1);
  order.splice(DRUM_PADS - 1 - to, 0, pad);
  track.drumOrder = order.every((p, i) => p === i) ? [] : order;
  return true;
}

// The clip shown when none is highlighted: the one under the position line, else the next one, else the last one (-1 = none).
export function defaultClip(clips, head) {
  if (!clips.length) return -1;
  const under = clips.findIndex((c) => head >= c.start && head < c.start + c.length);
  if (under >= 0) return under;
  let next = -1, last = 0;
  clips.forEach((c, i) => {
    if (c.start >= head && (next < 0 || c.start < clips[next].start)) next = i;
    if (c.start > clips[last].start) last = i;
  });
  return next >= 0 ? next : last;
}

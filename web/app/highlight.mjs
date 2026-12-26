// Which notes are lit while the song plays (as TimelineComponent / StepSequencer on the desktop). No DOM.
// `head` is the position as heard (the engine renders ahead of the speakers); arpLevel(track, pitch) comes from the engine.
import * as M from '../model.mjs';

export const ARP_FADE_SECONDS = 0.04;   // engine::Core::arpFadeSeconds

// The position as heard now: `delay` = audio output latency in seconds.
export function heardBeat(position, delay, bpm) {
  const d = Math.min(0.3, Math.max(0, delay || 0)) * bpm / 60;
  return position >= 0 ? Math.max(0, position - d) : position - d;   // (not before the start of the song)
}

// How brightly a note is lit (0..1). With an arpeggiator it lights when the arpeggiator plays it and fades out.
export function noteLevel(song, t, i, pitch, start, length, head, arpLevel) {
  const arp = M.arpAffects(song.tracks[t], i), fade = arp ? ARP_FADE_SECONDS * song.bpm / 60 : 0;
  if (head < start || head >= start + length + fade) return 0;
  return arp ? arpLevel(t, pitch) : 1;
}

// Neither a track nor a clip is selected: the Notes and Steps views are empty then.
export const nothingSelected = (song, armed, sel) => armed < 0 && !sel.some(([t, i]) => song.tracks[t]?.clips[i]);

// Is a clip heard: not muted (itself, its lane or its track) and not silenced by a solo of another track or lane.
export function clipSounds(song, t, i, solo, soloLanes) {
  const tr = song.tracks[t], c = tr?.clips[i];
  if (!c || tr.mute || c.muted || tr.laneSet[c.lane]?.muted) return false;
  if (solo < 0 && !soloLanes.size) return true;
  return solo === t || soloLanes.has(t + ':' + c.lane);
}

// Would this track be heard when its turn comes: not muted or silenced by a solo, and with notes to play.
export function canSound(song, t, solo, soloLanes) {
  const tr = song.tracks[t];
  if (!tr || tr.mute) return false;
  if ((solo >= 0 || soloLanes.size) && solo !== t && ![...soloLanes].some((k) => k.startsWith(t + ':'))) return false;
  return tr.clips.some((c) => !c.muted && c.notes.some((n) => !n.muted));
}

// How strongly track t is sounding right now (0..1): for the pads of a controller.
export function trackActivity(song, t, head, sounds, arpLevel) {
  let level = 0;
  song.tracks[t]?.clips.forEach((c, i) => {
    if (head < c.start || head >= c.start + c.length || !sounds(t, i)) return;
    const arp = M.arpAffects(song.tracks[t], i);
    M.forEachClipNote(c, (start, length, n) => {
      if (n.muted) return;
      if (arp) { level = Math.max(level, noteLevel(song, t, i, n.pitch, start, length, head, arpLevel)); return; }
      const window = Math.min(length, 0.5);
      if (head >= start && head < start + window) level = Math.max(level, 1 - 0.6 * (head - start) / window);   // strongest at the start of the note
    });
  });
  return level;
}

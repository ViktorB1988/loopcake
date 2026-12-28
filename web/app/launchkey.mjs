// Novation Launchkey MK4 (Mini 37) in DAW mode, over Web MIDI: pads as track selectors or step sequencer (lit), knobs for the
// selected track's sound, transport and track buttons. Port of engine/Launchkey.h and Source/MainLaunchkey.cpp. No DOM:
// everything it does to the app goes through `host`, so web/test_launchkey.mjs runs it without a keyboard.
import * as M from '../model.mjs';
import { dbText } from './mixer.mjs';
import * as S from './steps-model.mjs';
import { defaultEnv, hasEnvelope } from './env-model.mjs';
import { newEffect } from './sound-model.mjs';
import { ledColour } from './palette.mjs';
import { drumLibrary, drumName } from './drum-kit.mjs';
import { BEAT_BLUE } from './beat-colour.mjs';

export const PADS = 16, KNOBS = 8, FIRST_KNOB = 21;   // pads 0..7 = top row, 8..15 = bottom row
export const BUTTON = { shift: 63, play: 115, record: 117, padUp: 106, padDown: 107, pageRight: 104, func: 105, trackLeft: 103, trackRight: 102 };
export const LAYOUT = { drum: 1, daw: 2 };
export const stepPadNote = (i) => (i < 8 ? 96 + i : 112 + i - 8);   // DAW layout, channel 1
export const drumPadNote = (i) => [40, 41, 42, 43, 48, 49, 50, 51, 36, 37, 38, 39, 44, 45, 46, 47][i];   // Drum layout, channel 10
export const WHITE = 3, OFF = 0, FAINT = 1, RED = 5;
const GREEN = 21;
const SYSEX = [0xf0, 0x00, 0x20, 0x29, 0x02, 0x13];   // (needs sysex access: full-colour pads and the knobs' screen texts)
const KNOB_NAMES = ['cutoff / tone', 'resonance / decay', 'attack', 'release', 'reverb', 'delay', 'pan', 'volume'];
const DELAY = 1, REVERB = 2;   // EffectType
const f = Math.fround, clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

// The keyboard's second interface: Windows calls it "MIDIIN2 (...)" / "MIDIOUT2 (...)", macOS "... DAW ...".
export const isDawPort = (name) => /launchkey/i.test(name) && /^midi(in|out)2|daw/i.test(name);

export function parse(status, d1, d2 = 0) {
  const type = status & 0xf0, channel = (status & 0x0f) + 1;
  if ((type === 0x90 || type === 0x80) && (channel === 1 || channel === 10)) {
    const down = type === 0x90 && d2 > 0;
    for (let i = 0; i < PADS; ++i) {
      if (channel === 1 && d1 === stepPadNote(i)) return { kind: down ? 'stepPad' : 'stepPadUp', index: i, value: down ? d2 : 0 };
      if (channel === 10 && d1 === drumPadNote(i)) return { kind: down ? 'drumPad' : 'drumPadUp', index: i, value: down ? d2 : 0 };
    }
    return null;
  }
  if (type !== 0xb0) return null;
  // (with the drum pads handed to us the keyboard reports its drum layout as 15, "DAW drum")
  if (channel === 7) return d1 === 29 ? { kind: 'padLayout', index: d2 === 15 ? LAYOUT.drum : d2, value: 0 } : null;
  if (channel === 16 && d1 >= FIRST_KNOB && d1 < FIRST_KNOB + KNOBS) return { kind: 'knob', index: d1 - FIRST_KNOB, value: d2 };
  if (channel === 15) return null;   // knob touched / released
  return Object.values(BUTTON).includes(d1) ? { kind: 'button', index: d1, value: d2 } : null;
}

// The pads' palette entry (sent as velocity) closest to a '#rrggbb' colour.
export function paletteColour(hex) {
  const rgb = (n) => [(n >> 16) & 255, (n >> 8) & 255, n & 255], want = rgb(parseInt(hex.slice(1), 16));
  let best = 5, dist = Infinity;
  for (const [index, c] of [[5, 0xff6161], [9, 0xffb361], [13, 0xffff61], [21, 0x61ff61], [33, 0x61ffe9], [41, 0x61c7ff],
    [45, 0x6161ff], [49, 0xa161ff], [53, 0xff61ff], [57, 0xff61c2]]) {
    const d = rgb(c).reduce((sum, v, i) => sum + (v - want[i]) ** 2, 0);
    if (d < dist) { dist = d; best = index; }
  }
  return best;
}

export const dimmed = (colour) => (colour === OFF ? OFF : colour + 2);   // (the palette's darker shade of a bright colour)
// A step pad: its palette colour and whether it pulses. The playhead's step is white, pulsing red while recording; else
// the track's colour where there is a beat. Every fourth step (1, 5, 9, 13) marks the way: full colour with a beat and a
// faint glow without one; beats on the steps between are dimmer.
export function stepLight(step, count, playhead, recording, hasNote, tint) {
  if (playhead) return recording ? { colour: RED, pulse: true } : { colour: WHITE, pulse: false };
  if (step >= count) return { colour: OFF, pulse: false };
  const marked = step % 4 === 0;
  return { colour: hasNote ? (marked ? tint : dimmed(tint)) : marked ? FAINT : OFF, pulse: false };
}

// The step sequencer's sound is a drum pad (drums) or semitones above middle C. Stays if the clip has beats of it (or
// none at all), else the lowest sound that has one, so beats on screen do not leave all pads dark.
export function soundToShow(notes, sound, drums, clipBeats) {
  let lowest = Infinity;
  for (const n of notes) {
    if (n.start < -1e-9 || n.start >= clipBeats - 1e-9) continue;
    const s = drums ? S.drumIndex(n.pitch) : n.pitch - 60;
    if (s === sound) return sound;
    lowest = Math.min(lowest, s);
  }
  return lowest < Infinity ? lowest : drums && (sound < 0 || sound >= S.DRUM_PADS) ? 0 : sound;
}

const scaled = (hex, k) => '#' + [1, 3, 5].map((a) => Math.round(parseInt(hex.slice(a, a + 2), 16) * k).toString(16).padStart(2, '0')).join('');

export class Launchkey {
  // host: song, armed (-1: no track highlighted), arm(t), toggleArm(t), toggleMute(t), addTrack() (and arms it), locked,
  //   stepsOpen, openSteps, closeSteps, stepsClip ({ t, i } or null), unit, commit(song, key), rowUses and usedPitch (the
  //   row last clicked or edited in the Steps view), showRow(pitch) (highlights it there), selectClip(t, i), position,
  //   latency (audio output delay in seconds), activity(t) (0..1: how strongly a track sounds),
  //   canSound(t) (not muted or soloed away, and has notes), playing, recording,
  //   beat (the Beat builder while it is open, else null), playPad(status, pitch, velocity), selectedClip(t) (-1: none),
  //   togglePlay, stopAndRewind, jumpTo(beat), record, undo, toggleLoop, toggleMetronome, colour(t) ('#rrggbb'), say(text), now()
  constructor(host) {
    this.host = host; this.send = null; this.sysex = null;
    this.shift = false; this.stepsShown = false; this.sound = 0; this.page = 0;
    this.turned = []; this.last = 0; this.layoutSent = -1e9;
    // A highlighted drum track: the pads are its drums, as in the Beat builder. Func held: a pad erases its drum (let go
    // unused, it is the loop button).
    this.funcDown = false; this.funcUsed = false; this.drumsShown = false; this.beatShown = false; this.padPlaying = [];
    this.soundFor = ''; this.rowUses = 0;
    this.forget();
  }
  forget() {
    this.padShown = Array(PADS).fill(-1); this.padRgbShown = Array(PADS).fill(-1); this.knobShown = Array(KNOBS).fill(-1);
    this.screenShown = Array(KNOBS).fill('');   // the three lines each knob's pop-up on the keyboard's screen holds
    this.playShown = this.recordShown = -1;
  }

  connect(send) { this.send = send; this.sysex = null; this.enterDawMode(); }
  // Also called again later: another program that closes (the desktop app, another tab) takes the keyboard out of DAW mode.
  enterDawMode() {
    if (!this.send) return;
    this.shift = false;   // (its release may have gone unheard)
    this.send([0x9f, 0x0c, 0x7f]);   // DAW mode
    this.send([0xb6, 0x54, 1]);      // picking the drum layout on the keyboard is reported to us
    this.sendPopups();
    this.stepsShown = this.host.stepsOpen; this.sendLayout(); this.update();
  }
  // The pop-up of every knob: three lines, shown by the keyboard itself when the knob is turned.
  sendPopups() {
    if (this.sysex) for (let k = 0; k < KNOBS; ++k) this.sysex([...SYSEX, 0x04, FIRST_KNOB + k, 0x62, 0xf7]);
  }
  // Sysex came later (the browser asks separately, and may refuse): until then palette colours only, and no screen texts.
  enableSysex(send) {
    if (!this.send) return;
    this.sysex = send;
    this.sendPopups(); this.forget(); this.update();
  }
  disconnect(leave = true) {
    if (!this.send) return;
    if (leave) try { this.send([0xb6, 0x54, 0]); this.send([0x9f, 0x0c, 0]); } catch { /* unplugged */ }
    this.send = this.sysex = null;
  }
  // Always the DAW layout: in the drum layout the keyboard lights a pressed pad green by itself.
  sendLayout() { this.send([0xb6, 0x1d, LAYOUT.daw]); this.layoutSent = this.host.now(); this.forget(); }

  message(status, d1, d2) {
    const e = parse(status, d1, d2);
    if (!e || !this.send) return;
    if (this.host.beat) return this.beatMessage(e);
    if (e.kind === 'stepPad') {
      if (this.host.stepsOpen) this.toggleStep(e.index);
      else if (this.drumMode() && !this.shift) this.drumPad(e.index, e.value);
      else this.selectTrack(this.firstPadTrack() + e.index);
    }
    else if (e.kind === 'stepPadUp') this.releasePad(e.index);
    else if (e.kind === 'knob') {
      this.turned[e.index] = this.host.now(); this.turn(e.index, e.value / 127);
      // Not sent back to the knob being turned: pan's dead centre would pull it back again and again.
      this.knobShown[e.index] = this.knobPosition(e.index);
    }
    else if (e.kind === 'button') this.press(e.index, e.value > 0);
    // "Drum" picked on the keyboard switches between the step sequencer and the track pads.
    else if (e.kind === 'padLayout' && e.index === LAYOUT.drum && this.host.now() - this.layoutSent > 500) {
      this.host.stepsOpen ? this.host.closeSteps() : this.host.openSteps();
      this.stepsShown = this.host.stepsOpen; this.page = 0; this.sendLayout();
    }
    this.update();
  }

  drumMode() { return !this.host.stepsOpen && this.host.armed >= 0 && !!this.track() && S.isDrums(this.track()); }
  drumPad(pad, velocity) {
    const drum = drumLibrary.drumAt(pad);
    if (this.funcDown) { this.funcUsed = true; return this.eraseDrum(drum); }
    this.releasePad(pad);
    this.padPlaying[pad] = S.DRUM_FIRST + drum;
    this.host.playPad(0x90, this.padPlaying[pad], Math.max(1, Math.min(127, velocity)));
  }
  releasePad(pad) {
    if (this.padPlaying[pad]) this.host.playPad(0x80, this.padPlaying[pad], 0);
    this.padPlaying[pad] = 0;
  }
  // The clip of the drum track the pads go by: the one playing; stopped, the highlighted one, else the one at the position line.
  drumClip() {
    const h = this.host, t = h.armed, clips = h.song.tracks[t]?.clips ?? [];
    if (!h.playing) { const i = h.selectedClip(t); if (clips[i]) return i; }
    for (let i = clips.length; --i >= 0;) if (h.position >= clips[i].start && h.position < clips[i].start + clips[i].length) return i;
    return -1;
  }
  eraseDrum(drum) {
    const h = this.host, t = h.armed, i = this.drumClip();
    if (h.locked) return h.say('Launchkey: nothing can be erased while recording');
    if (i < 0) return h.say('Launchkey: no clip to erase from');
    const song = structuredClone(h.song), clip = song.tracks[t].clips[i], before = clip.notes.length;
    clip.notes = clip.notes.filter((n) => S.drumIndex(n.pitch) !== drum);
    if (clip.notes.length === before) return;
    h.commit(song, null);
    h.say(`Launchkey: ${drumName(drum)} erased`);
  }
  // White when the drum sounds, the track's colour when the clip has it (red while Func is held: these can be erased),
  // else a faint glow.
  drumColour(pad, tint) {
    const h = this.host, drum = drumLibrary.drumAt(pad), shown = this.drumClip(), now = h.position;
    let used = false, sounding = this.padPlaying.includes(S.DRUM_FIRST + drum);
    h.song.tracks[h.armed].clips.forEach((c, i) => {
      if (shown >= 0 && i !== shown) return;
      M.forEachClipNote(c, (start, length, n) => {
        if (S.drumIndex(n.pitch) !== drum) return;
        used = true;
        if (h.playing && !c.muted && !n.muted && now >= start && now < start + 0.2) sounding = true;
      });
    });
    return sounding ? WHITE : used ? (this.funcDown ? RED : tint) : FAINT;
  }

  // While the Beat builder is open the pads are its drums, knobs 1-3 its swing, feel and strength.
  beatMessage(e) {
    const beat = this.host.beat;
    if (e.kind === 'stepPad' || e.kind === 'drumPad') beat.pad(e.index, e.value / 127);
    else if (e.kind === 'knob' && e.index < 3) { beat.setFeel(e.index, e.value / 127); this.knobShown[e.index] = e.value; }
    else if (e.kind === 'button') {
      if (e.index === BUTTON.shift) this.shift = e.value > 0;
      else if (e.index === BUTTON.func) beat.eraseHeld = e.value > 0;
      else if (e.value > 0 && e.index === BUTTON.play) beat.togglePlay();
      else if (e.value > 0 && e.index === BUTTON.record && this.shift) beat.undo();
    } else if (e.kind === 'padLayout' && e.index === LAYOUT.drum && this.host.now() - this.layoutSent > 500) this.sendLayout();   // the pads stay ours to light
    this.update();
  }
  // The pads in the Beat builder: white when the drum sounds, its colour with hits in the loop (red while Func is held:
  // these can be erased), else a faint glow. The drum being edited pulses.
  updateBeat(beat) {
    const send = this.send, tint = paletteColour(BEAT_BLUE);
    for (let i = 0; i < PADS; ++i) {
      const drum = drumLibrary.drumAt(i), edited = drum === beat.editedDrum, sounding = beat.sounding(drum);
      const colour = sounding ? WHITE : edited ? tint : beat.beat.hasDrum(drum) ? (beat.eraseHeld ? RED : tint) : FAINT, pulse = edited && !sounding;
      const look = colour + (pulse ? 256 : 0);
      if (look !== this.padShown[i]) { this.padShown[i] = look; this.padRgbShown[i] = -1; send([pulse ? 0x92 : 0x90, stepPadNote(i), colour]); }
    }
    ['swing', 'feel', 'strength'].forEach((name, k) => {
      const feel = beat.beat.feel(k), v = clamp(Math.round(feel * 127), 0, 127);
      if (v !== this.knobShown[k]) { this.knobShown[k] = v; send([0xbf, FIRST_KNOB + k, v]); }
      const value = `${Math.round((k === 2 ? beat.beat.strength : feel) * 100)} %`;
      this.screen(k, ['Beat builder', name, value]);
    });
    const playing = beat.playing ? GREEN : OFF;
    if (playing !== this.playShown) send([0xb0, BUTTON.play, (this.playShown = playing)]);
  }

  // The track the knobs and steps work on: the highlighted one, else (none is highlighted) the one that was last.
  index() { return this.host.armed >= 0 ? this.host.armed : Math.min(this.last, this.host.song.tracks.length - 1); }
  // With the Steps view closed every pad stands for a track (16 at a time: the block with the selected one).
  firstPadTrack() { return Math.floor(Math.max(0, this.index()) / PADS) * PADS; }
  // A press on a track pad: mutes / unmutes while the song plays; else selects the track, or deselects the selected one.
  // A dark pad adds a track.
  selectTrack(t) {
    const h = this.host;
    if (t >= h.song.tracks.length) { if (!h.locked) h.addTrack(); }
    else if (h.playing) h.toggleMute(t);
    else if (t === h.armed) h.toggleArm(t);   // no track is highlighted any more
    else h.arm(t);
    this.page = 0; this.forget();
  }

  track() { return this.host.song.tracks[this.index()]; }
  stepPitch() { return S.isDrums(this.track()) ? S.DRUM_FIRST + S.drumIndex(S.DRUM_FIRST + this.sound) : clamp(60 + this.sound, 0, 127); }
  row() { return { pitch: this.stepPitch(), drum: S.isDrums(this.track()) }; }
  // The clip the step sequencer shows (null = none).
  clip() {
    const at = this.host.stepsOpen ? this.host.stepsClip : null;
    return at && at.t === this.index() ? this.host.song.tracks[at.t]?.clips[at.i] ?? null : null;
  }
  steps() { const c = this.clip(); return c ? S.stepCount(this.host.song, c, this.host.unit) : PADS; }

  changeTrack(by) {
    const n = this.host.song.tracks.length;
    if (n > 0) this.host.arm(clamp(this.index() + by, 0, n - 1));
    this.page = 0; this.forget();
  }
  changeSound(by) {
    const drums = S.isDrums(this.track());
    this.sound = drums ? S.drumIndex(S.DRUM_FIRST + this.sound + by) : clamp(this.sound + by, -48, 48);
    const pitch = this.stepPitch();
    this.host.say('Launchkey: steps of ' + (drums ? drumName(S.drumIndex(pitch)) : S.pitchLabel(pitch)));
  }

  press(button, down) {
    if (button === BUTTON.shift) { this.shift = down; return; }
    if (button === BUTTON.func && (this.funcDown || (down && this.drumMode()))) {
      if (down) this.funcUsed = false;
      this.funcDown = down;
      if (down || this.funcUsed) return;
      down = true;   // let go without a pad: what the button does otherwise
    }
    if (!down) return;
    const h = this.host;
    if (button === BUTTON.play) this.shift ? h.stopAndRewind() : h.togglePlay();
    else if (button === BUTTON.record) this.shift ? h.undo() : h.record();
    else if (button === BUTTON.func) this.shift ? h.toggleMetronome() : h.toggleLoop();
    // Up / down jump to the very start / end; with Shift they step through the sounds (Steps view) or the tracks.
    else if (button === BUTTON.padUp) !this.shift ? h.jumpTo(0) : h.stepsOpen ? this.changeSound(1) : this.changeTrack(-1);
    else if (button === BUTTON.padDown) !this.shift ? h.jumpTo(this.songEnd()) : h.stepsOpen ? this.changeSound(-1) : this.changeTrack(1);
    else if (button === BUTTON.trackLeft) this.changeTrack(-1);
    else if (button === BUTTON.trackRight) this.changeTrack(1);
    else if (button === BUTTON.pageRight && h.stepsOpen) {
      this.page = (this.page + 1) % Math.max(1, Math.ceil(this.steps() / PADS));
      h.say(`Launchkey: steps ${this.page * PADS + 1} to ${(this.page + 1) * PADS}`);
    }
  }

  // The end of the last clip of the song.
  songEnd() { return Math.max(0, ...this.host.song.tracks.flatMap((t) => t.clips.map((c) => c.start + c.length))); }

  toggleStep(pad) {
    const h = this.host, t = this.index();
    if (!h.stepsOpen || h.locked || !this.track()) return;
    const song = structuredClone(h.song), clips = song.tracks[t].clips, step = this.page * PADS + pad;
    let i = this.clip() ? h.stepsClip.i : -1, made = false;
    if (i < 0) {   // nothing to write into yet: a one-bar clip
      const bar = M.barBeats(song), start = M.freeClipStart(clips, Math.floor(h.position / bar) * bar, bar, -1, true, 0);
      this.page = 0; made = true;
      i = clips.push(M.newClip(start, bar)) - 1;
    }
    const at = made ? pad : step, found = S.findNote(clips[i], this.row(), at, h.unit);
    if (found >= 0) clips[i].notes.splice(found, 1);
    else if (!S.addNote(song, clips[i], this.row(), at, h.unit)) return;   // (beyond the end of the clip)
    h.commit(song, null);
    if (made) h.selectClip(t, i);
  }

  // Knobs: cutoff, resonance, attack, release, reverb, delay, pan, volume of the selected track.
  turn(knob, v) {
    const h = this.host, t = this.index(), tr = this.track();
    if (!tr || h.locked) return;
    if ((knob === 2 || knob === 3) && !hasEnvelope(tr.instrument)) return h.say('Launchkey: this instrument has no attack or release');
    const type = knob === 4 ? REVERB : DELAY;
    if ((knob === 4 || knob === 5) && !tr.effects.some((e) => e.type === type) && (v <= 0 || tr.effects.length >= M.MAX_EFFECTS)) return;
    const r = M.changeTrack(h.song, t, (x) => {
      if (knob === 0) x.cutoff = f(v);
      else if (knob === 1) x.resonance = f(v);
      else if (knob === 6) x.pan = Math.abs(v - 0.5) < 0.03 ? 0 : f(v * 2 - 1);
      else if (knob === 7) x.volume = f(M.faderToGain(v));
      else if (knob === 2 || knob === 3) {
        x.env = x.env.custom ? { ...x.env } : { ...defaultEnv(x.instrument, x.resonance), custom: true };
        if (knob === 2) x.env.attack = f(0.001 + 5 * v * v); else x.env.release = f(0.005 + 8 * v * v);
      } else {
        const found = x.effects.findIndex((e) => e.type === type), slot = found < 0 ? newEffect(type) : structuredClone(x.effects[found]);
        slot.p[2] = f(v); slot.bypass = false;   // the mix
        x.effects = found < 0 ? [...x.effects, slot] : x.effects.map((e, i) => (i === found ? slot : e));
      }
    });
    if (r) h.commit(r.song, `launchkey-${t}-${knob}`);
    const value = knob === 7 ? dbText(M.faderToGain(v)) : `${Math.round(v * 100)} %`;   // the volume knob reads in decibels
    h.say(`Launchkey: ${KNOB_NAMES[knob]}  ${value}`);
  }

  // Where a knob stands for the selected track, so that turning it does not jump (-1 = leave it).
  knobPosition(knob) {
    const tr = this.track();
    if (!tr) return -1;
    const env = tr.env.custom ? tr.env : defaultEnv(tr.instrument, tr.resonance);
    const mix = (type) => tr.effects.find((e) => e.type === type && !e.bypass)?.p[2] ?? 0;
    const v = [() => tr.cutoff, () => tr.resonance, () => Math.sqrt(Math.max(0, env.attack - 0.001) / 5), () => Math.sqrt(Math.max(0, env.release - 0.005) / 8),
      () => mix(REVERB), () => mix(DELAY), () => (tr.pan + 1) / 2, () => M.gainToFader(tr.volume)][knob]();
    return clamp(Math.round(v * 127), 0, 127);
  }

  // What a knob changes and where it stands now.
  knobValueText(knob) {
    const tr = this.track();
    if ((knob === 2 || knob === 3) && !hasEnvelope(tr.instrument)) return 'not available';
    if (knob === 7) return dbText(tr.volume);
    if (knob === 6) { const pan = Math.round(tr.pan * 100); return pan === 0 ? 'centre' : (pan < 0 ? 'left ' : 'right ') + Math.abs(pan) + ' %'; }
    return Math.round(this.knobPosition(knob) * 100 / 127) + ' %';
  }
  // The knobs' pop-ups: track name, parameter, value (the screen knows plain ASCII only, 16 characters a line).
  updateScreen() {
    const tr = this.track();
    if (!this.sysex || !tr) return;
    KNOB_NAMES.forEach((name, k) => this.screen(k, [tr.name, name[0].toUpperCase() + name.slice(1), this.knobValueText(k)]));
  }
  screen(k, lines) {
    const all = lines.join('\n');
    if (!this.sysex || all === this.screenShown[k]) return;
    this.screenShown[k] = all;
    lines.forEach((text, line) => this.sysex([...SYSEX, 0x06, FIRST_KNOB + k, line,
      ...Array.from(text).slice(0, 16).map((c) => { const n = c.codePointAt(0); return n >= 32 && n <= 126 ? n : 63; }), 0xf7]));
  }

  // Called on a timer and after every message: follow the view, and send whatever changed (pad colours, knobs, buttons).
  update() {
    const h = this.host, send = this.send;
    if (!send) return;
    if (!!h.beat !== this.beatShown) { this.beatShown = !!h.beat; this.funcDown = false; this.forget(); }
    if (h.beat) return this.updateBeat(h.beat);
    if (h.armed >= 0) this.last = h.armed;
    if (this.stepsShown !== h.stepsOpen) { this.stepsShown = h.stepsOpen; this.page = 0; this.sendLayout(); }   // switched in the app

    const t = this.index(), tint = this.track() ? paletteColour(h.colour(t)) : OFF, clip = this.clip(), count = this.steps();
    // Another track, instrument or clip: if the pads' sound has no beat there, move to one that has.
    const key = clip ? `${t}:${h.stepsClip.i}:${this.track().instrument}` : this.soundFor;
    if (key !== this.soundFor) {
      this.soundFor = key;
      this.sound = soundToShow(clip.notes, this.sound, S.isDrums(this.track()), S.contentBeats(h.song, clip));
    }
    // A row clicked or edited on screen: the pads show that sound.
    if (this.rowUses !== h.rowUses) {
      this.rowUses = h.rowUses;
      this.sound = S.isDrums(this.track()) ? S.drumIndex(h.usedPitch) : clamp(h.usedPitch - 60, -48, 48);
    }
    if (this.stepsShown && this.track()) h.showRow(this.stepPitch());
    this.page = clamp(this.page, 0, Math.floor((count - 1) / PADS));
    // The playhead's step: while playing, and while recording (step recording stands still on the next step).
    const rolling = h.playing, armed = h.recording;
    // Like the position line, the pads wait for the sound to reach the speakers.
    const delay = rolling ? clamp(h.latency || 0, 0, 0.3) : 0, now = h.position - delay * h.song.bpm / 60;
    let playStep = -1;
    if (clip && (rolling || armed)) {
      const pos = now - clip.start;
      if (pos >= -1e-9 && pos < clip.length) playStep = Math.floor((Math.max(pos, 0) % S.contentBeats(h.song, clip)) / h.unit + 1e-6);
    } else if (!clip && armed && now >= 0) playStep = Math.floor((now % M.barBeats(h.song)) / h.unit + 1e-6);   // no clip yet: the position in the bar
    // A slow, even swell from 0 to 1 and back every two seconds, whatever the tempo (in steps, to send less).
    const breath = Math.round((0.5 - 0.5 * Math.cos(2 * Math.PI * h.now() / 2000)) * 8) / 8;

    const drums = this.drumMode() && !this.shift;   // (Shift shows the track pads again)
    if (drums !== this.drumsShown) {
      this.drumsShown = drums;
      this.padShown.fill(-1); this.padRgbShown.fill(-1);
      if (drums) h.say('Launchkey: the pads play the drums (Shift + pad: pick a track)');
    }

    for (let i = 0; i < PADS; ++i) {
      let light = { colour: OFF, pulse: false }, full = null;   // full: the exact colour of a track pad
      const step = this.page * PADS + i, k = this.firstPadTrack() + i, tr = h.song.tracks[k];
      if (this.stepsShown) light = stepLight(step, count, step === playStep, armed, !!clip && step < count && S.findNote(clip, this.row(), step, h.unit) >= 0, tint);
      else if (drums) light.colour = this.drumColour(i, tint);
      else if (tr) {
        // One pad per track in its colour: the selected one bright, the others faint, muted ones grey.
        // While playing, every track that can be heard breathes slowly and evenly, and pulses more with its notes.
        const selected = h.armed === k, activity = Math.round(h.activity(k) * 6) / 6;
        const own = paletteColour(h.colour(k));
        light.colour = tr.mute ? FAINT : selected ? own : dimmed(own);
        if (tr.mute) full = selected ? '#787878' : '#161616';
        else {
          let bright = selected ? 1 : 0.05;
          if (rolling && h.canSound(k)) bright = selected ? 0.45 + 0.15 * breath + 0.4 * activity : 0.04 + 0.07 * breath + 0.22 * activity;
          full = scaled(ledColour(Math.max(0, tr.colour)), bright);
        }
      }
      const look = light.colour + (light.pulse ? 256 : 0);
      if (look !== this.padShown[i]) {
        this.padShown[i] = look; this.padRgbShown[i] = -1;
        send([light.pulse ? 0x92 : 0x90, stepPadNote(i), light.colour]);   // (the channel: 1 steady, 3 pulsing)
      }
      // Full-colour LED (7 bits each), sent after the palette colour, which stays on a keyboard that does not take this message.
      if (full && this.sysex && full !== this.padRgbShown[i]) {
        this.padRgbShown[i] = full;
        this.sysex([...SYSEX, 0x01, 0x43, stepPadNote(i), ...[1, 3, 5].map((a) => parseInt(full.slice(a, a + 2), 16) >> 1), 0xf7]);
      }
    }
    for (let k = 0; k < KNOBS; ++k) {
      if (h.now() - (this.turned[k] ?? -1e9) < 500) continue;   // not while it is being turned
      const v = this.knobPosition(k);
      if (v >= 0 && v !== this.knobShown[k]) { this.knobShown[k] = v; send([0xbf, FIRST_KNOB + k, v]); }
    }
    this.updateScreen();
    const playing = h.playing ? GREEN : OFF, recording = h.recording ? RED : OFF;
    if (playing !== this.playShown) send([0xb0, BUTTON.play, (this.playShown = playing)]);
    if (recording !== this.recordShown) send([0xb0, BUTTON.record, (this.recordShown = recording)]);
  }
}

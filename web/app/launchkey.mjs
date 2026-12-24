// Novation Launchkey MK4 (Mini 37) in DAW mode, over Web MIDI: pads as drum pads or step sequencer (lit), knobs for the
// selected track's sound, transport and track buttons. Port of engine/Launchkey.h and Source/MainLaunchkey.cpp. No DOM:
// everything it does to the app goes through `host`, so web/test_launchkey.mjs runs it without a keyboard.
import * as M from '../model.mjs';
import * as S from './steps-model.mjs';
import { defaultEnv, hasEnvelope } from './env-model.mjs';
import { newEffect } from './sound-model.mjs';

export const PADS = 16, KNOBS = 8, FIRST_KNOB = 21;   // pads 0..7 = top row, 8..15 = bottom row
export const BUTTON = { shift: 63, play: 115, record: 117, padUp: 106, padDown: 107, pageRight: 104, func: 105, trackLeft: 103, trackRight: 102 };
export const LAYOUT = { drum: 1, daw: 2 };
export const stepPadNote = (i) => (i < 8 ? 96 + i : 112 + i - 8);   // DAW layout, channel 1
export const drumPadNote = (i) => [40, 41, 42, 43, 48, 49, 50, 51, 36, 37, 38, 39, 44, 45, 46, 47][i];   // Drum layout, channel 10
const WHITE = 3, OFF = 0, GREEN = 21, RED = 5;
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
      if (channel === 1 && d1 === stepPadNote(i)) return down ? { kind: 'stepPad', index: i, value: d2 } : null;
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

export class Launchkey {
  // host: song, armed, arm(t), locked, stepsOpen, openSteps, closeSteps, stepsClip ({ t, i } or null), unit, commit(song, key),
  //   rowUses and usedPitch (the row last clicked or edited in the Steps view), showRow(pitch) (highlights it there),
  //   selectClip(t, i), position, playing, recording, togglePlay, stopAndRewind, record, undo, toggleLoop, toggleMetronome,
  //   pad(pitch, on, velocity), colour(t) ('#rrggbb'), say(text), now()
  constructor(host) {
    this.host = host; this.send = null;
    this.shift = false; this.stepsShown = false; this.sound = 0; this.page = 0;
    this.held = new Set(); this.turned = [];
    this.soundFor = ''; this.rowUses = 0;
    this.forget();
  }
  forget() { this.padShown = Array(PADS).fill(-1); this.knobShown = Array(KNOBS).fill(-1); this.playShown = this.recordShown = -1; }

  connect(send) {
    this.send = send; this.shift = false; this.forget();
    send([0x9f, 0x0c, 0x7f]);   // DAW mode
    send([0xb6, 0x54, 1]);      // the drum pads report to us too, and we colour them
    this.stepsShown = this.host.stepsOpen; this.sendLayout(); this.update();
  }
  disconnect(leave = true) {
    if (!this.send) return;
    for (const i of this.held) this.host.pad(drumPadNote(i), false, 0);
    this.held.clear();
    if (leave) try { this.send([0xb6, 0x54, 0]); this.send([0x9f, 0x0c, 0]); } catch { /* unplugged */ }
    this.send = null;
  }
  sendLayout() { this.send([0xb6, 0x1d, this.stepsShown ? LAYOUT.daw : LAYOUT.drum]); this.forget(); }

  message(status, d1, d2) {
    const e = parse(status, d1, d2);
    if (!e || !this.send) return;
    if (e.kind === 'drumPad') { this.held.add(e.index); this.host.pad(drumPadNote(e.index), true, e.value); }
    else if (e.kind === 'drumPadUp') { this.held.delete(e.index); this.host.pad(drumPadNote(e.index), false, 0); }
    else if (e.kind === 'stepPad') this.toggleStep(e.index);
    else if (e.kind === 'knob') {
      this.turned[e.index] = this.host.now(); this.turn(e.index, e.value / 127);
      // Not sent back to the knob being turned: pan's dead centre would pull it back again and again.
      this.knobShown[e.index] = this.knobPosition(e.index);
    }
    else if (e.kind === 'button') this.press(e.index, e.value > 0);
    else if (e.kind === 'padLayout') {   // switched on the keyboard: the app follows
      if (e.index === LAYOUT.daw && !this.host.stepsOpen) { this.stepsShown = true; this.host.openSteps(); this.forget(); }
      else if (e.index === LAYOUT.drum && this.host.stepsOpen) { this.stepsShown = false; this.host.closeSteps(); this.forget(); }
    }
    this.update();
  }

  track() { return this.host.song.tracks[this.host.armed]; }
  stepPitch() { return S.isDrums(this.track()) ? S.DRUM_FIRST + S.drumIndex(S.DRUM_FIRST + this.sound) : clamp(60 + this.sound, 0, 127); }
  row() { return { pitch: this.stepPitch(), drum: S.isDrums(this.track()) }; }
  // The clip the step sequencer shows (null = none).
  clip() {
    const at = this.host.stepsOpen ? this.host.stepsClip : null;
    return at && at.t === this.host.armed ? this.host.song.tracks[at.t]?.clips[at.i] ?? null : null;
  }
  steps() { const c = this.clip(); return c ? S.stepCount(this.host.song, c, this.host.unit) : PADS; }

  changeTrack(by) {
    const n = this.host.song.tracks.length;
    if (n > 0) this.host.arm(clamp(this.host.armed + by, 0, n - 1));
    this.page = 0; this.forget();
  }
  changeSound(by) {
    const drums = S.isDrums(this.track());
    this.sound = drums ? S.drumIndex(S.DRUM_FIRST + this.sound + by) : clamp(this.sound + by, -48, 48);
    const pitch = this.stepPitch();
    this.host.say('Launchkey: steps of ' + (drums ? S.DRUM_NAMES[S.drumIndex(pitch)] : S.pitchLabel(pitch)));
  }

  press(button, down) {
    if (button === BUTTON.shift) { this.shift = down; return; }
    if (!down) return;
    const h = this.host;
    if (button === BUTTON.play) this.shift ? h.stopAndRewind() : h.togglePlay();
    else if (button === BUTTON.record) this.shift ? h.undo() : h.record();
    else if (button === BUTTON.func) this.shift ? h.toggleMetronome() : h.toggleLoop();
    else if (button === BUTTON.padUp) h.stepsOpen && !this.shift ? this.changeSound(1) : this.changeTrack(-1);
    else if (button === BUTTON.padDown) h.stepsOpen && !this.shift ? this.changeSound(-1) : this.changeTrack(1);
    else if (button === BUTTON.trackLeft) this.changeTrack(-1);
    else if (button === BUTTON.trackRight) this.changeTrack(1);
    else if (button === BUTTON.pageRight && h.stepsOpen) {
      this.page = (this.page + 1) % Math.max(1, Math.ceil(this.steps() / PADS));
      h.say(`Launchkey: steps ${this.page * PADS + 1} to ${(this.page + 1) * PADS}`);
    }
  }

  toggleStep(pad) {
    const h = this.host, t = h.armed;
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
    const h = this.host, t = h.armed, tr = this.track();
    if (!tr || h.locked) return;
    if ((knob === 2 || knob === 3) && !hasEnvelope(tr.instrument)) return h.say('Launchkey: this instrument has no attack or release');
    const type = knob === 4 ? REVERB : DELAY;
    if ((knob === 4 || knob === 5) && !tr.effects.some((e) => e.type === type) && (v <= 0 || tr.effects.length >= M.MAX_EFFECTS)) return;
    const r = M.changeTrack(h.song, t, (x) => {
      if (knob === 0) x.cutoff = f(v);
      else if (knob === 1) x.resonance = f(v);
      else if (knob === 6) x.pan = Math.abs(v - 0.5) < 0.03 ? 0 : f(v * 2 - 1);
      else if (knob === 7) x.volume = f(v);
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
    h.say(`Launchkey: ${KNOB_NAMES[knob]}  ${Math.round(v * 100)} %`);
  }

  // Where a knob stands for the selected track, so that turning it does not jump (-1 = leave it).
  knobPosition(knob) {
    const tr = this.track();
    if (!tr) return -1;
    const env = tr.env.custom ? tr.env : defaultEnv(tr.instrument, tr.resonance);
    const mix = (type) => tr.effects.find((e) => e.type === type && !e.bypass)?.p[2] ?? 0;
    const v = [() => tr.cutoff, () => tr.resonance, () => Math.sqrt(Math.max(0, env.attack - 0.001) / 5), () => Math.sqrt(Math.max(0, env.release - 0.005) / 8),
      () => mix(REVERB), () => mix(DELAY), () => (tr.pan + 1) / 2, () => tr.volume][knob]();
    return clamp(Math.round(v * 127), 0, 127);
  }

  // Called on a timer and after every message: follow the view, and send whatever changed (pad colours, knobs, buttons).
  update() {
    const h = this.host, send = this.send;
    if (!send) return;
    if (this.stepsShown !== h.stepsOpen) { this.stepsShown = h.stepsOpen; this.page = 0; this.sendLayout(); }   // switched in the app

    const tint = this.track() ? paletteColour(h.colour(h.armed)) : OFF, clip = this.clip(), count = this.steps();
    // Another track, instrument or clip: if the pads' sound has no beat there, move to one that has.
    const key = clip ? `${h.armed}:${h.stepsClip.i}:${this.track().instrument}` : this.soundFor;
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
    let playStep = -1;
    if (clip && h.playing) {
      const pos = h.position - clip.start;
      if (pos >= 0 && pos < clip.length) playStep = Math.floor((pos % S.contentBeats(h.song, clip)) / h.unit);
    }
    for (let i = 0; i < PADS; ++i) {
      const step = this.page * PADS + i;
      const colour = !this.stepsShown ? (this.held.has(i) ? WHITE : tint)
        : step === playStep ? WHITE : clip && step < count && S.findNote(clip, this.row(), step, h.unit) >= 0 ? tint : OFF;
      if (colour === this.padShown[i]) continue;
      this.padShown[i] = colour;
      send(this.stepsShown ? [0x90, stepPadNote(i), colour] : [0x99, drumPadNote(i), colour]);
    }
    for (let k = 0; k < KNOBS; ++k) {
      if (h.now() - (this.turned[k] ?? -1e9) < 500) continue;   // not while it is being turned
      const v = this.knobPosition(k);
      if (v >= 0 && v !== this.knobShown[k]) { this.knobShown[k] = v; send([0xbf, FIRST_KNOB + k, v]); }
    }
    const playing = h.playing ? GREEN : OFF, recording = h.recording ? RED : OFF;
    if (playing !== this.playShown) send([0xb0, BUTTON.play, (this.playShown = playing)]);
    if (recording !== this.recordShown) send([0xb0, BUTTON.record, (this.recordShown = recording)]);
  }
}

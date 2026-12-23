// Step recording (MainRecording.cpp): notes are entered one grid column at a time without the transport running. Several
// keys held together make a chord; when all are up the highlight moves on. Space leaves a rest, Backspace takes back.
import * as M from '../model.mjs';

const EPS = 1e-6;

export class StepRecord {
  // host: { song(), commit(song, mergeKey), position(), seek(beat), target() -> { t, i } (i < 0: no clip yet), setTarget(t, i), grid() }
  constructor(host) { this.host = host; this.on = false; this.held = new Set(); this.pending = false; this.session = 0; }

  clip() { const { t, i } = this.host.target(); return this.host.song().tracks[t]?.clips[i] ?? null; }
  length(c) { return c.loop > 0 ? c.loop : c.length; }

  start() {
    const { t, i } = this.host.target(), song = this.host.song();
    if (!song.tracks[t]) return false;
    ++this.session; this.held.clear(); this.pending = false; this.on = true;
    const old = song.tracks[t].clips[i];
    // A clip that already has steps stays as it is: an empty copy of its size goes on a new take lane.
    if (old && old.notes.length) {
      let at = -1;
      const r = M.changeTrack(song, t, (tr) => {
        const fresh = M.newClip(old.start, old.length);
        fresh.loop = old.loop; fresh.lane = M.newTakeLane(tr);
        tr.clips.push(fresh); tr.collapsed = false; at = tr.clips.length - 1;
      });
      this.host.commit(r.song, null); this.host.setTarget(t, at); this.host.seek(old.start);
    }
    const c = this.clip(), pos = this.host.position();
    if (c && (pos < c.start - EPS || pos >= c.start + c.length - EPS)) this.host.seek(c.start);
    return true;
  }
  stop() { this.on = false; this.held.clear(); this.pending = false; }

  // A clip for the first note: one bar, from the bar of the position line (or behind the clips that are there).
  createClip() {
    const { t } = this.host.target(), song = this.host.song(), bar = M.barBeats(song);
    let at = -1, start = 0;
    const r = M.changeTrack(song, t, (tr) => {
      start = M.freeClipStart(tr.clips, Math.floor(this.host.position() / bar) * bar, bar, -1, true, 0);
      tr.clips.push(M.newClip(start, bar)); at = tr.clips.length - 1;
    });
    this.host.commit(r.song, null); this.host.setTarget(t, at); this.host.seek(start);
    return this.clip();
  }

  noteOn(pitch, velocity) {
    if (!this.on) return;
    const c = this.clip() ?? (this.host.song().tracks[this.host.target().t] ? this.createClip() : null);
    if (!c) return;
    const g = this.host.grid(), step = Math.max(0, Math.round((this.host.position() - c.start) / g)), start = step * g;
    if (start >= this.length(c) - EPS) return;
    this.held.add(pitch); this.pending = true;
    if (c.notes.some((n) => n.pitch === pitch && Math.abs(n.start - start) < 0.01)) return;
    const { t, i } = this.host.target();
    const r = M.changeTrack(this.host.song(), t, (tr) => {
      tr.clips[i].notes.push(M.newNote(start, Math.min(g, this.length(c) - start), pitch, Math.fround(Math.min(1, Math.max(0.05, velocity)))));
    });
    this.host.commit(r.song, `step${this.session}-${i}-${step}`);   // one column is one undo step
  }
  noteOff(pitch) {
    if (!this.on) return;
    this.held.delete(pitch);
    if (!this.held.size && this.pending) { this.pending = false; this.advance(1); }
  }

  advance(steps) {
    const g = this.host.grid(), c = this.clip();
    if (!c) return this.host.seek(Math.max(0, this.host.position() + g * steps));
    const step = Math.round((this.host.position() - c.start) / g) + steps;
    if (step * g >= this.length(c) - EPS) {
      if (c.loop > 0) return;   // a looped pattern has a fixed size
      // The clip is full: one more bar if the next clip is not in the way.
      const { t, i } = this.host.target(), bar = M.barBeats(this.host.song());
      const [start, end] = M.clampClipExtent(this.host.song().tracks[t].clips, i, c.start, c.start + c.length + bar);
      if (end - start < c.length + bar - EPS) return;
      this.host.commit(M.changeTrack(this.host.song(), t, (tr) => { tr.clips[i].length += bar; }).song, `step${this.session}-${i}-${step}`);
    }
    this.host.seek(Math.max(0, c.start + step * g));
  }

  back() {
    const g = this.host.grid(), c = this.clip();
    if (!c) return;
    let step = Math.round((this.host.position() - c.start) / g);
    if (!this.pending) --step;   // the highlight already moved on: the column before it is cleared
    this.pending = false; this.held.clear();
    if (step < 0) return;
    const start = step * g, { t, i } = this.host.target();
    if (c.notes.some((n) => Math.abs(n.start - start) < 0.01))
      this.host.commit(M.changeTrack(this.host.song(), t, (tr) => { tr.clips[i].notes = tr.clips[i].notes.filter((n) => Math.abs(n.start - start) >= 0.01); }).song, null);
    this.host.seek(c.start + start);
  }
}

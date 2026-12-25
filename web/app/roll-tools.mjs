// The tools of the Notes view: the right-click menus, note copy / paste, the "click a template note" modes and the clip-wide edits.
import * as M from '../model.mjs';
import * as N from './note-ops.mjs';
import { popupMenu } from './popup.mjs';

const ARP_MENU = [[0, 'Up'], [1, 'Down'], [2, 'Up and down'], [5, 'Down and up'], [6, 'Up and down (ends twice)'],
  [7, 'Converge (outside in)'], [8, 'Diverge (inside out)'], [3, 'Random']];

export class RollTools {
  constructor(roll) {
    this.roll = roll; this.clipboard = null; this.pick = null; this.beatMark = null;
    try { this.ripple = localStorage.getItem('loopcake.ripple') === '1'; } catch { this.ripple = false; }
  }
  get app() { return this.roll.app; }
  get song() { return this.app.history.current; }
  get clip() { return this.roll.clip(this.song); }
  get sel() { const n = this.clip?.notes.length ?? 0; return this.roll.sel.filter((k) => k < n); }
  reset() { this.pick = null; this.beatMark = null; }

  // Runs a tool on a copy of the clip as one undo step. op(clip, clips, index) changes it and returns the new selection, or null to give up.
  run(label, op) {
    if (!this.roll.ref || this.app.locked()) return false;
    const song = this.song, bar = M.barBeats(song), state = (s) => { const c = this.roll.clip(s); return JSON.stringify([c.notes, c.length]); };
    let sel = null;
    const next = this.roll.edit(song, (c, clips, i) => {
      sel = op(c, clips, i);
      if (sel && N.notesEnd(c) > c.length + 1e-9) N.growClip(clips, i, N.notesEnd(c), bar);
    });
    if (!next || !sel) return false;
    if (state(next) !== state(song)) this.roll.commit(next, label);
    this.roll.sel = sel; this.roll.redraw();
    return true;
  }
  get pasteKey() { return this.roll.group ? 'group ' + this.roll.group.join(' ') : `${this.roll.ref.t}:${this.roll.ref.i}`; }

  transpose(d) { return this.run('Transpose notes', (c) => N.transpose(c, this.sel, d)); }
  remove() { return this.run('Delete notes', (c) => N.remove(c, this.sel, this.ripple)); }
  mute() {
    const sel = this.sel;
    if (!sel.length) return false;
    const on = !sel.every((k) => this.clip.notes[k].muted);
    return this.run('Mute notes', (c) => { for (const k of sel) c.notes[k].muted = on; return sel; });
  }
  copy(cut = false) {
    const sel = this.sel;
    if (!sel.length) return false;
    this.clipboard = N.copy(this.clip, sel, this.pasteKey);
    if (cut) this.remove();
    return true;
  }
  paste() {
    if (!this.clipboard?.notes.length) return false;
    const bar = M.barBeats(this.song);
    this.run('Paste notes', (_c, clips, i) => N.paste(clips, i, this.clipboard, this.pasteKey, bar));
    return true;
  }
  selectAll() { this.roll.sel = this.clip.notes.map((_n, k) => k); this.roll.redraw(); }
  selectFromPosition() {
    const head = this.app.position() - this.clip.start;
    this.roll.sel = this.clip.notes.flatMap((n, k) => (n.start >= head - 1e-6 ? [k] : [])); this.roll.redraw();
  }
  toggleRipple() {
    this.ripple = !this.ripple;
    try { localStorage.setItem('loopcake.ripple', this.ripple ? '1' : '0'); } catch { /* storage blocked */ }
    this.roll.showState();
  }

  // "Equal length" and "Even gaps": the next click(s) on a note choose the template.
  startPick(kind) { this.pick = this.pick?.kind === kind ? null : { kind, first: -1 }; this.roll.showState(); this.roll.redraw(); }
  cancelPick() { if (!this.pick) return false; this.pick = null; this.roll.showState(); this.roll.redraw(); return true; }
  get hint() {
    if (!this.pick) return '';
    if (this.pick.kind === 'length') return 'Click a note: the others get its length';
    return this.pick.first < 0 ? 'Click two notes: the pause between them becomes the gap' : 'Now click the second note';
  }
  pickNote(k) {
    const pick = this.pick, c = this.clip;
    if (k < 0 || !c.notes[k]) return this.cancelPick();
    if (pick.kind === 'gap') {
      if (pick.first < 0 || pick.first === k) { pick.first = pick.first === k ? -1 : k; this.roll.redraw(); return true; }
      const [a, b] = [c.notes[pick.first], c.notes[k]].sort((x, y) => x.start - y.start), gap = b.start - (a.start + a.length);
      this.cancelPick();
      if (gap >= -1e-6) this.evenGaps(Math.max(0, gap));
      return true;
    }
    const length = c.notes[k].length;
    this.cancelPick();
    return this.run('Equal length', (clip) => N.equalLength(clip, this.sel, length, this.ripple));
  }
  evenGaps(gap) {
    const bar = M.barBeats(this.song);
    const done = this.run('Even gaps', (c, clips, i) => {
      const moved = N.targets(c, this.sel), sel = N.evenGaps(c, this.sel, gap);
      const end = Math.max(0, ...moved.map((k) => c.notes[k].start + c.notes[k].length));   // (cut-off notes left alone do not count)
      if (c.loop > 0) return end > c.loop + 1e-9 ? null : sel;
      N.growClip(clips, i, end, bar);
      return end > c.length + 1e-9 ? null : sel;
    });
    if (!done) this.app.notice('Even gaps: not enough room. Make the clip longer or the gap smaller.');
  }

  // ---- the whole clip
  single() {   // the tools for the whole clip do not work on several clips at once
    if (!this.roll.group) return true;
    this.app.notice('Not while several clips are edited together.');
    return false;
  }
  stretch(factor) {
    if (!this.single()) return;
    const r = M.stretchClip(this.song, this.roll.ref.t, this.roll.ref.i, factor);
    if (!r) return this.app.notice('The next clip is in the way.');
    if (!this.app.locked()) this.roll.commit(r.song, 'Stretch clip');
  }
  changeBars(delta) {
    if (!this.single()) return;
    const bar = M.barBeats(this.song);
    this.run(delta > 0 ? 'One bar longer' : 'One bar shorter', (c, clips, i) => {
      const wanted = Math.max(bar, c.length + bar * delta);
      if (delta > 0 && clips.some((o) => o !== c && o.lane === c.lane && o.start >= c.start && o.start < c.start + wanted - 1e-9)) {
        this.app.notice('The next clip is in the way.'); return null;
      }
      c.length = wanted;
      return this.roll.sel.filter((k) => k < clips[i].notes.length);
    });
  }

  // ---- menus
  menu(x, y) {
    const c = this.clip, sel = this.sel, any = c.notes.length > 0, some = sel.length > 0, step = this.roll.view.snapStep;
    const scope = some ? '' : ' (all notes)', muted = some && sel.every((k) => c.notes[k].muted);
    const sub = (title, items, enabled) => [title + '...', () => popupMenu(x, y, [title, ...items]), { enabled }];
    const tool = (label, op) => () => this.run(label, op);
    popupMenu(x, y, [
      ['Transpose 1 octave up' + scope, () => this.transpose(12), { enabled: any }],
      ['Transpose 1 octave down' + scope, () => this.transpose(-12), { enabled: any }],
      ['Crescendo (soft to loud)' + scope, tool('Velocity', (cl) => N.ramp(cl, this.sel, true)), { enabled: any }],
      ['Decrescendo (loud to soft)' + scope, tool('Velocity', (cl) => N.ramp(cl, this.sel, false)), { enabled: any }],
      null,
      sub('Arpeggiate chords' + scope, ARP_MENU.map(([p, name]) => [name, tool('Arpeggiate', (cl) => {
        const made = N.arpeggiate(cl, this.sel, p, step);
        if (!made) this.app.notice('Arpeggiate: no chord (notes starting together) found.');
        return made;
      })]), any),
      sub('Split into smaller notes', [...[2, 3, 4, 8].map((n) => [`In ${n} equal parts`, tool('Split notes', (cl) => N.split(cl, this.sel, n, step))]),
        ['At every grid step', tool('Split notes', (cl) => N.split(cl, this.sel, 0, step))]], some),
      ['Create suitable chord (fits the key)', tool('Add chord', (cl) => N.suitableChord(cl, this.sel)), { enabled: some }],
      sub('Create chord', N.CHORDS.map(([name, intervals]) => [name, tool('Add chord', (cl) => N.addChord(cl, this.sel, intervals))]), some),
      null,
      [muted ? 'Unmute note' : 'Mute note', () => this.mute(), { enabled: some, shortcut: 'M' }],
      [sel.length > 1 ? 'Loop selected notes (only they play)' : 'Loop selected note (only it plays)',
        () => this.app.startNoteLoop(this.roll.ref.t, this.roll.ref.i, this.sel), { enabled: some && !this.roll.group }],
      ...(this.app.noteLooping ? [['Stop looping notes', () => this.app.stopNoteLoop()]] : []),
      ['Copy', () => this.copy(), { enabled: some, shortcut: 'Ctrl+C' }],
      ['Cut', () => this.copy(true), { enabled: some, shortcut: 'Ctrl+X' }],
      ['Paste', () => this.paste(), { enabled: !!this.clipboard, shortcut: 'Ctrl+V' }],
      ['Select all', () => this.selectAll(), { enabled: any, shortcut: 'Ctrl+A' }],
      ['Select all from the position line onward', () => this.selectFromPosition(), { enabled: any }],
      ['Delete', () => this.remove(), { enabled: some, shortcut: 'Del' }],
      null,
      ['Quantize' + scope, () => this.roll.key({ key: 'q' }), { enabled: any, shortcut: 'Q' }],
      ['Equal length...' + scope, () => this.startPick('length'), { enabled: any, shortcut: 'L' }],
      ['Even gaps...' + scope, () => this.startPick('gap'), { enabled: any, shortcut: 'G' }],
      ['Ripple (later notes close the gap)', () => this.toggleRipple(), { checked: this.ripple }],
    ]);
  }
  // Right-click on the ruler: the beat under the pointer (rel = clip-relative) is highlighted while the menu is open.
  rulerMenu(x, y, rel) {
    const c = this.clip, song = this.song, bar = M.barBeats(song), at = Math.floor(c.start + rel + 1e-9), from = at - c.start;
    const label = `${Math.floor(at / bar) + 1}.${Math.floor(at % bar) + 1}`;
    this.beatMark = from; this.roll.redraw();
    addEventListener('pointerdown', () => { this.beatMark = null; this.roll.redraw(); }, { once: true, capture: true });
    const mark = (what) => () => { this.beatMark = null; this.app.setLoopMark(at, what); this.roll.redraw(); }, marks = this.app.loopBar();
    popupMenu(x, y, [
      ['Loop starts here', mark('from')], ['Loop ends here', mark('to')],
      ['Clear loop range', mark('clear'), { enabled: marks.from >= 0 || marks.to >= 0 }],
      null,
      [`Remove beat ${label} (later notes move left)`, () => { this.beatMark = null; this.run('Remove beat', (cl) => N.removeBeat(cl, from)); },
        { enabled: c.length >= 2 - 1e-9 && from >= -1e-9 && from + 1 <= c.length + 1e-9 }],
      null,
      ...[[2, 'Stretch clip x2 (plays slower)'], [1.5, 'Stretch clip x1.5'], [0.75, 'Shrink clip x0.75'], [0.5, 'Shrink clip x0.5 (plays faster)']]
        .map(([factor, name]) => [name, () => { this.beatMark = null; this.stretch(factor); }]),
    ]);
  }
}

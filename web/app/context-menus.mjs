// The right-click menus of the timeline: clips, empty lanes, track headers, the ruler (markers) and sections.
import * as M from '../model.mjs';
import { popupMenu, popupText } from './popup.mjs';
import { SWATCH_NAMES } from './palette.mjs';
import { copyClips, otherTakes } from './clipboard.mjs';

export class ContextMenus {
  // app: the app object of app.mjs; tl: the timeline
  constructor(app, tl) { this.app = app; this.tl = tl; }
  get song() { return this.app.history.current; }
  // (no edits while recording: the take goes to a track number)
  run(r, label) { if (!r || this.app.locked()) return false; this.app.commit(r.song, label, true); return true; }
  renumber(r, label) { if (r && !this.app.locked()) { this.app.renumbering(); this.run(r, label); } }
  // Commits r and highlights the clips `sel`.
  place(r, label, sel) { if (this.run(r, label)) this.tl.setSelection(sel); this.app.selectionChanged(); }

  clip(e, t, i) {
    const song = this.song, c = song.tracks[t].clips[i], tl = this.tl, app = this.app;
    if (!tl.isSel(t, i)) tl.setSelection([[t, i]]);
    app.selectionChanged();
    const sel = tl.sel.filter(([a, b]) => song.tracks[a]?.clips[b]), many = sel.length > 1;
    const change = (fn, label) => {   // for every highlighted clip
      let s = song; for (const [a, b] of sel) s = M.changeTrack(s, a, (tr) => fn(tr.clips[b]))?.song ?? s;
      this.run(s === song ? null : { song: s }, label);
    };
    const each = (fn, label) => { let s = song; for (const [a, b] of sel) s = fn(s, a, b)?.song ?? s; this.run(s === song ? null : { song: s }, label); };
    const transpose = (d) => change((cl) => { if (cl.notes.every((n) => n.pitch + d >= 0 && n.pitch + d <= 127)) for (const n of cl.notes) n.pitch += d; return true; }, 'Transpose');
    const stretch = (f) => each((s, a, b) => M.stretchClip(s, a, b, f), 'Stretch clip');
    const x = e.clientX, y = e.clientY, muted = sel.every(([a, b]) => song.tracks[a].clips[b].muted);
    popupMenu(x, y, [
      ['Edit notes', () => app.openRoll(t, i), { shortcut: 'Enter' }],
      ['Rename...', () => popupText(x, y, 'Clip name', c.name, (n) => this.run(M.changeTrack(this.song, t, (tr) => { tr.clips[i].name = n; }), 'Rename clip'))],
      ['Mute', () => change((cl) => { cl.muted = !muted; }, 'Mute clips'), { checked: muted, shortcut: 'M' }],
      ['Loop', () => each(M.toggleLoop, 'Loop clips'), { checked: c.loop > 0, shortcut: 'L' }],
      ['Sound settings...', () => app.openSound({ t, clip: i }, x, y)],
      null,
      ['Add to Melodies for inspiration', () => app.addToMelodies()],
      ...(M.INSTRUMENTS[song.tracks[t].instrument] === 'drums' ? [
        ['Edit in Beat builder', () => app.editBeatClip(t, i), { enabled: !many }],
        ['Add to Beats for inspiration', () => app.addToBeats()],
      ] : []),
      null,
      ['Duplicate', () => tl.key({ key: 'd' }), { shortcut: 'D' }],
      ['Split at the position line', () => tl.key({ key: 's' }), { shortcut: 'S', enabled: app.position() > c.start && app.position() < c.start + c.length }],
      ['Transpose octave up', () => transpose(12)], ['Transpose octave down', () => transpose(-12)],
      ['Stretch x2 (half speed)', () => stretch(2)], ['Stretch x1.5', () => stretch(1.5)],
      ['Shrink x0.75', () => stretch(0.75)], ['Shrink x0.5 (double speed)', () => stretch(0.5)],
      ['Combine clips', () => { const r = M.combineClips(this.song, sel); if (r) this.place(r, 'Combine clips', [[r.track, r.clip]]); }, { enabled: M.canCombine(song, sel) }],
      null,
      ['Copy', () => app.copy(), { shortcut: 'Ctrl+C' }], ['Cut', () => app.cut(), { shortcut: 'Ctrl+X' }],
      ['Paste behind the copied clips', () => app.paste(), { shortcut: 'Ctrl+V', enabled: app.canPaste() }],
      null,
      ['Create section', () => this.run(M.createSection(this.song, sel), 'Create section'), { enabled: !!M.sectionArea(song, sel) }],
      ['Keep only this take', () => this.keepTake(t, i), { enabled: !many && otherTakes(song, t, i).length > 0 }],
      ['Delete', () => tl.key({ key: 'delete' }), { shortcut: 'Del' }],
    ]);
  }
  keepTake(t, i) {
    const others = otherTakes(this.song, t, i), below = others.filter(([, j]) => j < i).length;
    const r = M.deleteClips(this.song, others);
    if (r) this.place(r, 'Keep only this take', [[t, i - below]]);
  }

  // Empty space in a lane.
  lane(e, t, lane, beat) {
    const app = this.app, bar = M.barBeats(this.song), start = Math.floor(beat / bar) * bar;
    popupMenu(e.clientX, e.clientY, [
      ['New clip here', () => { const r = M.pasteClip(this.song, M.newClip(0, bar), t, start, lane); if (r) this.place(r, 'New clip', [[r.track, r.clip]]); }],
      ['Paste here', () => app.paste({ track: t, beat: this.tl.view.snap(beat), lane }), { enabled: app.canPaste() }],
      ['Select all from the position line onward', () => {
        const at = app.position();
        this.tl.setSelection(this.song.tracks.flatMap((tr, a) => tr.clips.flatMap((c, b) => (c.start >= at - 1e-9 ? [[a, b]] : []))));
        app.selectionChanged();
      }],
    ]);
  }

  track(e, t) {
    const app = this.app, tr = this.song.tracks[t], x = e.clientX, y = e.clientY;
    const view = this.tl.view, looped = app.loopScope();
    // the take lane the menu was opened on (-1: a folded track or one without lanes)
    const menuLane = view.isCollapsed(t) || M.laneCountOf(tr) < 2 ? -1 : view.laneAt(t, this.tl.pos(e).y);
    const change = (fn, label) => this.run(M.changeTrack(this.song, t, fn), label);
    const lanes = M.laneCountOf(tr), notes = tr.clips.flatMap((c) => c.notes), melodic = M.INSTRUMENTS[tr.instrument] !== 'drums' && notes.length > 0;
    popupMenu(x, y, [
      ['Loop track', () => app.toggleLoopScope(t, -1), { checked: looped.t === t && looped.lane < 0, enabled: tr.clips.length > 0 }],
      ...(menuLane >= 0 ? [[`Loop lane ${menuLane + 1}`, () => app.toggleLoopScope(t, menuLane), { checked: looped.t === t && looped.lane === menuLane, enabled: tr.clips.some((c) => c.lane === menuLane) }]] : []),
      null,
      ['Change instrument...', () => app.pickInstrument(t, y), { shortcut: 'I' }],
      ['Copy sound (instrument and settings)', () => app.copySound(t)],
      ['Paste sound', () => app.pasteSound(t), { enabled: app.canPasteSound() }],
      ['Save as favourite...', () => app.saveFavourite(t, x, y)],
      ['Rename...', () => popupText(x, y, 'Track name', tr.name, (n) => { if (n) change((o) => { o.name = n; }, 'Rename track'); })],
      ['Colour', { sub: [['Default', () => change((o) => { o.colour = -1; }, 'Colour'), { checked: tr.colour < 0 }],
        ...SWATCH_NAMES.map((name, k) => [name, () => change((o) => { o.colour = k; }, 'Colour'), { checked: tr.colour === k }])] }],
      ...[12, -12].map((d) => [d > 0 ? 'Transpose octave up' : 'Transpose octave down', () => this.run(M.transposeTrack(this.song, t, d), 'Transpose'),
        { enabled: melodic && notes.every((n) => n.pitch + d >= 0 && n.pitch + d <= 127) }]),
      null,
      ['Move track up', () => app.moveTrack(t, t - 1), { enabled: t > 0 }],
      ['Move track down', () => app.moveTrack(t, t + 1), { enabled: t < this.song.tracks.length - 1 }],
      null,
      ['Add lane', () => change((o) => { o.minLanes = lanes + 1; o.collapsed = false; }, 'Add lane'), { enabled: lanes < M.MAX_LANES }],
      ['Lane sound', { sub: Array.from({ length: lanes }, (_, l) => l).flatMap((l) => [
        ...(l ? [null] : []),
        [`Copy sound of lane ${l + 1}`, () => app.copySound(t, l)],
        [`Paste sound to lane ${l + 1}`, () => app.pasteSound(t, l), { enabled: app.canPasteSound() }],
      ]) }, { enabled: !this.tl.view.isCollapsed(t) }],
      ['Delete lane', { sub: Array.from({ length: lanes }, (_, l) => {
        const n = tr.clips.filter((c) => c.lane === l).length;
        return [`Lane ${l + 1}  (${n ? n + (n === 1 ? ' clip' : ' clips') + ' deleted too' : 'empty'})`, () => this.renumber(M.deleteLane(this.song, t, l), 'Delete lane')];
      }) }, { enabled: lanes > 1 }],
      null,
      ['Delete track', () => { if (app.locked()) return; app.arm(-1); this.tl.autoModes.splice(t, 1); this.renumber(M.removeTrack(this.song, t), 'Delete track'); app.arm(Math.min(t, this.song.tracks.length - 1)); }, { enabled: this.song.tracks.length > 1 }],
    ]);
  }

  // The ruler away from a marker flag.
  ruler(e, beat) {
    const bar = M.barBeats(this.song), n = Math.floor(beat / bar), x = e.clientX, y = e.clientY;
    const mark = (what) => () => this.app.setLoopMark(Math.floor(beat + 1e-9), what), marks = this.app.loopBar();
    popupMenu(x, y, [
      ['Loop starts here', mark('from')], ['Loop ends here', mark('to')],
      ['Clear loop range', mark('clear'), { enabled: marks.from >= 0 || marks.to >= 0 }],
      null,
      ['Add section marker here...', () => popupText(x, y, 'Marker name', `Part ${this.song.markers.length + 1}`,
        (name) => { if (name) this.run(M.addMarker(this.song, this.tl.view.snap(beat), name), 'Add marker'); })],
      ['Select everything from here on', () => {
        const at = this.tl.view.snap(beat);
        this.tl.setSelection(this.song.tracks.flatMap((tr, a) => tr.clips.flatMap((cl, b) => (cl.start >= at - 1e-9 ? [[a, b]] : []))));
        this.app.selectionChanged();
      }],
      [`Remove bar ${n + 1} (later bars move left)`, () => this.renumber(M.removeRange(this.song, n * bar, (n + 1) * bar), 'Remove bar')],
      [`Remove beat ${n + 1}.${Math.floor(beat - n * bar) + 1}`, () => this.renumber(M.removeRange(this.song, Math.floor(beat), Math.floor(beat) + 1), 'Remove beat')],
    ]);
  }

  marker(e, k) {
    const m = this.song.markers[k], sec = M.sectionAt(this.song, m.beat), x = e.clientX, y = e.clientY;
    popupMenu(x, y, [
      ['Rename...', () => popupText(x, y, 'Marker name', m.name, (name) => { if (name) this.run(M.renameMarker(this.song, k, name), 'Rename marker'); })],
      ...[[1, 'once more'], [2, '2 more times'], [3, '3 more times'], [7, '7 more times']].map(([times, label]) =>
        ['Repeat this part ' + label, () => this.run(M.repeatSection(this.song, sec.start, sec.end, times), 'Repeat part'), { enabled: !!sec }]),
      null,
      ['Delete marker', () => this.run(M.deleteMarker(this.song, k), 'Delete marker')],
    ]);
  }

  section(e, k) {
    const sc = this.song.sections[k], x = e.clientX, y = e.clientY;
    popupMenu(x, y, [
      ['Loop section', () => this.app.loopSection(k), { enabled: M.clipsInSection(this.song, sc).length > 0 && !this.app.locked() }],
      [sc.collapsed ? 'Expand section' : 'Collapse section', () => this.toggleSection(k)],
      ['Rename section...', () => popupText(x, y, 'Section name', sc.name, (name) => { if (name) this.run(M.renameSection(this.song, k, name), 'Rename section'); })],
      ['Duplicate section', () => this.run(M.duplicateSection(this.song, k), 'Duplicate section')],
      ['Select its clips', () => { this.tl.setSelection(M.clipsInSection(this.song, this.song.sections[k])); this.app.selectionChanged(); }],
      ['Delete section (the clips stay)', () => this.run(M.deleteSection(this.song, k), 'Delete section')],
    ]);
  }
  toggleSection(k) {
    this.tl.setSelection([]);
    this.run(M.changeSong(this.song, (s) => { s.sections[k].collapsed = !s.sections[k].collapsed; }), 'Section');
  }
}


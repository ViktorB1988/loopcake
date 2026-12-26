// The phone view (see "Mobile view" in design.html): one view at a time with tabs at the bottom, a thumb transport,
// edit buttons while clips are selected, pads, and menus as sheets. The desktop controls are moved, not duplicated.
import * as M from '../model.mjs';
import { popupMenu, popupText, closePopup } from './popup.mjs';
import { Pads } from './pads.mjs';

export const PHONE = '(max-width: 599px), (pointer: coarse) and (max-height: 500px)';
const $ = (id) => document.getElementById(id);

export function initMobile(h) {
  const { app, timeline, roll, steps, input, chords } = h;
  const query = matchMedia(PHONE), body = document.body;
  let phone = false, pads = false, state = '';
  const homes = new Map();   // moved element -> marker at its desktop place
  const move = (el, to) => { if (!homes.has(el)) { const mark = document.createComment('home'); el.before(mark); homes.set(el, mark); } to.append(el); };
  const restore = () => { for (const [el, mark] of homes) { mark.replaceWith(el); } homes.clear(); };

  const button = (text, title, action, cls = '') => { const b = document.createElement('button'); b.type = 'button'; b.innerHTML = text; b.title = title; b.className = cls; b.onclick = () => { action(b); b.blur(); }; return b; };
  const bar = (id) => { const d = document.createElement('div'); d.id = id; d.className = 'mbar'; return d; };
  const top = bar('mtop'), thumb = bar('mthumb'), edit = bar('medit'), nav = bar('mnav'), seg = bar('mseg'), padbar = bar('mpadbar');
  const padbox = document.createElement('div'); padbox.id = 'pads';
  const toast = document.createElement('div'); toast.id = 'toast';

  const name = button('', 'Songs', () => songMenu(), 'name');
  const undo = button('&#8630;', 'Undo', () => $('undo').click()), redo = button('&#8631;', 'Redo', () => $('redo').click());
  const snap = button('Snap', 'Grid for moving and trimming', () => {
    const v = timeline.view; v.snapFixed = v.snapFixed === null ? 1 : v.snapFixed === 1 ? 'bar' : null; state = ''; sync();
  });
  const done = button('Done', 'Leave the selection', () => { timeline.setSelection([]); app.selectionChanged(); timeline.view.snapFixed = null; }, 'on');
  const transport = document.createElement('span'); transport.className = 'transport';
  top.append(button('&#9776;', 'Menu', () => menu()), undo, redo, name, snap, done, transport);
  const rewind = button('&#8676;', 'Back to the start', () => app.seek(0));

  const act = (label, fn) => button(label, label, () => { fn(); state = ''; sync(); });
  edit.append(act('Copy', () => app.copy()), act('Paste', () => app.paste()), act('Split', () => { if (!timeline.key({ key: 's' })) h.status('Put the position line inside a selected clip to split it.'); }),
    act('Delete', () => timeline.key({ key: 'delete' })),
    button('&#8943;', 'More', () => { const [t, i] = timeline.sel[0]; timeline.menus.clip({ clientX: 0, clientY: innerHeight }, t, i); }));

  const tabs = ['Song', 'Notes', 'Steps', 'Pads'].map((label) => button(label, label, () => show(label.toLowerCase())));
  nav.append(...tabs);

  const modes = ['draw', 'select', 'erase'].map((m) => button(m[0].toUpperCase() + m.slice(1), m, () => { roll.touch.mode = m; modeState(); }));
  const modeState = () => modes.forEach((b) => b.classList.toggle('on', b.title === roll.touch.mode));
  seg.append(...modes); modeState();

  // the armed track, else the first one (undo can leave the armed number past the end)
  const current = () => Math.max(0, Math.min(app.armed, app.history.current.tracks.length - 1));
  const view = new Pads(padbox, {
    track: () => app.history.current.tracks[current()],
    mask: () => h.scaleMask(),
    play: (pitch, on, vel, ts) => input.play(pitch, on, vel, ts),
  });
  const trackName = button('', 'Choose the track', () => popupMenu(0, innerHeight, ['Play on', ...app.history.current.tracks.map((tr, t) => [tr.name, () => { app.arm(t); }, { checked: app.armed === t }])]), 'name');
  const chordButton = button('Chords', 'One pad plays a chord', () => { h.toggleChords(); state = ''; sync(); });
  padbar.append(trackName, button('Oct &minus;', 'Octave down', () => { view.octave = Math.max(1, view.octave - 1); view.render(); }),
    button('Oct +', 'Octave up', () => { view.octave = Math.min(6, view.octave + 1); view.render(); }), chordButton);

  function show(tab) {
    closePopup(); h.closePanels();
    if (tab !== 'pads') { view.releaseAll(); pads = false; }
    if (tab === 'song') { roll.close(); h.closeSteps(); }
    if (tab === 'notes' && !roll.isOpen) {
      // the selected clip, else the armed track's clip at the position line, else its first one
      const song = app.history.current, t = current(), clips = song.tracks[t].clips, at = app.position();
      const sel = timeline.sel.find(([a, b]) => song.tracks[a]?.clips[b]);
      let i = clips.findIndex((c) => at >= c.start && at < c.start + c.length); if (i < 0) i = clips.length ? 0 : -1;
      if (sel) app.openRoll(...sel); else if (i >= 0) app.openRoll(t, i); else h.status('No clip on this track yet: long press an empty spot to make one.');
    }
    if (tab === 'steps' && !steps.isOpen) h.toggleSteps();
    if (tab === 'pads') { roll.close(); h.closeSteps(); app.arm(current()); pads = true; }
    state = ''; sync();
  }

  // A slider inside a sheet. One drag is one undo step.
  let drags = 0;
  function slider(label, value, min, max, set) {
    const l = document.createElement('label'), s = document.createElement('span'), i = document.createElement('input');
    s.textContent = label; Object.assign(i, { type: 'range', min, max, step: 0.01 }); i.value = value;
    const id = 'm' + (++drags);
    i.oninput = () => set(+i.value, id + '-' + drags); i.onchange = () => ++drags;
    l.append(s, i); return l;
  }

  function songMenu() {
    const s = h.songs, i = s.active();
    popupMenu(0, 0, ['Songs', ...s.names().map((n, k) => [n, () => s.select(k), { checked: k === i }]),
      ['New song', s.add], ['Rename this song...', () => popupText(0, 0, 'Song name', s.names()[i], (n) => { s.rename(i, n); state = ''; sync(); })],
      ['Close this song...', () => popupMenu(0, 0, ['It is removed from this browser', ['Close "' + s.names()[i] + '"', () => s.close(i)], ['Keep it', () => {}]])]]);
  }
  function menu() {
    const link = (url) => () => window.open(url, '_blank', 'noopener');
    popupMenu(0, 0, [
      ['Songs...', songMenu], ['Open file...', () => $('open').click()], ['Save file', () => $('save').click()],
      ['Open from cloud...', () => h.cloud.openList()], ['Save to cloud', () => h.cloud.save()], ['Cloud account...', () => h.cloud.account()],
      ['Auto-save cloud projects', h.autoSave.toggle, { checked: h.autoSave.on() }], null,
      ['Export MIDI...', () => h.exportSong('mid')], ['Export WAV...', () => h.exportSong('wav')], ['Demo song', () => $('demo').click()], null,
      ['Undo', () => $('undo').click(), { enabled: app.history.canUndo }], ['Redo', () => $('redo').click(), { enabled: app.history.canRedo }],
      ['Paste', () => app.paste(), { enabled: app.canPaste() }], ['Add track', () => app.addTrack()], null,
      ['Metronome', () => $('metro').click(), { checked: $('metro').classList.contains('on') }],
      ['Loop', () => $('loop').click(), { checked: $('loop').classList.contains('on') }],
      ['Chord mode', h.toggleChords, { checked: chords.on }],
      ...[['followLine', 'Follow line'], ['followClip', 'Follow clip']].map(([key, label]) => [label, () => app.setFollow(key, !app.follow[key]), { checked: app.follow[key] }]),
      slider('Master', app.history.current.master, 0, 1, (v) => { $('master').value = v; $('master').dispatchEvent(new Event('input')); }),
      ['Quantize recording...', () => popupMenu(0, 0, ['Quantize recording', ...[...$('rq').options].map((o) => [o.text, () => { $('rq').value = o.value; }, { checked: o.selected }])])],
      ['MIDI and chord key...', () => h.midiMenu(0, 0)], null,
      ['Notes', () => show('notes')], ['Step sequencer', () => show('steps')], ['Play pads', () => show('pads')], null,
      ['Source code (GPLv3)', link('https://github.com/ViktorB1988/loopcake')], ['Impressum', link('../legal/impressum.html')], ['Datenschutz', link('../legal/datenschutz.html')],
    ]);
  }
  // Tapping a track's rail: volume, pan and sound.
  app.trackTapped = (t) => {
    if (!phone) return;
    const tr = app.history.current.tracks[t];
    popupMenu(0, 0, [tr.name,
      slider('Volume', M.gainToFader(tr.volume), 0, 1, (v, id) => app.setParam(t, 'volume', M.faderToGain(M.snapUnity(v)), id)),
      slider('Pan', tr.pan, -1, 1, (v, id) => app.setParam(t, 'pan', v, id)),
      ['Instrument...', () => app.pickInstrument(t, 0)], ['Sound...', () => app.openSoundView(t)],
      ['Copy sound', () => app.copySound(t)], ['Paste sound', () => app.pasteSound(t), { enabled: app.canPasteSound() }],
      ['Save as favourite...', () => app.saveFavourite(t, 0, 0)],
      ['Arpeggiator...', () => app.openArp(t, 0)],
      ['Track: rename, colour, lanes...', () => timeline.menus.track({ clientX: 0, clientY: innerHeight }, t)],
    ]);
  };

  function layout() {
    phone = query.matches;
    const land = phone && innerWidth > innerHeight;
    body.classList.toggle('phone', phone); body.classList.toggle('land', land);
    timeline.view.setRail(phone);
    roll.view.rowH = phone ? 20 : 14;   // taller keys for fingers
    if (!phone) { pads = false; view.releaseAll(); closePopup(); timeline.view.snapFixed = null; restore(); }
    else {
      h.closeMixer();   // (there is no room for it, and no button to close it)
      move($('bpmwrap'), top); move($('pos'), top);
      move($('status'), toast);
      if (!rewind.isConnected) thumb.append(rewind);
      for (const id of ['play', 'rec', 'loop', 'metro']) move($(id), land ? transport : thumb);
      $('loop').textContent = 'Loop';
    }
    state = ''; sync(); timeline.resize();
  }

  // Shows the bars that fit what is on screen. Called after every draw of the timeline, so it only acts on a change.
  function sync() {
    if (!phone) return;
    const tab = pads ? 'pads' : roll.isOpen ? 'notes' : steps.isOpen ? 'steps' : 'song';
    const n = tab === 'song' ? timeline.sel.length : 0;
    const song = app.history.current;
    const next = [tab, n, h.songs.active(), h.songs.names()[h.songs.active()], app.history.canUndo, app.history.canRedo, app.armed, song.tracks[app.armed]?.instrument, song.tracks[app.armed]?.name, chords.on, timeline.view.snapFixed, song.keyLock].join('|');
    if (next === state) return;
    state = next;
    body.dataset.tab = tab; body.classList.toggle('picked', n > 0);
    // Highlighted clips swap the thumb bar for the edit bar: Play moves to the top, so that they (or their section) can be looped.
    if (!body.classList.contains('land')) { if (n) move($('play'), transport); else thumb.insertBefore($('play'), $('rec')); }
    tabs.forEach((b) => b.classList.toggle('on', b.title.toLowerCase() === tab));
    name.textContent = n ? `${n} clip${n > 1 ? 's' : ''}` : h.songs.names()[h.songs.active()];
    undo.disabled = !app.history.canUndo; redo.disabled = !app.history.canRedo;
    snap.textContent = 'Snap ' + (timeline.view.snapFixed === null ? 'auto' : timeline.view.snapFixed === 1 ? 'beat' : 'bar');
    if (tab === 'pads') { trackName.textContent = song.tracks[current()].name; chordButton.classList.toggle('on', chords.on); view.render(); }
  }

  $('songtabs').after(top);
  $('tl').after(padbar, padbox);
  $('rollwrap').prepend(seg);
  document.body.append(thumb, edit, nav, toast);
  // the status line of the desktop shows as a short message
  let hide = 0;
  new MutationObserver(() => { toast.classList.add('show'); clearTimeout(hide); hide = setTimeout(() => toast.classList.remove('show'), 3500); })
    .observe($('status'), { childList: true, characterData: true, subtree: true });
  query.addEventListener('change', layout);
  addEventListener('resize', () => { if (query.matches !== phone || (phone && body.classList.contains('land') !== innerWidth > innerHeight)) layout(); });
  if (query.matches) layout();
  return { sync };
}

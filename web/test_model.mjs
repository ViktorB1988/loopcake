// Checks web/model.mjs against the desktop loader/saver (SnapshotDump resave = ProjectFile::fromJson + toJson) and tests edits and undo.
// Usage: node web/test_model.mjs [extra.dawproj ...]      (needs build/SnapshotDump_artefacts/Release/SnapshotDump.exe)
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import * as M from './model.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const dumpExe = path.join(root, 'build/SnapshotDump_artefacts/Release/SnapshotDump.exe');
const files = [path.join(root, 'tests/fixtures/all_features.dawproj'), path.join(root, 'tests/fixtures/model_features.dawproj'), ...process.argv.slice(2)];
let failures = 0;
const check = (ok, msg) => { if (!ok) { failures++; console.log('  FAIL', msg); } };

// deep compare; numbers match within 1e-9 (JUCE writes 15 digits)
function diff(a, b, at = '') {
  if (typeof a === 'number' && typeof b === 'number') return Math.abs(a - b) <= 1e-9 * Math.max(1, Math.abs(a)) ? null : `${at}: ${a} vs ${b}`;
  if (Array.isArray(a) && Array.isArray(b)) {
    if (a.length !== b.length) return `${at}: length ${a.length} vs ${b.length}`;
    for (let i = 0; i < a.length; ++i) { const d = diff(a[i], b[i], `${at}[${i}]`); if (d) return d; }
    return null;
  }
  if (a && b && typeof a === 'object' && typeof b === 'object') {
    const ka = Object.keys(a).sort(), kb = Object.keys(b).sort();
    if (ka.join() !== kb.join()) return `${at}: keys ${ka} vs ${kb}`;
    for (const k of ka) { const d = diff(a[k], b[k], `${at}.${k}`); if (d) return d; }
    return null;
  }
  return a === b ? null : `${at}: ${JSON.stringify(a)} vs ${JSON.stringify(b)}`;
}

for (const file of files) {
  console.log(path.basename(file));
  const text = fs.readFileSync(file, 'utf8');
  const tmp = path.join(os.tmpdir(), 'model_resave.dawproj');
  execFileSync(dumpExe, ['resave', file, tmp], { stdio: 'pipe' });
  const desktop = JSON.parse(fs.readFileSync(tmp, 'utf8'));
  const song = M.parseProject(JSON.parse(text));
  check(song, 'parse failed');
  const d = diff(M.projectToObject(song), desktop);
  check(!d, 'web save != desktop save: ' + d);
  const again = M.loadProject(M.serializeProject(song));
  check(!diff(again, song), 'web save/load round trip');
}

// ---- the same edit sequences through the desktop SongEdit and the web edits must give the same project
const webOps = {
  split: (s, t, i, b) => M.splitClip(s, t, i, b), move: (s, a, i, b, st, l) => M.moveClip(s, a, i, b, st, l), moveby: (s, t, i, d) => M.moveClipsBy(s, [[t, i]], d),
  trim: (s, t, i, a, b) => M.trimClip(s, t, i, a, b), loop: (s, t, i) => M.toggleLoop(s, t, i), dup: (s, t, i) => M.duplicateClip(s, t, i),
  delete: (s, t, i) => M.deleteClips(s, [[t, i]]), transpose: (s, t, n) => M.transposeTrack(s, t, n), addtrack: (s) => M.addTrack(s),
  removetrack: (s, t) => M.removeTrack(s, t),
  marker: (s, b) => M.addMarker(s, b, 'Section ' + Math.trunc(b)), movemarker: (s, i, b) => M.moveMarker(s, i, b),
  delmarker: (s, i) => M.deleteMarker(s, i), repeat: (s, a, b, n) => M.repeatSection(s, a, b, n),
  paste: (s, st, sc, t, b) => (s.tracks[st]?.clips[sc] ? M.pasteClip(s, s.tracks[st].clips[sc], t, b) : null),
  combine: (s, t, ...clips) => M.combineClips(s, clips.map((i) => [t, i])),
  deletelane: (s, t, l) => M.deleteLane(s, t, l), removerange: (s, a, b) => M.removeRange(s, a, b), stretch: (s, t, i, x) => M.stretchClip(s, t, i, x),
  movetrack: (s, a, b) => M.moveTrack(s, a, b), moveto: (s, t, i, d, dt, dl) => M.moveClipsTo(s, [[t, i]], d, dt, dl),
  pasteclips: (s, beat, ...p) => {
    const group = [];
    for (let k = 0; k + 1 < p.length; k += 2) if (s.tracks[p[k]]?.clips[p[k + 1]]) group.push([p[k], s.tracks[p[k]].clips[p[k + 1]]]);
    return M.pasteClips(s, group, beat);
  },
  section: (s, ...p) => { const sel = []; for (let k = 0; k + 1 < p.length; k += 2) sel.push([p[k], p[k + 1]]); return M.createSection(s, sel); },
  dupsection: (s, k) => M.duplicateSection(s, k), delsection: (s, k) => M.deleteSection(s, k), movesection: (s, k, d) => M.moveSection(s, k, d),
};
const sequences = [
  ['split:0:0:2.6', 'split:0:1:9', 'dup:0:0', 'move:0:0:1:3'],
  ['move:0:0:0:1:1', 'move:0:1:0:2:1', 'move:0:2:2:1:2', 'move:1:0:1:0:0'],
  ['trim:1:0:1:6', 'trim:1:1:0:100', 'loop:1:2', 'loop:1:2', 'loop:1:2', 'split:1:2:13'],
  ['paste:0:0:2:0', 'paste:0:1:2:1.1', 'moveby:2:0:-50', 'transpose:2:7', 'transpose:2:-200', 'delete:2:1'],
  ['marker:0', 'marker:8', 'marker:20.3', 'marker:8', 'repeat:0:8:2', 'repeat:8:20:1', 'movemarker:1:30', 'delmarker:0', 'repeat:5:5.5:1', 'repeat:2:9:0'],
  ['marker:3', 'marker:6.1', 'split:0:0:2.6', 'repeat:3:6:3', 'repeat:0:100:16', 'repeat:0:4:17', 'movemarker:0:3'],
  ['move:3:0:3:2', 'move:4:1:5:0', 'dup:4:0', 'dup:4:0', 'delete:5:99', 'removetrack:7', 'addtrack', 'addtrack', 'addtrack'],
  // lanes, clip settings, sections (the newer desktop features)
  ['combine:0:0:1:2', 'combine:1:0:1', 'combine:0:0:5', 'dup:0:0'],
  ['deletelane:0:1', 'deletelane:0:0', 'deletelane:3:0', 'deletelane:0:9'],
  ['removerange:4:8', 'removerange:0:2.5', 'removerange:20:30', 'removerange:5:5', 'removerange:100:104'],
  ['stretch:0:0:2', 'stretch:0:1:0.5', 'stretch:1:0:3', 'stretch:2:0:0.25', 'stretch:9:0:2', 'stretch:3:1:1.5'],
  ['movetrack:0:3', 'movetrack:5:1', 'movetrack:2:2', 'removetrack:2', 'addtrack'],
  ['moveto:1:0:5:0:0', 'moveto:1:1:-100:1:0', 'moveto:2:0:0:0:1', 'moveto:2:1:2:-1:2', 'moveto:0:1:3:0:-3', 'moveto:7:0:1:1:0'],
  ['pasteclips:30:0:0:1:0', 'pasteclips:2:2:1:3:2', 'pasteclips:0:0:2:0:0', 'section:1:0:1:1', 'dupsection:0', 'movesection:0:3', 'delsection:1', 'movesection:1:-100'],
  ['section:0:0:0:1:0:2', 'section:0:0:1:0', 'dupsection:2', 'movesection:2:7', 'removetrack:1', 'movetrack:0:2', 'removerange:2:6'],
  ['split:0:0:3', 'split:0:1:10', 'split:0:2:19', 'removerange:0:4', 'repeat:4:8:2'],
];
for (const ops of sequences) {
  const base = path.join(root, 'tests/fixtures/all_features.dawproj');
  const out = path.join(os.tmpdir(), 'model_edit.dawproj');
  const log = execFileSync(dumpExe, ['edit', base, out, ...ops], { stdio: 'pipe' }).toString().trim().split(/\r?\n/);
  const desktop = JSON.parse(fs.readFileSync(out, 'utf8'));
  let song = M.parseProject(JSON.parse(fs.readFileSync(base, 'utf8')));
  const results = ops.map((op) => {
    const [name, ...args] = op.split(':');
    const r = webOps[name](song, ...args.map(Number));
    if (r) song = r.song;
    return `${op} -> ${r ? 'done' : 'nothing'}`;
  });
  song = structuredClone(song); song.tracks.forEach(M.tidyTakes);
  check(log.join('|') === results.join('|'), 'edit results differ: ' + results.join('|') + ' vs ' + log.join('|'));
  const d = diff(M.projectToObject(song), desktop);
  check(!d, `edit sequence [${ops.join(' ')}] differs from desktop: ` + d);
}

// ---- edits and undo on a small song
const clip = (start, length, notes = []) => ({ ...M.newClip(start, length), notes });
const note = (start, length, pitch = 60) => M.newNote(start, length, pitch, 0.8);
let s0 = M.newSong();
s0.tracks[0].clips = [clip(0, 4, [note(0, 1), note(2, 2)]), clip(8, 4)];
const frozen = JSON.stringify(s0);

let r = M.splitClip(s0, 0, 0, 3);
check(r && r.song.tracks[0].clips.length === 3, 'split makes a third clip');
const [L, R] = [r.song.tracks[0].clips[0], r.song.tracks[0].clips[2]];
check(L.length === 3 && R.start === 3 && R.length === 1, 'split extents');
check(L.notes.length === 2 && L.notes[1].length === 1, 'split: left notes');
check(R.notes.length === 1 && R.notes[0].start === 0 && R.notes[0].length === 1, 'note crossing the cut is cut in two');
check(M.splitClip(s0, 0, 0, 0) === null && M.splitClip(s0, 0, 9, 1) === null, 'split outside / bad index does nothing');

r = M.moveClip(s0, 0, 0, 0, 9);   // lands on the clip at 8..12 -> nearest free spot
check(r && r.song.tracks[0].clips.at(-1).start === 12, 'move finds a free spot (' + r?.song.tracks[0].clips.at(-1).start + ')');
r = M.duplicateClip(s0, 0, 0);
check(r && r.song.tracks[0].clips.at(-1).start === 4, 'duplicate goes right after the original');
r = M.trimClip(s0, 0, 0, 0, 20);
check(r && r.song.tracks[0].clips[0].length === 8, 'trim stops at the neighbour');
r = M.toggleLoop(s0, 0, 0);
check(r && r.song.tracks[0].clips[0].loop === 4, 'loop on');
const looped = M.trimClip(r.song, 0, 0, 0, 8);
const baked = M.toggleLoop(looped.song, 0, 0);
check(baked.song.tracks[0].clips[0].loop === 0 && baked.song.tracks[0].clips[0].notes.length === 4, 'loop off bakes the repeats');
r = M.deleteClips(s0, [[0, 0], [0, 1]]);
check(r && r.song.tracks[0].clips.length === 0, 'delete several');
r = M.transposeTrack(s0, 0, 100);
check(r && r.song.tracks[0].clips[0].notes[0].pitch === 127, 'transpose clamps');
check(M.addTrack(s0).song.tracks.length === 2 && M.removeTrack(s0, 0) === null, 'add track; the last track stays');
let big = s0; for (let i = 0; i < M.MAX_TRACKS - 1; ++i) big = M.addTrack(big).song;
check(M.addTrack(big) === null, 'track limit');
check(JSON.stringify(s0) === frozen, 'edits never change the old song');

// split keeps the clip's settings; empty lanes stay; stretch
{
  const c0 = clip(0, 8, [note(1, 1)]);
  c0.name = 'Intro'; c0.arp = true; c0.muted = true; c0.over.ownPan = true; c0.over.pan = 0.4;
  const song = M.newSong(); song.tracks[0].clips = [c0];
  const sp = M.splitClip(song, 0, 0, 4);
  const [L, R] = sp.song.tracks[0].clips;
  check(L.name === 'Intro' && R.name === '' && L.arp && R.arp && L.muted && R.muted && R.over.ownPan && R.over.pan === 0.4, 'split keeps the clip settings');
  check(M.stretchClip(song, 0, 0, 2).song.tracks[0].clips[0].length === 16 && M.stretchClip(song, 0, 0, 0.25).song.tracks[0].clips[0].length === 4, 'stretch rounds to whole bars');
  const lanes = M.newTrack(); lanes.minLanes = 3; lanes.clips = [clip(0, 4)];
  M.tidyTakes(lanes);
  check(M.laneCountOf(lanes) === 3 && M.newTakeLane(lanes) === 1, 'empty lanes stay; new take goes to the first empty lane');
}

// takes: overlapping clips get their own lanes
const t = M.newTrack(); t.clips = [clip(0, 4), clip(2, 4), clip(3, 1)];
M.tidyTakes(t);
check(t.clips.map((c) => c.lane).join() === '0,1,2', 'tidyTakes lanes: ' + t.clips.map((c) => c.lane));

// undo / redo with merged slider drags
const h = new M.History(s0);
h.commit(M.addTrack(h.current).song);
h.commit(M.changeTrack(h.current, 0, (x) => { x.volume = 0.1; }).song, 'vol0');
h.commit(M.changeTrack(h.current, 0, (x) => { x.volume = 0.2; }).song, 'vol0');
check(h.past.length === 2 && h.dirty, 'drag = one undo step');
check(h.undo().tracks[0].volume !== 0.2 && h.undo() === s0 && h.undo() === null && !h.dirty, 'undo back to the start');
check(h.redo() && h.redo().tracks[0].volume === 0.2 && h.redo() === null, 'redo');
h.undo(); h.commit(M.addTrack(h.current).song);
check(!h.canRedo, 'a new edit clears redo');

console.log(failures === 0 ? 'ALL MODEL CHECKS PASSED' : failures + ' FAILURES');
process.exit(failures ? 1 : 0);

// "Melodies for inspiration" (as Source/Melodies.h): clips kept for all projects. Each is a name and a track that holds
// just that clip (and the sound it was played with), written as the project of a one-track song. The collection is one
// document (melody-sync.mjs) in this browser; the edits here are pure and name the entry by its id, so a sync that runs
// meanwhile does not get in their way. No DOM: tested by web/test_melodies.mjs.
import * as M from '../model.mjs';
import { asDocument, document, idOf } from './melody-sync.mjs';
import { ITEMS } from './instruments.mjs';

export const instrumentLabel = (i) => (i === M.INSTRUMENT_VST ? 'VST3' : ITEMS.find((it) => it.index === i)?.label ?? 'Synth');
export const newId = () => (globalThis.crypto?.randomUUID?.() ?? Array.from({ length: 4 }, () => Math.random().toString(16).slice(2, 10)).join('-')).replace(/-/g, '');

// One entry; null: not one this version can read.
export function readEntry(e) {
  const song = e?.melody && typeof e.melody === 'object' ? M.parseProject(e.melody) : null;
  const sound = song?.tracks[0];
  if (!sound?.clips.length) return null;
  return { id: idOf(e), beat: !!e.beat, name: typeof e.name === 'string' ? e.name : 'Melody', category: typeof e.category === 'string' ? e.category : '', sound, clip: sound.clips[0] };
}
export const readAll = (doc) => doc.entries.map(readEntry).filter(Boolean);

// `beat`: one of "Beats for inspiration" (the same collection, shown apart).
export const newEntry = (name, sound, now = Date.now(), id = newId(), beat = false) =>
  ({ id, name, changed: now, ...(beat ? { beat: true } : {}), melody: M.projectToObject({ ...M.newSong(), tracks: [sound] }) });

// The sound and clip of clip i of a track, as a melody keeps them.
export function melodySound(tr, i) {
  const clip = M.copyClip(tr.clips[i]);
  clip.start = 0; clip.lane = 0;
  return { ...structuredClone({ ...tr, clips: [] }), clips: [clip], volumeAuto: [], laneAuto: [], autoSlot: -1 };
}
export const melodyName = (sound, number) => sound.clips[0]?.name || instrumentLabel(sound.instrument) + ' ' + number;

// New ones go in front (the newest first), one after the other. `sounds`: tracks of one clip each.
export function addMelodies(doc, sounds, now = Date.now(), beats = false) {
  const entries = [...doc.entries];
  for (const sound of sounds) {
    const number = readAll({ entries }).filter((m) => m.beat === beats).length + 1;
    const name = beats ? sound.clips[0]?.name || 'Beat ' + number : melodyName(sound, number);
    entries.unshift(newEntry(name, sound, now, newId(), beats));
  }
  return document(entries, doc.deleted, doc.ordered);
}

const change = (doc, id, fn, now) => {
  const k = doc.entries.findIndex((e) => idOf(e) === id);
  if (k < 0) return null;
  const next = { ...doc.entries[k] };
  fn(next);
  if (next.name === doc.entries[k].name && (next.category ?? '') === (doc.entries[k].category ?? '')) return null;
  next.id = id; next.changed = now;
  return document(doc.entries.map((e, i) => (i === k ? next : e)), doc.deleted, doc.ordered);
};
export const renameMelody = (doc, id, name, now = Date.now()) => (name ? change(doc, id, (e) => { e.name = name; }, now) : null);
export const setCategory = (doc, id, category, now = Date.now()) => change(doc, id, (e) => { if (category) e.category = category; else delete e.category; }, now);

// An edited melody or beat takes the old one's place; null: it is not there (any more).
export function replaceSound(doc, id, sound, now = Date.now()) {
  const k = doc.entries.findIndex((e) => idOf(e) === id);
  if (k < 0) return null;
  const next = { ...doc.entries[k], id, changed: now, melody: M.projectToObject({ ...M.newSong(), tracks: [sound] }) };
  return document(doc.entries.map((e, i) => (i === k ? next : e)), doc.deleted, doc.ordered);
}

// A card dropped on another takes its place, and its category.
export function moveMelody(doc, id, toId, now = Date.now()) {
  const from = doc.entries.findIndex((e) => idOf(e) === id), to = doc.entries.findIndex((e) => idOf(e) === toId);
  if (from < 0 || to < 0 || from === to) return null;
  const moved = setCategory(doc, id, doc.entries[to].category ?? '', now) ?? doc;
  const entries = [...moved.entries];
  entries.splice(to, 0, ...entries.splice(from, 1));
  return document(entries, doc.deleted, now);
}
export function removeMelody(doc, id, now = Date.now()) {
  if (!doc.entries.some((e) => idOf(e) === id)) return null;
  return document(doc.entries.filter((e) => idOf(e) !== id), { ...doc.deleted, [id]: now }, doc.ordered);
}

// The user's categories, A to Z. The cards are grouped under them, those without one first; within a group they keep the
// order of the list. No categories: no headings.
export const categoriesOf = (list) => [...new Set(list.map((m) => m.category).filter(Boolean))].sort((a, b) => a.localeCompare(b, undefined, { numeric: true, sensitivity: 'base' }));
export function grouped(list) {
  const names = categoriesOf(list), headed = names.length > 0;
  return ['', ...names].map((category) => ({ category, headed, items: list.filter((m) => m.category === category) })).filter((g) => g.items.length);
}

// ---- the copy in this browser -----------------------------------------------------------------------------------

// The document as kept: a text. What cannot be read is put aside, never written over.
export class MelodyStore {
  // backend.transaction(fn): fn(kept text or undefined, keep(key, value)) returns the new text, or null to leave it; all in one step
  constructor(backend = idbBackend()) { this.backend = backend; }
  async update(fn) {
    let result;
    await this.backend.transaction((text, keep) => {
      let doc = null;
      if (text !== undefined) {
        try {
          const v = JSON.parse(text);
          if (Array.isArray(v?.entries)) doc = asDocument(v);
        } catch { /* broken */ }
        if (!doc) keep('broken-' + Date.now(), text);
      }
      doc ??= document();
      const next = fn(doc);
      result = next ?? doc;
      return next ? JSON.stringify(next) : null;
    });
    return result;
  }
  load() { return this.update(() => null); }
}

function idbBackend() {
  let opening = null;
  const open = () => (opening ??= new Promise((resolve, reject) => {
    const req = indexedDB.open('loopcake.melodies', 1);
    req.onupgradeneeded = () => req.result.createObjectStore('doc');
    req.onsuccess = () => resolve(req.result);
    req.onerror = req.onblocked = () => reject(req.error ?? new Error('the browser storage is blocked'));
  }).catch((e) => { opening = null; throw e; }));
  return {
    async transaction(fn) {
      const db = await open();
      await new Promise((resolve, reject) => {
        const t = db.transaction('doc', 'readwrite'), s = t.objectStore('doc'), get = s.get('doc');
        let failed = null;
        get.onsuccess = () => {
          try {
            const next = fn(get.result, (key, value) => s.put(value, key));
            if (next !== null) s.put(next, 'doc');
          } catch (e) { failed = e; t.abort(); }
        };
        t.oncomplete = () => resolve();
        t.onerror = t.onabort = () => reject(failed ?? t.error ?? new Error('the browser storage is full or blocked'));
      });
    },
  };
}

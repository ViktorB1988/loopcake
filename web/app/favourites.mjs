// Favourite sounds (as Source/Favourites.h), kept for all projects in this browser: a name and a track without clips
// (instrument, sound settings, effects, arpeggiator). Stored as [{ name, sound: one-track project }], the entry format of
// the desktop app's favourites.json. No DOM: tested by web/test_favourites.mjs.
import * as M from '../model.mjs';

const STORE = 'loopcake.favourites';
export const NAME_MAX = 24;
export const FIRST_ID = 10000;   // ids of the favourites in the instrument list
const clean = (name) => String(name).trim().slice(0, NAME_MAX);

// (even touching localStorage throws when the browser blocks it)
const browser = () => { try { return globalThis.localStorage; } catch { return null; } };

function readEntry(e) {
  const track = M.parseProject(e?.sound)?.tracks[0];
  return track ? { name: typeof e.name === 'string' ? e.name : 'Favourite', sound: track } : null;
}

// The stored entries, or null when they cannot be read (or are broken and cannot be set aside): writing would lose them.
function readEntries(storage) {
  let text = null, entries = null;
  try { text = storage.getItem(STORE); } catch { return null; }
  if (!text) return [];
  try { entries = JSON.parse(text); } catch { /* broken */ }
  if (Array.isArray(entries)) return entries;
  try { storage.setItem(STORE + '.broken', text); } catch { return null; }   // kept, the next save replaces it
  return [];
}

export const loadFavourites = (storage = browser()) => (readEntries(storage) ?? []).flatMap((e) => readEntry(e) ?? []);

// false: the browser storage is full or blocked. Entries that cannot be read (a newer version's, say) are written back as they are.
export function saveFavourites(list, storage = browser()) {
  const old = readEntries(storage);
  if (!old) return false;
  const entries = list.map((f) => ({ name: f.name, sound: M.projectToObject({ ...M.newSong(), tracks: [f.sound] }) }));
  try { storage.setItem(STORE, JSON.stringify([...entries, ...old.filter((e) => !readEntry(e))])); return true; } catch { return false; }
}

// The sound of track t under `name`; the same name again (ignoring case) replaces that one. { list, name, replaced } or null.
export function addFavourite(list, song, t, name) {
  const entry = { name: clean(name), sound: M.copySound(song, t)?.track };
  if (!entry.name || !entry.sound) return null;
  const same = (f) => f.name.toLowerCase() === entry.name.toLowerCase(), replaced = list.some(same);
  return { list: replaced ? list.map((f) => (same(f) ? entry : f)) : [...list, entry], name: entry.name, replaced };
}

// The three entries of a favourite's menu. `at` is { k, name }: by name as well, since the list may have changed (another
// window) while the menu was open. The new list, or null.
const still = (list, at) => list[at.k]?.name === at.name;
// Names stay unique (ignoring case): the menu and "Save as favourite" go by them.
export const nameTaken = (list, at, name) => list.some((f, k) => k !== at.k && f.name.toLowerCase() === clean(name).toLowerCase());
export const renameFavourite = (list, at, name) => still(list, at) && clean(name) && !nameTaken(list, at, name)
  ? list.map((f, k) => (k === at.k ? { ...f, name: clean(name) } : f)) : null;
export function overwriteFavourite(list, at, song, t) {
  const sound = M.copySound(song, t)?.track;
  return still(list, at) && sound ? list.map((f, k) => (k === at.k ? { ...f, sound } : f)) : null;
}
export const removeFavourite = (list, at) => still(list, at) ? list.filter((_, k) => k !== at.k) : null;

// Like "Paste sound", but the track keeps its own volume and balance (a favourite is a sound, not a place in the mix).
export function applyFavourite(song, favourite, t) {
  const r = M.pasteSound(song, { track: favourite.sound, fromLane: false, lanePanOwn: false, lanePan: 0 }, t);
  if (r) Object.assign(r.song.tracks[t], { volume: song.tracks[t].volume, pan: song.tracks[t].pan });
  return r;
}

// Entries of the instrument list (see instruments.mjs).
export const favouriteItems = (list) => list.map((f, k) =>
  ({ category: 'Favourites', label: f.name, detail: 'Right-click or hold: rename, overwrite, delete', words: (f.name + ' favourite favorite').toLowerCase(), index: FIRST_ID + k }));

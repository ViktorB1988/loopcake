// Project files on this computer. Where the browser allows it (Chrome, Edge) a file is written back in place; elsewhere
// saving downloads a copy. The files used are remembered in the browser, each with its cloud link, so both survive
// a reload and reopening the file.
const TYPES = [{ description: 'Loopcake project', accept: { 'application/json': ['.dawproj', '.json'] } }];
export const canWrite = () => typeof globalThis.showSaveFilePicker === 'function';
export const fileName = (name) => (name.replace(/[\\/:*?"<>|]+/g, '_') || 'song') + '.dawproj';

// A closed picker is not an error: null.
const picked = async (pick) => { try { return await pick(); } catch (e) { if (e.name === 'AbortError') return null; throw e; } };
export const pickOpen = () => picked(async () => (await globalThis.showOpenFilePicker({ types: TYPES }))[0]);
export const pickSave = (name) => picked(() => globalThis.showSaveFilePicker({ types: TYPES, suggestedName: fileName(name) }));
// Whether writing needs no question (the auto-save never asks).
export const writable = async (handle) => !handle.queryPermission || await handle.queryPermission({ mode: 'readwrite' }) === 'granted';
export async function write(handle, text) {
  // (after a reload the browser asks once more before it lets the page write)
  if (handle.queryPermission && await handle.queryPermission({ mode: 'readwrite' }) !== 'granted'
      && await handle.requestPermission({ mode: 'readwrite' }) !== 'granted') throw new Error('The browser did not allow writing to the file.');
  const out = await handle.createWritable();
  await out.write(text);
  await out.close();
}

// id -> { handle, link }
let db = null;
const store = async (mode, run) => {
  db ??= new Promise((ok, fail) => {
    const req = indexedDB.open('loopcake', 1);
    req.onupgradeneeded = () => req.result.createObjectStore('files');
    req.onsuccess = () => ok(req.result); req.onerror = () => fail(req.error);
  });
  const s = (await db).transaction('files', mode).objectStore('files');
  return new Promise((ok, fail) => { const req = run(s); req.onsuccess = () => ok(req.result); req.onerror = () => fail(req.error); });
};
// (storage blocked: files then work only until the page is left)
export const recall = async (id) => { try { return (await store('readonly', (s) => s.get(id))) ?? null; } catch { return null; } };
export const remember = async (id, handle, link) => { try { await store('readwrite', (s) => s.put({ handle, link }, id)); } catch { /* see above */ } };
// The record of a file used before: { id, link }, or null.
export async function find(handle) {
  try {
    for (const id of await store('readonly', (s) => s.getAllKeys())) {
      const known = await recall(id);
      if (await known?.handle.isSameEntry(handle)) return { id, link: known.link };
    }
  } catch { /* see above */ }
  return null;
}

// Keeping the "Melodies for inspiration" of several computers the same through the cloud service (/api/melodies), as
// Source/MelodySync.h does: a document is { entries: [ {id, name, category, changed, melody} ], deleted: { id: time },
// ordered: time }: the entries, what was removed from them, and when their order was last changed by hand.
// Entries are passed on as they are, also ones this version cannot read. No DOM: tested by web/test_melodies.mjs.

const isObj = (v) => !!v && typeof v === 'object' && !Array.isArray(v);
const time = (v) => (typeof v === 'number' && Number.isFinite(v) ? Math.trunc(v) : 0);

export const document = (entries = [], deleted = {}, ordered = 0) => ({ entries, deleted: isObj(deleted) ? deleted : {}, ordered: time(ordered) });
// Anything read from a file or the server as a document (what is missing is empty).
export const asDocument = (v) => document(Array.isArray(v?.entries) ? v.entries : [], v?.deleted, v?.ordered);

// An entry's id; one from before there were ids gets it from what it holds.
export function idOf(entry) {
  if (typeof entry?.id === 'string' && entry.id) return entry.id;
  let h = 0n;
  for (const ch of String(entry?.name ?? '') + JSON.stringify(entry?.melody ?? null)) h = BigInt.asUintN(64, h * 101n + BigInt(ch.codePointAt(0)));
  return 'old-' + h.toString(16);
}
export const changedAt = (entry) => time(entry?.changed);

// Everything of both, minus what was removed. Of an entry on both sides the later change counts, and the order is that
// of the side that was sorted last; what only the other side has goes in front (the newest come first).
export function merge(mine, theirs) {
  const a = asDocument(mine), b = asDocument(theirs);
  const deleted = new Map();
  for (const side of [b, a])
    for (const [id, when] of Object.entries(side.deleted)) if (!deleted.has(id) || time(when) > deleted.get(id)) deleted.set(id, time(when));
  const mineFirst = a.ordered > b.ordered;
  const base = mineFirst ? a : b, other = mineFirst ? b : a;
  const ids = [], added = [], best = new Map();
  const take = (doc, order) => {
    for (const e of doc.entries) {
      const id = idOf(e);
      if (!best.has(id)) { best.set(id, e); order.push(id); }
      else if (changedAt(e) > changedAt(best.get(id))) best.set(id, e);
    }
  };
  take(base, ids);
  take(other, added);
  const entries = [...added, ...ids].filter((id) => !deleted.has(id) || changedAt(best.get(id)) > deleted.get(id)).map((id) => best.get(id));
  return document(entries, Object.fromEntries(deleted), Math.max(a.ordered, b.ordered));
}

// Equal in content (the order of an object's keys does not matter).
const canonical = (v) => (Array.isArray(v) ? '[' + v.map(canonical).join(',') + ']'
  : isObj(v) ? '{' + Object.keys(v).sort().filter((k) => v[k] !== undefined).map((k) => JSON.stringify(k) + ':' + canonical(v[k])).join(',') + '}'
  : JSON.stringify(v) ?? 'null');
export const same = (a, b) => canonical(a) === canonical(b);

// Brings the cloud up to date with `mine` and resolves to the merged document; throws what `api` throws.
export async function run(api, mine) {
  for (let attempt = 0; ; ++attempt) {
    const got = await api.melodies();
    const rev = got.rev ?? 0;
    // (something there that cannot be read is never written over)
    const theirs = got.data ? JSON.parse(got.data) : {};
    const doc = merge(mine, theirs);
    if (same(doc, theirs) || (rev === 0 && !doc.entries.length && !Object.keys(doc.deleted).length)) return doc;
    try { await api.putMelodies(JSON.stringify(doc), rev); return doc; }
    catch (e) { if (e.status !== 412 || attempt >= 2) throw e; }   // (another computer was quicker: merge with that)
  }
}

// One sync of the local store with the cloud. The answer is merged with what is here by then, in one step, so that
// nothing edited meanwhile is lost. { changed: the list differs from before, again: edited meanwhile }
export async function syncStore(api, store) {
  const mine = await store.load();
  const cloud = await run(api, mine);
  let changed = false, again = false;
  await store.update((local) => {
    again = !same(local, mine);
    const merged = merge(local, cloud);
    if (same(merged, local)) return null;
    changed = !same(merged.entries, local.entries);
    return merged;
  });
  return { changed, again };
}

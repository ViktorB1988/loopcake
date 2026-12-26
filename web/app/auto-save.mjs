// Auto-save of projects that are stored in the cloud (as in the desktop app). Never asks anything: what needs a decision or
// a sign-in is left for Save. No DOM: tested by web/test_autosave.mjs.

// At most every 5 minutes per project: the server keeps only the last 10 versions.
export const IDLE = 10000, SPACING = 5 * 60000, TIMEOUT = 60000;

export class CloudAutoSave {
  // host: { enabled(), busy() (playing, recording or a dialog open), current() -> tab, isOpen(tab), queue(job) -> promise
  //         (one upload after the other, manual saves included), data(tab, song), uploaded(tab, link, song), status(text, err) }
  constructor(api, host, now = () => performance.now()) {
    this.api = api; this.host = host; this.now = now; this.running = false;
    this.paused = new WeakSet(); this.sentAt = new Map();   // tabs waiting for a manual save / cloud id -> when last sent
  }
  // A manual save of `song` succeeded.
  saved(tab, id, song) { tab.cloudSong = song; this.paused.delete(tab); this.sentAt.set(id, this.now()); }
  // Linked, edited since the cloud got it, and its turn again (tab.cloudSong: the song the cloud holds).
  due(tab) {
    const id = tab.cloud?.id;
    return !!id && !tab.cloud.old && tab.history.current !== tab.cloudSong && !this.paused.has(tab) && this.now() - (this.sentAt.get(id) ?? -Infinity) >= SPACING;
  }
  // Called about once a second, for the tab in front. Resolves when an upload it started is done.
  tick() {
    const tab = this.host.current(), song = tab.history.current;
    if (tab.seen !== song) { tab.seen = song; tab.editedAt = this.now(); }
    if (this.running || !this.host.enabled() || this.host.busy() || !this.due(tab) || this.now() - tab.editedAt < IDLE) return null;
    this.running = true;
    return this.host.queue(() => this.send(tab)).finally(() => { this.running = false; });
  }
  async send(tab) {
    // (a manual save may have gone first, or things may have changed while waiting for it)
    if (!this.host.enabled() || this.host.busy() || !this.host.isOpen(tab) || !this.due(tab)) return;
    const link = tab.cloud, song = tab.history.current, name = tab.name;
    const stop = (text) => { this.paused.add(tab); this.host.status(text, true); };
    if (this.api.user !== link.user) return stop(`Cloud auto-save is off for "${name}" until you sign in: use Save.`);
    this.sentAt.set(link.id, this.now());
    let next;
    try { next = await this.api.replace(name, this.host.data(tab, song), link, AbortSignal.timeout(TIMEOUT)); }
    catch (e) {
      if (e.status === 401) return stop('Cloud auto-save: the sign-in ran out. Use Save to sign in.');
      if (e.status === 412 || e.status === 404) return stop(`Not auto-saved: "${name}" was changed or deleted in the cloud. Use Save to decide.`);
      return this.host.status(`Cloud auto-save failed (${e.message}). It will try again in 5 minutes.`, true);
    }
    this.host.uploaded(tab, next, song);
  }
}

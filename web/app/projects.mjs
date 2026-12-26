// Several songs open as tabs, each with its own undo history, and their autosaved form. No DOM: tested by web/test_projects.mjs.
import * as M from '../model.mjs';

export class Projects {
  constructor(song, name) { this.tabs = [this.make(song, name)]; this.active = 0; }
  // view: how it is looked at (views.mjs); fileName: a file opened or downloaded where the browser gives no handle to it
  // cloud: { id, rev, user } of a tab that was saved to or opened from the cloud; fileId: the file on this computer (local-file.mjs)
  // cloudSong: the song the cloud holds, for the auto-save (not stored: after a reload only a new edit counts)
  make(song, name) { return { name: name || 'Untitled', history: new M.History(song), view: null, cloud: null, fileId: null, fileName: null, cloudSong: song }; }
  get current() { return this.tabs[this.active]; }
  add(song, name) { this.tabs.push(this.make(song, name)); this.active = this.tabs.length - 1; return this.current; }
  select(i) { if (i < 0 || i >= this.tabs.length || i === this.active) return false; this.active = i; return true; }
  // Closing the last tab leaves a new empty song.
  close(i) {
    if (i < 0 || i >= this.tabs.length) return false;
    this.tabs.splice(i, 1);
    if (!this.tabs.length) this.tabs.push(this.make(M.newSong(), 'Untitled'));
    if (this.active > i || this.active >= this.tabs.length) this.active = Math.max(0, this.active - 1);
    return true;
  }
  rename(i, name) { name = String(name).trim(); if (!this.tabs[i] || !name) return false; this.tabs[i].name = name; return true; }
  move(from, to) {
    if (from === to || !this.tabs[from] || !this.tabs[to]) return false;
    const current = this.current;
    this.tabs.splice(to, 0, ...this.tabs.splice(from, 1));
    this.active = this.tabs.indexOf(current);
    return true;
  }
  serialize() {
    return JSON.stringify({ version: 1, active: this.active,
      tabs: this.tabs.map((t) => ({ name: t.name, view: t.view, ...(t.cloud && { cloud: t.cloud }), ...(t.fileId && { fileId: t.fileId }), ...(t.fileName && { fileName: t.fileName }), song: M.projectToObject(t.history.current) })) });
  }
  // The saved tabs, or null when there is nothing usable (damaged entries are skipped).
  static restore(text) {
    let data;
    try { data = JSON.parse(text); } catch { return null; }
    let p = null, active = 0;
    (Array.isArray(data?.tabs) ? data.tabs : []).forEach((t, i) => {
      const song = M.parseProject(t?.song);
      if (!song) return;
      if (p) p.add(song, t.name); else p = new Projects(song, t.name);
      p.current.view = t.view ?? null;
      p.current.cloud = typeof t.cloud?.id === 'string' && Number.isInteger(t.cloud.rev) ? t.cloud : null;
      p.current.fileId = typeof t.fileId === 'string' ? t.fileId : null;
      p.current.fileName = typeof t.fileName === 'string' ? t.fileName : null;
      if (i === data.active) active = p.tabs.length - 1;
    });
    if (p) p.active = active;
    return p;
  }
}

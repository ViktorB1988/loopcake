// Talking to the cloud service (server/cloud.mjs). The sign-in is kept in this browser.
const STORE = 'loopcake.cloud';

export class CloudError extends Error {
  constructor(status, message, data = {}) { super(message); this.status = status; this.data = data; }
}

export class CloudApi {
  // (bound: a fetch called as a method of this object would be refused by browsers)
  constructor({ base = '../api/', storage = globalThis.localStorage, fetch = (...a) => globalThis.fetch(...a) } = {}) {
    this.base = base; this.storage = storage; this.fetch = fetch; this.session = null;
    try { this.session = JSON.parse(storage.getItem(STORE)); } catch { /* blocked or broken */ }
  }
  get user() { return this.session?.token ? this.session.user : null; }
  keep(session) {
    this.session = session;
    try { session ? this.storage.setItem(STORE, JSON.stringify(session)) : this.storage.removeItem(STORE); } catch { /* storage blocked */ }
  }
  async call(method, url, body, signal) {
    const headers = {};
    if (body) headers['Content-Type'] = 'application/json';
    if (this.session?.token) headers.Authorization = 'Bearer ' + this.session.token;
    let res, data;
    try { res = await this.fetch(this.base + url, { method, headers, body: body && JSON.stringify(body), signal }); data = await res.json(); }
    catch { throw new CloudError(res?.status ?? 0, res ? 'This server has no cloud storage.' : 'The cloud cannot be reached.'); }
    if (!res.ok) {
      if (res.status === 401 && url !== 'login') this.keep(null);   // the sign-in ran out
      throw new CloudError(res.status, data.error ?? 'The cloud refused that.', data);
    }
    return data;
  }
  async signIn(user, password) { this.keep(await this.call('POST', 'login', { user, password, device: 'web' })); }
  invited(invite) { return this.call('POST', 'invite', { invite }); }
  async accept(invite, password) { this.keep(await this.call('POST', 'invite', { invite, password, device: 'web' })); }
  async signOut() { try { await this.call('POST', 'logout', {}); } finally { this.keep(null); } }
  async deleteAccount(password) { await this.call('DELETE', 'account', { password }); this.keep(null); }
  me() { return this.call('GET', 'me'); }
  // the "Melodies for inspiration" of the account: { rev, data } (melody-sync.mjs)
  melodies() { return this.call('GET', 'melodies'); }
  putMelodies(data, base) { return this.call('PUT', 'melodies', { data, base }); }
  async list() { return (await this.call('GET', 'projects')).projects; }
  load(id, rev) { return this.call('GET', rev ? `projects/${id}/versions/${rev}` : 'projects/' + id); }
  async versions(id) { return (await this.call('GET', `projects/${id}/versions`)).versions; }
  remove(id) { return this.call('DELETE', 'projects/' + id); }
  // Stores over exactly that revision, never as a new project (the auto-save). Resolves to the new link.
  async replace(name, data, link, signal) {
    const r = await this.call('PUT', 'projects/' + link.id, { name, data, base: link.rev }, signal);
    return { id: r.id, rev: r.rev, user: link.user };
  }
  // link: { id, rev, user } of the last save or opening, or null. Resolves to the new link.
  async save(name, data, link) {
    let r = null;
    if (link && link.user === this.user) {
      try { r = await this.call('PUT', 'projects/' + link.id, { name, data, base: link.rev }); }
      catch (e) { if (e.status !== 404) throw e; }   // deleted meanwhile: it becomes a new one
    }
    r ??= await this.call('POST', 'projects', { name, data });
    return { id: r.id, rev: r.rev, user: this.user };
  }
}

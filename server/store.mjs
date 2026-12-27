// The files behind the cloud service: accounts, invites, sign-ins and projects, all below one data folder. No database.
//   users.json  { name: { id, salt, hash, created } }      invites.json { sha256(token): { name, expires } }
//   tokens.json { sha256(token): { user, device, used } }  projects/<user id>/<project id>/{meta.json, <rev>.dawproj}
//   projects/<user id>/melodies.json { rev, data }         (the "Melodies for inspiration", one document per account)
// Everything but password hashing is synchronous, so two requests of the one server process never interleave.
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import { promisify } from 'node:util';

const scrypt = promisify(crypto.scrypt);
export const NAME = /^[a-z0-9][a-z0-9_.-]{1,31}$/;
const ID = /^[0-9a-f]{16}$/;
export const KEEP_VERSIONS = 10, MIN_PASSWORD = 10, MAX_PASSWORD = 200;
const DAY = 86400000, INVITE_DAYS = 7, TOKEN_IDLE_DAYS = 180, MAX_PROJECTS = 500;

export class StoreError extends Error {
  constructor(status, message, extra = {}) { super(message); this.status = status; this.extra = extra; }
}
const fail = (status, message, extra) => { throw new StoreError(status, message, extra); };
const sha = (text) => crypto.createHash('sha256').update(text).digest('hex');
const random = (bytes) => crypto.randomBytes(bytes).toString('base64url');

export class Store {
  constructor(dir, { quota = 100 * 1024 * 1024, now = Date.now } = {}) {
    this.dir = dir; this.quota = quota; this.now = now;
    fs.mkdirSync(path.join(dir, 'projects'), { recursive: true, mode: 0o700 });
  }
  read(file) {
    try { return JSON.parse(fs.readFileSync(path.join(this.dir, file), 'utf8')); }
    catch (e) { if (e.code === 'ENOENT') return {}; throw e; }   // a damaged file must not be overwritten with an empty one
  }
  // Written beside the file and renamed over it, so a crash never leaves half a file.
  write(file, text) {
    const to = path.join(this.dir, file), tmp = to + '.' + random(6) + '.tmp';
    fs.writeFileSync(tmp, text, { mode: 0o600 });
    fs.renameSync(tmp, to);
  }
  save(file, data) { this.write(file, JSON.stringify(data, null, 1)); }

  // ---- invites and accounts
  // A link for a new person, or for an existing one whose password is forgotten.
  invite(name) {
    if (!NAME.test(name)) fail(400, 'A name has 2 to 32 characters: a-z, 0-9, dot, dash or underscore.');
    const invites = this.read('invites.json'), token = random(24);
    for (const [k, v] of Object.entries(invites)) if (v.name === name || v.expires < this.now()) delete invites[k];
    invites[sha(token)] = { name, expires: this.now() + INVITE_DAYS * DAY };
    this.save('invites.json', invites);
    return token;
  }
  invited(token) {
    const v = this.read('invites.json')[sha(String(token))];
    return v && v.expires >= this.now() ? v.name : null;
  }
  checkPassword(password) {
    if (typeof password !== 'string' || password.length < MIN_PASSWORD || password.length > MAX_PASSWORD)
      fail(400, `A password needs ${MIN_PASSWORD} to ${MAX_PASSWORD} characters.`);
  }
  async hash(password, salt) { return (await scrypt(password.normalize(), salt, 64)).toString('base64'); }
  async accept(token, password, device) {
    this.checkPassword(password);
    const name = this.invited(token);
    if (!name) fail(403, 'This invite link is no longer valid. Ask for a new one.');
    const invites = this.read('invites.json');
    delete invites[sha(String(token))];   // used up before the (slow) hashing: it works once
    this.save('invites.json', invites);
    const salt = random(16), hash = await this.hash(password, salt), users = this.read('users.json');
    users[name] = { id: users[name]?.id ?? crypto.randomBytes(8).toString('hex'), salt, hash, created: users[name]?.created ?? this.now() };
    this.save('users.json', users);
    this.signOutAll(name);   // a new password ends every earlier sign-in
    return this.token(name, device);
  }
  async verify(name, password) {
    const user = Object.hasOwn(this.read('users.json'), name) ? this.read('users.json')[name] : null;
    // (an unknown name takes as long as a wrong password)
    const hash = await this.hash(typeof password === 'string' ? password.slice(0, MAX_PASSWORD) : '', user?.salt ?? 'nobody');
    return !!user && crypto.timingSafeEqual(Buffer.from(hash), Buffer.from(user.hash));
  }
  async login(name, password, device) {
    if (!(await this.verify(String(name), password))) fail(401, 'Wrong name or password.');
    return this.token(name, device);
  }
  token(name, device) {
    const tokens = this.read('tokens.json'), token = random(32);
    for (const [k, v] of Object.entries(tokens)) if (v.used < this.now() - TOKEN_IDLE_DAYS * DAY) delete tokens[k];
    tokens[sha(token)] = { user: name, device: String(device ?? '').slice(0, 60), used: this.now() };
    this.save('tokens.json', tokens);
    return { token, user: name };
  }
  // The account a token belongs to: { name, id }.
  user(token) {
    const tokens = this.read('tokens.json'), t = tokens[sha(String(token))];
    if (!t || t.used < this.now() - TOKEN_IDLE_DAYS * DAY) fail(401, 'Please sign in again.');
    const u = this.read('users.json')[t.user];
    if (!u) fail(401, 'Please sign in again.');
    if (this.now() - t.used > DAY) { t.used = this.now(); this.save('tokens.json', tokens); }
    return { name: t.user, id: u.id };
  }
  signOut(token) { const tokens = this.read('tokens.json'); delete tokens[sha(String(token))]; this.save('tokens.json', tokens); }
  signOutAll(name) {
    const tokens = this.read('tokens.json');
    for (const [k, v] of Object.entries(tokens)) if (v.user === name) delete tokens[k];
    this.save('tokens.json', tokens);
  }
  // The account with all its projects, and any open invite for the name (it would bring the account back).
  remove(name) {
    const invites = this.read('invites.json');
    for (const [k, v] of Object.entries(invites)) if (v.name === name) delete invites[k];
    this.save('invites.json', invites);
    const users = this.read('users.json'), u = Object.hasOwn(users, name) ? users[name] : null;
    if (!u) return false;
    this.signOutAll(name);
    delete users[name];
    this.save('users.json', users);
    fs.rmSync(path.join(this.dir, 'projects', u.id), { recursive: true, force: true });
    return true;
  }
  names() { return Object.entries(this.read('users.json')).map(([name, u]) => ({ name, used: this.used(u), created: u.created })); }

  // ---- melodies (the apps merge them; here they are only kept, with a revision like a project's)
  melodies(user) {
    const m = this.read(path.join('projects', user.id, 'melodies.json'));
    return { rev: m.rev ?? 0, data: m.data ?? null };
  }
  melodiesSize(m) { return m.data ? Buffer.byteLength(m.data) : 0; }
  putMelodies(user, { data, base }) {
    let doc;
    try { doc = JSON.parse(data); } catch { /* not JSON */ }
    if (typeof data !== 'string' || !doc || !Array.isArray(doc.entries)) fail(400, 'These are not Loopcake melodies.');
    const m = this.melodies(user);
    if (base !== m.rev) fail(412, 'The melodies were changed somewhere else in the meantime.', { rev: m.rev });
    if (this.used(user) - this.melodiesSize(m) + Buffer.byteLength(data) > this.quota) fail(413, 'Your cloud storage is full.');
    fs.mkdirSync(path.join(this.dir, 'projects', user.id), { recursive: true, mode: 0o700 });
    this.save(path.join('projects', user.id, 'melodies.json'), { rev: m.rev + 1, data });
    return { rev: m.rev + 1 };
  }

  // ---- projects
  folder(user, id) {
    if (!ID.test(id)) fail(404, 'No such project.');
    return path.join('projects', user.id, id);
  }
  meta(user, id) {
    const m = this.read(path.join(this.folder(user, id), 'meta.json'));
    if (!m.rev) fail(404, 'No such project.');
    return m;
  }
  list(user) {
    let ids = [];
    try { ids = fs.readdirSync(path.join(this.dir, 'projects', user.id)); } catch (e) { if (e.code !== 'ENOENT') throw e; }
    return ids.filter((id) => ID.test(id)).flatMap((id) => {
      const m = this.read(path.join(this.folder(user, id), 'meta.json'));
      return m.rev ? [{ id, name: m.name, rev: m.rev, modified: m.modified, size: m.versions.at(-1).size }] : [];
    }).sort((a, b) => b.modified - a.modified);
  }
  used(user) {
    return this.list(user).reduce((n, p) => n + this.meta(user, p.id).versions.reduce((a, v) => a + v.size, 0), this.melodiesSize(this.melodies(user)));
  }
  load(user, id, rev) {
    const m = this.meta(user, id), want = rev ?? m.rev;
    if (!m.versions.some((v) => v.rev === want)) fail(404, 'No such version.');
    return { id, name: m.name, rev: want, data: fs.readFileSync(path.join(this.dir, this.folder(user, id), want + '.dawproj'), 'utf8') };
  }
  versions(user, id) { return this.meta(user, id).versions.slice().reverse(); }
  checkData(data) {
    let song;
    try { song = JSON.parse(data); } catch { /* not JSON */ }
    if (!song || !Array.isArray(song.tracks)) fail(400, 'This is not a Loopcake project.');
  }
  // id null = a new project. `base` is the revision the changes were made on: saving over another one is refused.
  put(user, id, { name, data, base }) {
    name = String(name ?? '').trim().slice(0, 100) || 'Untitled';
    if (typeof data !== 'string') fail(400, 'No project data.');
    this.checkData(data);
    const size = Buffer.byteLength(data);
    let m = { rev: 0, versions: [] };
    if (id) {
      m = this.meta(user, id);
      if (base !== m.rev) fail(412, 'The project was changed somewhere else in the meantime.', { rev: m.rev });
    } else if (this.list(user).length >= MAX_PROJECTS) fail(413, 'Too many projects: delete some first.');
    const drop = m.versions.slice(0, Math.max(0, m.versions.length + 1 - KEEP_VERSIONS));
    if (this.used(user) - drop.reduce((a, v) => a + v.size, 0) + size > this.quota) fail(413, 'Your cloud storage is full.');
    id ??= crypto.randomBytes(8).toString('hex');
    const dir = this.folder(user, id), rev = m.rev + 1, modified = this.now();
    fs.mkdirSync(path.join(this.dir, dir), { recursive: true, mode: 0o700 });
    this.write(path.join(dir, rev + '.dawproj'), data);
    this.save(path.join(dir, 'meta.json'), { name, rev, modified, versions: [...m.versions.slice(drop.length), { rev, size, modified }] });
    for (const v of drop) fs.rmSync(path.join(this.dir, dir, v.rev + '.dawproj'), { force: true });
    return { id, name, rev };
  }
  delete(user, id) { this.meta(user, id); fs.rmSync(path.join(this.dir, this.folder(user, id)), { recursive: true, force: true }); }
}

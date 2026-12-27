// The cloud service over HTTP. Run: node server/test_cloud.mjs
import assert from 'node:assert';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { createServer } from './cloud.mjs';
import { Store, KEEP_VERSIONS } from './store.mjs';

const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'loopcake-test-'));
let time = 1000000000000;
const store = new Store(dir, { quota: 4000, now: () => time });
const server = createServer({ store, staticDir: dir });
await new Promise((done) => server.listen(0, '127.0.0.1', done));
const base = `http://127.0.0.1:${server.address().port}`;
const call = async (method, url, body, token) => {
  const res = await fetch(base + '/api/' + url, { method, body: body && JSON.stringify(body),
    headers: { ...(body && { 'Content-Type': 'application/json' }), ...(token && { Authorization: 'Bearer ' + token }) } });
  return { status: res.status, ...(await res.json()) };
};
const song = (n = 0) => JSON.stringify({ bpm: 120 + n, tracks: [] });
const password = 'test-password-1';   // only for this throw-away store

assert.strictEqual((await call('GET', 'ping')).service, 'loopcake-cloud');
assert.strictEqual((await call('GET', 'projects')).status, 401);
assert.throws(() => store.invite('No Spaces'));

// invite: works once, expires, needs a long enough password
const invite = store.invite('anna');
assert.strictEqual((await call('POST', 'invite', { invite })).user, 'anna');
assert.strictEqual((await call('POST', 'invite', { invite, password: 'short' })).status, 400);
const anna = (await call('POST', 'invite', { invite, password })).token;
assert.ok(anna);
assert.strictEqual((await call('POST', 'invite', { invite, password })).status, 403);
const late = store.invite('bert');
time += 8 * 86400000;
assert.strictEqual((await call('POST', 'invite', { invite: late, password })).status, 403);
const bert = (await call('POST', 'invite', { invite: store.invite('bert'), password })).token;

assert.strictEqual((await call('POST', 'login', { user: 'Anna', password })).status, 200);
assert.strictEqual((await call('POST', 'login', { user: 'anna', password: 'wrong-password' })).status, 401);
assert.strictEqual((await call('POST', 'login', { user: '__proto__', password })).status, 401);

// projects: save, load, conflicts, versions, privacy
assert.strictEqual((await call('POST', 'projects', { name: 'x', data: 'not a song' }, anna)).status, 400);
const made = await call('POST', 'projects', { name: 'First', data: song() }, anna);
assert.strictEqual(made.rev, 1);
assert.strictEqual((await call('PUT', 'projects/' + made.id, { name: 'First', data: song(1), base: 1 }, anna)).rev, 2);
const stale = await call('PUT', 'projects/' + made.id, { name: 'First', data: song(2), base: 1 }, anna);
assert.deepStrictEqual([stale.status, stale.rev], [412, 2]);
assert.strictEqual((await call('GET', 'projects/' + made.id, null, anna)).data, song(1));
assert.strictEqual((await call('GET', `projects/${made.id}/versions/1`, null, anna)).data, song());
for (const method of ['GET', 'DELETE']) assert.strictEqual((await call(method, 'projects/' + made.id, null, bert)).status, 404);
assert.strictEqual((await call('GET', 'projects/..%2f..%2fusers', null, anna)).status, 404);
assert.strictEqual((await call('GET', 'projects', null, bert)).projects.length, 0);
for (let rev = 2; rev < KEEP_VERSIONS + 4; ++rev) assert.strictEqual((await call('PUT', 'projects/' + made.id, { data: song(rev), base: rev }, anna)).rev, rev + 1);
assert.strictEqual((await call('GET', `projects/${made.id}/versions`, null, anna)).versions.length, KEEP_VERSIONS);

// quota
const big = JSON.stringify({ tracks: [], pad: 'x'.repeat(5000) });
assert.strictEqual((await call('POST', 'projects', { name: 'big', data: big }, anna)).status, 413);
assert.ok((await call('GET', 'me', null, anna)).used > 0);

// a new invite for the same name resets the password, keeps the projects and ends old sign-ins
const again = (await call('POST', 'invite', { invite: store.invite('anna'), password: 'another-password' })).token;
assert.strictEqual((await call('GET', 'me', null, anna)).status, 401);
assert.strictEqual((await call('GET', 'projects', null, again)).projects.length, 1);

// the melodies: one document per account, with a revision
assert.deepStrictEqual((await call('GET', 'melodies', null, again)).rev, 0);
const melodies = JSON.stringify({ entries: [{ id: 'a', name: 'one' }] });
assert.strictEqual((await call('PUT', 'melodies', { data: melodies, base: 0 }, again)).rev, 1);
assert.strictEqual((await call('GET', 'melodies', null, again)).data, melodies);
const outdated = await call('PUT', 'melodies', { data: melodies, base: 0 }, again);
assert.strictEqual(outdated.status, 412);
assert.strictEqual(outdated.rev, 1);
assert.strictEqual((await call('PUT', 'melodies', { data: '{}', base: 1 }, again)).status, 400);
assert.strictEqual((await call('PUT', 'melodies', { data: JSON.stringify({ entries: ['x'.repeat(5000)] }), base: 1 }, again)).status, 413);
assert.ok((await call('GET', 'me', null, again)).used >= melodies.length);
assert.strictEqual((await call('GET', 'melodies', null, bert)).rev, 0);   // (another account's are its own)
assert.strictEqual((await call('GET', 'melodies')).status, 401);
assert.strictEqual((await call('GET', 'projects', null, again)).projects.length, 1);

// too many wrong passwords
let status;
for (let k = 0; k < 12; ++k) status = (await call('POST', 'login', { user: 'bert', password: 'wrong-password' })).status;
assert.strictEqual(status, 429);

assert.strictEqual((await call('POST', 'login', { user: 'BERT', password: 'wrong-password' })).status, 429);

// only a signed-in save may be large
assert.strictEqual((await call('POST', 'login', { user: 'anna', password: 'x'.repeat(10000) })).status, 413);

// a removed account cannot come back through an invite that was still open
const open = store.invite('carl');
store.remove('carl');
assert.strictEqual(store.invited(open), null);

// sign out, unused sign-ins expire, delete the account
assert.strictEqual((await call('DELETE', 'account', { password: 'wrong-password' }, again)).status, 403);
assert.strictEqual((await call('DELETE', 'account', { password: 'another-password' }, again)).status, 200);
assert.strictEqual((await call('GET', 'me', null, again)).status, 401);
assert.strictEqual(fs.readdirSync(path.join(dir, 'projects')).length, 0);
assert.strictEqual((await call('POST', 'logout', {}, bert)).status, 200);
assert.strictEqual((await call('GET', 'me', null, bert)).status, 401);
const idle = store.token('bert', 'test').token;
time += 200 * 86400000;
assert.strictEqual((await call('GET', 'me', null, idle)).status, 401);

// one address trying many names (last: it is then shut out)
for (let k = 0; k < 40; ++k) status = (await call('POST', 'login', { user: 'guess' + k, password: 'wrong-password' })).status;
assert.strictEqual(status, 429);

// static files stay inside their folder
assert.strictEqual((await fetch(base + '/..%2f..%2fwindows%2fwin.ini')).status, 404);
server.close();
fs.rmSync(dir, { recursive: true, force: true });
console.log('cloud ok');

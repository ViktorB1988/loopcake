// The Loopcake cloud service: a small HTTP API below /api for the web and Windows apps. Meant to run behind Caddy (HTTPS),
// listening on this machine only. No dependencies.
//   node server/cloud.mjs [--static web]      LOOPCAKE_DATA, LOOPCAKE_PORT, LOOPCAKE_QUOTA_MB
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { Store, StoreError } from './store.mjs';

// Only a signed-in save may be large; sign-in and invite requests are read before anyone is known.
const MAX_BODY = 20 * 1024 * 1024, MAX_SMALL_BODY = 4096;
const TRIES = 10, TRIES_PER_ADDRESS = 30, TRY_WINDOW = 15 * 60000;
const TYPES = { '.html': 'text/html; charset=utf-8', '.mjs': 'text/javascript', '.js': 'text/javascript', '.wasm': 'application/wasm', '.json': 'application/json' };

export function createServer({ store, staticDir = null }) {
  const tries = new Map();   // wrong passwords and invites per address: { n, until }
  // Behind the proxy every connection comes from this machine: the last forwarded address is the one the proxy saw.
  const address = (req) => {
    const from = req.socket.remoteAddress ?? '';
    return /^(::1|127\.|::ffff:127\.)/.test(from) ? String(req.headers['x-forwarded-for'] ?? from).split(',').pop().trim() : from;
  };
  const count = (key, max) => {
    const now = Date.now();
    let t = tries.get(key);
    if (!t || t.until <= now) {
      if (tries.size > 10000) { for (const [k, v] of tries) if (v.until <= now) tries.delete(k); if (tries.size > 10000) tries.clear(); }
      tries.set(key, t = { n: 0, until: now + TRY_WINDOW });
    }
    if (t.n >= max) throw new StoreError(429, 'Too many attempts. Try again in a few minutes.');
    ++t.n;   // counted before the slow check, or a burst would all pass
    return t;
  };
  // Failures count against the account asked for, and against the address whatever names it tries.
  const limited = async (ip, name, action) => {
    const all = count(ip, TRIES_PER_ADDRESS), key = ip + ' ' + name;
    count(key, TRIES);
    const result = await action();
    --all.n; tries.delete(key);
    return result;
  };
  const body = (req, max = MAX_SMALL_BODY) => new Promise((resolve, reject) => {
    let size = 0;
    const parts = [];
    req.on('data', (chunk) => {
      if ((size += chunk.length) > max) { reject(new StoreError(413, 'The project is too large.')); req.pause(); return; }
      parts.push(chunk);
    });
    req.on('end', () => {
      try { const b = JSON.parse(Buffer.concat(parts).toString('utf8') || '{}'); resolve(b && typeof b === 'object' ? b : {}); }
      catch { reject(new StoreError(400, 'Bad request.')); }
    });
    req.on('error', reject);
  });
  const send = (res, status, data) => {
    res.writeHead(status, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store', 'X-Content-Type-Options': 'nosniff' });
    res.end(JSON.stringify(data));
  };

  async function api(req, parts) {
    const method = req.method, [a, id, c, rev] = parts, ip = address(req);
    // (a page of another site cannot send this type without the browser asking first, which is never allowed here)
    if ((method === 'POST' || method === 'PUT') && !/^application\/json\b/.test(req.headers['content-type'] ?? '')) throw new StoreError(415, 'Send JSON.');
    if (a === 'ping' && method === 'GET') return { service: 'loopcake-cloud' };
    if (a === 'invite' && method === 'POST') {
      const b = await body(req);
      if (b.password === undefined) {   // only asking whom the link is for
        return limited(ip, 'invite', async () => { const name = store.invited(b.invite); if (!name) throw new StoreError(403, 'This invite link is no longer valid. Ask for a new one.'); return { user: name }; });
      }
      return store.accept(b.invite, b.password, b.device);
    }
    if (a === 'login' && method === 'POST') {
      const b = await body(req);
      const name = typeof b.user === 'string' ? b.user.toLowerCase().slice(0, 64) : '';   // (Anna and anna are one account, and one count)
      return limited(ip, 'login ' + name, () => store.login(name, b.password, b.device));
    }

    const token = /^Bearer (\S+)$/.exec(req.headers.authorization ?? '')?.[1] ?? '';
    const user = store.user(token);
    if (a === 'logout' && method === 'POST') { store.signOut(token); return {}; }
    if (a === 'me' && method === 'GET') return { user: user.name, used: store.used(user), quota: store.quota };
    if (a === 'account' && method === 'DELETE') {
      const b = await body(req);
      // (403, not 401: the sign-in itself is fine)
      await limited(ip, 'login ' + user.name, async () => { if (!(await store.verify(user.name, b.password ?? ''))) throw new StoreError(403, 'Wrong password.'); });
      store.remove(user.name);
      return {};
    }
    if (a === 'melodies' && !id) {
      if (method === 'GET') return store.melodies(user);
      if (method === 'PUT') { const b = await body(req, MAX_BODY); return store.putMelodies(store.user(token), b); }
    }
    if (a !== 'projects') throw new StoreError(404, 'Unknown request.');
    if (!id) {
      if (method === 'GET') return { projects: store.list(user) };
      if (method === 'POST') { const b = await body(req, MAX_BODY); return store.put(store.user(token), null, b); }
    } else if (!c) {
      if (method === 'GET') return store.load(user, id);
      if (method === 'PUT') { const b = await body(req, MAX_BODY); return store.put(store.user(token), id, b); }   // (checked again: the account may be gone by now)
      if (method === 'DELETE') { store.delete(user, id); return {}; }
    } else if (c === 'versions' && method === 'GET') return rev ? store.load(user, id, Number(rev)) : { versions: store.versions(user, id) };
    throw new StoreError(404, 'Unknown request.');
  }

  function file(req, res, url) {
    const rel = decodeURIComponent(url.pathname).replace(/\/$/, '/index.html'), root = path.resolve(staticDir), at = path.resolve(root, '.' + rel);
    if (!at.startsWith(root + path.sep) || !fs.existsSync(at) || !fs.statSync(at).isFile()) { res.writeHead(404); return res.end('Not found'); }
    res.writeHead(200, { 'Content-Type': TYPES[path.extname(at)] ?? 'application/octet-stream', 'Cache-Control': 'no-cache' });
    fs.createReadStream(at).pipe(res);
  }

  return http.createServer(async (req, res) => {
    try {
      const url = new URL(req.url, 'http://local');
      if (!url.pathname.startsWith('/api/')) {
        if (staticDir && req.method === 'GET') return file(req, res, url);
        res.writeHead(404); return res.end('Not found');
      }
      send(res, 200, await api(req, url.pathname.slice(5).split('/').filter(Boolean)));
    } catch (e) {
      if (e instanceof StoreError) {
        if (e.status === 413) res.setHeader('Connection', 'close');   // (the rest of the request is not read)
        return send(res, e.status, { error: e.message, ...e.extra });
      }
      console.error(e);
      if (!res.headersSent) send(res, 500, { error: 'The server could not do that.' });
    }
  });
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const { dataDir, quota } = await import('./config.mjs');
  const at = process.argv.indexOf('--static'), port = Number(process.env.LOOPCAKE_PORT) || 8790;
  createServer({ store: new Store(dataDir, { quota }), staticDir: at > 0 ? process.argv[at + 1] : null })
    .listen(port, '127.0.0.1', () => console.log(`Loopcake cloud on http://127.0.0.1:${port}, data in ${dataDir}`));
}

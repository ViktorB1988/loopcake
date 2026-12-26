// The cloud dialog: sign in, accept an invite, the list of projects with their versions, a save conflict and the account.
const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const when = (ms) => new Date(ms).toLocaleString(undefined, { dateStyle: 'medium', timeStyle: 'short' });
const mb = (n) => (n / 1048576).toFixed(n < 1048576 ? 2 : 1) + ' MB';

export class CloudPanel {
  // host: { open(project, link) -> bool, current(tab = the one in front) -> { tab, name, song, data, link }, isOpen(tab), saved(tab, link, song), status(text, err) }
  constructor(box, api, host) {
    this.box = box; this.api = api; this.host = host; this.view = 0; this.queue = Promise.resolve();
    box.addEventListener('keydown', (e) => { if (e.key === 'Escape') this.close(); e.stopPropagation(); });
  }
  get isOpen() { return this.box.style.display === 'flex'; }
  close() { ++this.view; this.box.style.display = 'none'; this.box.replaceChildren(); }

  show(title, ...body) {
    const note = el('small', { className: 'note' });
    this.box.replaceChildren(el('div', { className: 'head' }, el('b', { textContent: title }),
      el('button', { type: 'button', textContent: '\u00d7', title: 'Close (Esc)', onclick: () => this.close() })), ...body, note);
    this.box.style.display = 'flex';
    (this.box.querySelector('input') ?? this.box.querySelector('button')).focus();
    return note;
  }
  button(label, action, props = {}) { const b = el('button', { type: 'button', textContent: label, ...props }); if (action) b.onclick = () => this.run(b, action); return b; }
  // One request at a time per button; its error is shown in the dialog. A dialog closed meanwhile stays closed.
  async run(button, action) {
    const view = ++this.view, had = this.api.user;
    button.disabled = true;
    try { await action(() => view === this.view); }
    catch (e) {
      if (view !== this.view) return;
      if (e.status === 401 && had && !this.api.user) return this.signIn(() => this.openList());   // the sign-in ran out
      this.fail(e);
    } finally { button.disabled = false; }
  }
  fail(e) {
    const note = this.box.querySelector('.note');
    if (note) { note.textContent = e.message; note.classList.add('err'); } else this.host.status(e.message, true);
  }
  form(fields, label, submit) {
    const ok = this.button(label, null, { type: 'submit' });
    const form = el('form', {}, ...fields.map(([text, input]) => el('label', {}, el('span', { textContent: text }), input)), ok);
    form.onsubmit = (e) => { e.preventDefault(); this.run(ok, submit); };
    return form;
  }

  signIn(then) {
    const name = el('input', { type: 'text', autocomplete: 'username', required: true }), pass = el('input', { type: 'password', autocomplete: 'current-password', required: true });
    this.show('Sign in to your cloud', this.form([['Name', name], ['Password', pass]], 'Sign in', async (still) => {
      await this.api.signIn(name.value.trim(), pass.value);
      if (still()) { this.close(); then(); }
    }), el('small', { textContent: 'Accounts are by invitation. A forgotten password needs a new invite link.' }));
  }

  async invite(token) {
    this.show('Your invitation', el('small', { textContent: 'Checking the link...' }));
    const view = ++this.view;
    let user;
    try { ({ user } = await this.api.invited(token)); }
    catch (e) { if (view === this.view) this.show('Your invitation').textContent = e.message; return; }
    if (view !== this.view) return;
    const name = el('input', { type: 'text', autocomplete: 'username', value: user, readOnly: true });
    const pass = el('input', { type: 'password', autocomplete: 'new-password', required: true, minLength: 10 }), again = pass.cloneNode();
    this.show('Choose a password', this.form([['Name', name], ['Password', pass], ['Again', again]], 'Create account', async (still) => {
      if (pass.value !== again.value) throw new Error('The two passwords differ.');
      await this.api.accept(token, pass.value);
      if (!still()) return;
      this.close(); this.host.status(`Signed in as ${user}. File > Save as > In cloud stores the open song.`);
    }), el('small', { textContent: 'At least 10 characters. Your projects are stored on this server, visible only to you.' }));
    pass.focus();
  }

  // Saves the song of `tab`; `copy` = as a new project, `rev` = over that revision, `where` = what the message calls the places,
  // `written` = where it is stored already. One upload after the other: a second press replaces what the first one stored.
  save({ tab = this.host.current().tab, ...options } = {}) { return this.after(() => this.upload(tab, options)); }
  // Every upload goes through here, the auto-save too, so that none starts from a revision another one is replacing.
  after(job) { return this.queue = this.queue.then(job).catch((e) => this.host.status(e.message, true)); }
  async upload(wanted, { copy = false, rev = null, where = 'the cloud', written = '' }) {
    const again = (more) => this.save({ tab: wanted, where, written, ...more });
    if (!this.api.user) return this.signIn(() => again());
    const { tab, name, song, data, link } = this.host.current(wanted);
    const failed = (text) => this.host.status(written ? `Saved to ${written}, but not to the cloud: ${text}` : text, true);
    this.host.status('Saving to the cloud...');
    try {
      const saved = await this.api.save(name, data, copy ? null : rev && link ? { ...link, rev } : link);
      this.host.saved(tab, saved, song);
      this.host.status(`Saved "${name}" to ${where}.`);
      if (this.isOpen) this.close();
    } catch (e) {
      if (e.status === 401) return this.signIn(() => again());
      if (e.status !== 412) return failed(e.message);
      // The dialog does not block the app: the answer only counts while the song is still open.
      const answer = (options) => (this.host.isOpen(tab) ? (this.close(), again(options)) : this.close());
      this.show('Changed somewhere else', el('p', { textContent: `The cloud has a newer version of "${name}" than the one you started from.` }),
        el('div', { className: 'row' }, this.button('Overwrite it', () => answer({ rev: e.data.rev })), this.button('Save as a new project', () => answer({ copy: true })),
          this.button('Cancel', () => this.close())),
        el('small', { textContent: 'An overwritten version stays in the list of earlier versions.' }));
      failed('it was changed there.');
    }
  }

  async openList() {
    if (!this.api.user) return this.signIn(() => this.openList());
    this.show('Open from cloud', el('small', { textContent: 'Loading...' }));
    const view = ++this.view;
    let projects;
    try { projects = await this.api.list(); }
    catch (e) { if (view !== this.view) return; if (e.status === 401) return this.signIn(() => this.openList()); return this.fail(e); }
    if (view !== this.view) return;
    const rows = projects.map((p) => {
      let sure = false;
      const remove = this.button('Delete', async (still) => {
        if (!sure) { sure = true; remove.textContent = 'Really delete?'; return; }
        await this.api.remove(p.id);
        if (still()) this.openList();
      });
      return el('div', { className: 'row' }, el('span', { textContent: p.name }), el('small', { textContent: when(p.modified) }),
        this.button('Open', (still) => this.load(p, null, still)), this.button('Versions', (still) => this.versions(p, still)), remove);
    });
    this.show('Open from cloud', ...(rows.length ? rows : [el('p', { textContent: 'Nothing stored yet. File > Save as > In cloud stores the open song.' })]));
  }
  async versions(p, still) {
    const list = await this.api.versions(p.id);
    if (!still()) return;
    this.show('Versions of ' + p.name, ...list.map((v, k) => el('div', { className: 'row' },
      el('span', { textContent: when(v.modified) + (k ? '' : ' (latest)') }), el('small', { textContent: mb(v.size) }), this.button('Open', (still) => this.load(p, v.rev, still)))),
    this.button('Back', () => this.openList()));
  }
  // An earlier version keeps the newest revision in its link: saving it then replaces the latest one without a conflict.
  async load(p, rev, still) {
    const got = await this.api.load(p.id, rev);
    if (!still()) return;
    const old = !!rev && rev !== p.rev;   // (not auto-saved over the latest one until it is saved by hand)
    if (this.host.open({ name: got.name, data: got.data }, { id: p.id, rev: p.rev, user: this.api.user, ...(old && { old }) })) this.close();
    else this.fail(new Error('This project could not be opened.'));
  }

  async account() {
    if (!this.api.user) return this.signIn(() => this.account());
    this.show('Cloud account', el('small', { textContent: 'Loading...' }));
    const view = ++this.view;
    let me;
    try { me = await this.api.me(); }
    catch (e) { if (view !== this.view) return; if (e.status === 401) return this.signIn(() => this.account()); return this.fail(e); }
    if (view !== this.view) return;
    const pass = el('input', { type: 'password', autocomplete: 'current-password', required: true });
    this.show('Cloud account', el('p', { textContent: `Signed in as ${me.user}. ${mb(me.used)} of ${mb(me.quota)} used.` }),
      this.button('Sign out', async () => { await this.api.signOut(); this.close(); this.host.status('Signed out of the cloud.'); }),
      el('details', {}, el('summary', { textContent: 'Delete my account' }), el('p', { textContent: 'Removes the account and every project stored in it. This cannot be undone.' }),
        this.form([['Password', pass]], 'Delete everything', async () => { await this.api.deleteAccount(pass.value); this.close(); this.host.status('The account and its projects are deleted.'); })));
    this.box.querySelector('button').focus();
  }
}

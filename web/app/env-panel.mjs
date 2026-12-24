// The envelope editor (as Source/EnvPanel.h): a draggable ADSR curve and four sliders, for a track, a take lane or a clip.
import { local, viewHeight } from './scale.mjs';
import * as M from '../model.mjs';
import * as S from './sound-model.mjs';
import * as E from './env-model.mjs';
import { C, alpha } from './palette.mjs';

const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const W = 260, H = 110, PAD = 7;
const f = Math.fround;

export class EnvPanel {
  // app: { history, soundEdit(song, mergeKey), locked() }
  constructor(box, app) {
    this.box = box; this.app = app; this.at = null; this.drags = 0; this.dragging = null;
    box.addEventListener('keydown', (e) => { if (e.key === 'Escape') this.close(); e.stopPropagation(); });
    window.addEventListener('pointerdown', (e) => { if (this.at && !box.contains(e.target) && !e.target.closest('#kbwrap, .menu')) this.close(); }, true);
  }
  get isOpen() { return !!this.at; }
  get song() { return this.app.history.current; }

  open(at, y = 120) {
    if (!S.exists(this.song, at) || !E.hasEnvelope(this.song.tracks[at.t].instrument)) return;
    this.at = at; this.dragging = null; ++this.drags; this.build(); this.box.style.display = 'flex'; this.refresh();
    this.box.style.top = Math.max(8, Math.min(local(y), viewHeight() - this.box.offsetHeight - 8)) + 'px';
  }
  close() { this.at = null; this.dragging = null; this.box.style.display = 'none'; }

  // What sounds now, and whether it is the target's own envelope.
  state() {
    const at = this.at, tr = this.song.tracks[at.t], own = at.lane !== undefined || at.clip !== undefined;
    const sound = own ? S.inherited(this.song, at).sound : tr;
    return { env: sound.env.custom ? sound.env : E.defaultEnv(tr.instrument, sound.resonance), custom: sound.env.custom };
  }

  set(changes, key) {
    if (this.app.locked()) return;
    const at = this.at, now = this.state().env;
    const env = { custom: true, attack: f(now.attack), decay: f(now.decay), sustain: f(now.sustain), release: f(now.release) };
    for (const [k, v] of Object.entries(changes)) env[k] = f(v);
    let song = this.song;
    if (at.lane === undefined && at.clip === undefined) song = M.changeTrack(song, at.t, (tr) => { tr.env = env; }).song;
    else {
      if (!S.ownBlock(song, at)?.ownSound) song = S.setOwn(song, at, 'sound', true);
      song = S.changeBlock(song, at, (b) => { b.env = env; });
    }
    this.app.soundEdit(song, key);
    this.refresh();
  }
  reset() {
    if (this.app.locked()) return;
    const at = this.at;
    const song = at.lane === undefined && at.clip === undefined ? M.changeTrack(this.song, at.t, (tr) => { tr.env = M.newEnv(); }).song
      : S.ownBlock(this.song, at)?.ownSound ? S.changeBlock(this.song, at, (b) => { b.env = M.newEnv(); }) : null;
    if (song) this.app.soundEdit(song, null);
    this.refresh();
  }

  build() {
    const at = this.at, tr = this.song.tracks[at.t];
    const what = at.clip !== undefined ? 'clip' : at.lane !== undefined ? 'lane ' + (at.lane + 1) : tr.name;
    this.title = el('b', { textContent: 'Envelope \u00b7 ' + what });
    const head = el('div', { className: 'head' }, this.title, el('button', { type: 'button', textContent: '\u00d7', title: 'Close (Esc)', onclick: () => this.close() }));
    this.canvas = el('canvas', { width: (W + 2 * PAD) * 2, height: (H + 2 * PAD) * 2 });
    this.canvas.style.width = W + 2 * PAD + 'px'; this.canvas.style.height = H + 2 * PAD + 'px';
    this.rows = ['attack', 'decay', 'sustain', 'release'].map((key) => {
      const input = el('input', { type: 'range', min: 0, max: 1, step: 0.001 }), out = el('output');
      input.oninput = () => this.set({ [key]: E.fromSlider(key, +input.value) }, 'env' + this.drags);
      input.onchange = () => { ++this.drags; input.blur(); };
      return { key, input, out, row: el('label', {}, el('span', { textContent: key[0].toUpperCase() + key.slice(1) }), input, out) };
    });
    this.resetButton = el('button', { type: 'button', textContent: "Reset to the instrument's own envelope", onclick: () => this.reset() });
    this.box.replaceChildren(head, this.canvas, ...this.rows.map((r) => r.row), this.resetButton);

    const pos = (e) => { const r = this.canvas.getBoundingClientRect(); return [local(e.clientX - r.left) - PAD, local(e.clientY - r.top) - PAD]; };
    this.canvas.onpointerdown = (e) => {
      const [x, y] = pos(e), points = E.curve(this.state().env, W, H);
      const near = [1, 2, 4].map((k) => [Math.hypot(points[k][0] - x, points[k][1] - y), k]).sort((a, b) => a[0] - b[0])[0];
      if (near[0] > 30) return;
      this.dragging = near[1]; this.canvas.setPointerCapture(e.pointerId);
    };
    this.canvas.onpointermove = (e) => {
      if (!this.dragging) return;
      const [x, y] = pos(e);
      this.set(E.drag(this.state().env, this.dragging, x, y, W, H), 'env' + this.drags);
    };
    this.canvas.onpointerup = this.canvas.onpointercancel = () => { if (this.dragging) { this.dragging = null; ++this.drags; } };
  }

  refresh() {
    if (!this.at) return;
    if (!S.exists(this.song, this.at) || !E.hasEnvelope(this.song.tracks[this.at.t].instrument)) return this.close();
    const { env, custom } = this.state();
    for (const r of this.rows) {
      if (document.activeElement !== r.input) r.input.value = E.toSlider(r.key, env[r.key]);
      r.out.textContent = r.key === 'sustain' ? Math.round(env.sustain * 100) + '%' : E.timeText(env[r.key]);
    }
    this.resetButton.disabled = !custom;
    const ctx = this.canvas.getContext('2d'), points = E.curve(env, W, H);
    ctx.setTransform(2, 0, 0, 2, 0, 0); ctx.clearRect(0, 0, W + 2 * PAD, H + 2 * PAD); ctx.translate(PAD, PAD);
    ctx.beginPath(); points.forEach(([x, y], i) => (i ? ctx.lineTo(x, y) : ctx.moveTo(x, y)));
    ctx.fillStyle = alpha(C.accent, 0.18); ctx.fill();
    ctx.strokeStyle = custom ? C.accent : C.dim; ctx.lineWidth = 2; ctx.stroke();
    for (const k of [1, 2, 4]) { ctx.beginPath(); ctx.arc(points[k][0], points[k][1], 5, 0, 7); ctx.fillStyle = C.text; ctx.fill(); }
  }
}

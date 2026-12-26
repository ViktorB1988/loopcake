// The floating sound panel: the insert effects of a track, or the own settings (tone, pan, arpeggiator, effects) of a take
// lane or a clip, each with an "Override" switch. Every change is applied at once.
import * as M from '../model.mjs';
import * as S from './sound-model.mjs';

const PATTERNS = ['Up', 'Down', 'Up and down', 'Random', 'As played', 'Down and up', 'Up and down (ends twice)', 'Converge', 'Diverge', 'Chord'];
const RATES = ['1/4', '1/8', '1/16', '1/32', '1/2', '1/4 triplet', '1/8 triplet', '1/16 triplet', '1/8 dotted', '1/4 dotted', '1/16 dotted'];
const SLOW_TO_FAST = [4, 9, 0, 5, 8, 1, 6, 10, 2, 7, 3];

const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };

export class SoundPanel {
  // app: { history, soundEdit(song, mergeKey), locked() }
  constructor(box, app) {
    this.box = box; this.app = app; this.at = null; this.drags = 0; this.dragging = false;
    box.addEventListener('keydown', (e) => { if (e.key === 'Escape') this.close(); e.stopPropagation(); });
  }
  get isOpen() { return !!this.at; }
  get song() { return this.app.history.current; }
  open(at) { this.at = at; this.dragging = false; ++this.drags; this.box.style.display = 'flex'; this.render(); }
  close() { this.at = null; this.dragging = false; this.box.style.display = 'none'; }
  refresh() {
    if (!this.at || this.dragging) return;
    if (!S.exists(this.song, this.at)) return this.close();
    this.render();
  }
  apply(song, key = null) { if (!this.app.locked()) this.app.soundEdit(song, key); }
  change(fn, key) { this.apply(S.changeBlock(this.song, this.at, fn), key); }

  // A labelled slider; one drag is one undo step.
  slider(label, value, min, max, text, set, enabled = true) {
    const input = el('input', { type: 'range', min, max, step: 0.01, value, disabled: !enabled }), out = el('output', { textContent: text(value) });
    input.oninput = () => { this.dragging = true; out.textContent = text(+input.value); set(+input.value, 'snd' + this.drags); };
    input.onchange = () => { this.dragging = false; ++this.drags; input.blur(); this.refresh(); };
    return el('label', {}, el('span', { textContent: label }), input, out);
  }
  select(label, value, options, set, enabled = true) {
    const sel = el('select', { disabled: !enabled }, ...options.map(([v, name]) => el('option', { value: v, textContent: name })));
    sel.value = value; sel.onchange = () => { set(+sel.value); sel.blur(); };
    return el('label', {}, el('span', { textContent: label }), sel);
  }

  render() {
    const at = this.at, song = this.song, tr = song.tracks[at.t], own = at.lane !== undefined || at.clip !== undefined;
    const now = own ? S.inherited(song, at) : null, block = own ? S.ownBlock(song, at) : null;
    const what = at.clip !== undefined ? `Sound of clip "${tr.clips[at.clip].name || 'Clip ' + (at.clip + 1)}"`
      : at.lane !== undefined ? `${{ pan: 'Pan', arp: 'Arpeggiator' }[at.part] ?? 'Sound'} of lane ${at.lane + 1}` : 'Effects';
    const scroll = this.box.scrollTop;
    this.box.replaceChildren(el('div', { className: 'head' }, el('b', { textContent: `${what} \u00b7 ${tr.name}` }),
      el('button', { type: 'button', textContent: '\u00d7', title: 'Close (Esc)', onclick: () => this.close() })));
    const section = (title, part, body) => {
      if (at.part && at.part !== part) return;
      const on = !!block?.[{ sound: 'ownSound', pan: 'ownPan', arp: 'ownArp', fx: 'ownFx' }[part]];
      const check = el('input', { type: 'checkbox', checked: on });
      check.onchange = () => this.apply(S.setOwn(this.song, at, part, check.checked));
      this.box.append(el('h3', {}, el('span', { textContent: title }), el('label', {}, check, ' Override')), ...body(on));
    };
    const pct = (v) => Math.round(v * 100) + '%';
    if (own) {
      const synth = M.INSTRUMENTS[tr.instrument] === 'synth';
      section('Tone', 'sound', (on) => [
        this.slider(synth ? 'Cutoff' : 'Tone', now.sound.cutoff, 0, 1, pct, (v, k) => this.change((b) => { b.cutoff = Math.fround(v); }, k), on),
        this.slider(synth ? 'Res' : 'Decay', now.sound.resonance, 0, 1, pct, (v, k) => this.change((b) => { b.resonance = Math.fround(v); }, k), on)]);
      section('Pan', 'pan', (on) => [this.slider('Pan', now.pan, -1, 1, (v) => (Math.abs(v) < 0.005 ? 'C' : (v < 0 ? 'L ' : 'R ') + Math.round(Math.abs(v) * 100)),
        (v, k) => this.change((b) => { b.pan = Math.fround(v); }, k), on)]);
      section('Arpeggiator', 'arp', (on) => {
        const a = now.arp, set = (changes, key) => this.change((b) => { Object.assign(b.arp, changes); }, key);
        const onBox = el('input', { type: 'checkbox', checked: a.on, disabled: !on });
        onBox.onchange = () => set({ on: onBox.checked });
        return [el('label', {}, el('span', { textContent: 'On' }), onBox),
          this.select('Pattern', a.pattern, PATTERNS.map((n, i) => [i, n]), (v) => set({ pattern: v }), on),
          this.select('Rate', a.rate, SLOW_TO_FAST.map((i) => [i, RATES[i]]), (v) => set({ rate: v }), on),
          this.select('Octaves', a.octaves, [[1, '1'], [2, '2'], [3, '3']], (v) => set({ octaves: v }), on),
          this.slider('Gate', a.gate, 0.1, 1, pct, (v, k) => set({ gate: Math.fround(v) }, k), on)];
      });
      section('Effects', 'fx', (on) => this.effects(on ? block.effects : now.effects, on));
    } else this.box.append(...this.effects(tr.effects, true));
    this.box.scrollTop = scroll;
  }

  effects(list, enabled) {
    const edit = (fn, key) => this.change((b, tr) => fn(S.effectList(b, tr)), key);
    const out = list.map((slot, i) => {
      const info = S.EFFECT_INFO[slot.type];
      const button = (textContent, title, fn, ok = true) => el('button', { type: 'button', textContent, title, disabled: !enabled || !ok, onclick: () => edit(fn) });
      const card = el('div', { className: 'card' + (slot.bypass ? ' off' : '') }, el('div', { className: 'head' },
        el('b', { textContent: `${i + 1}  ${info ? info.name : slot.vstName || 'Plugin'}` }),
        button(slot.bypass ? 'Off' : 'On', 'Bypass', (l) => { l[i].bypass = !l[i].bypass; }),
        button('\u2191', 'Earlier in the chain', (l) => { l.splice(i - 1, 0, ...l.splice(i, 1)); }, i > 0),
        button('\u2193', 'Later in the chain', (l) => { l.splice(i + 1, 0, ...l.splice(i, 1)); }, i < list.length - 1),
        button('\u00d7', 'Remove', (l) => { l.splice(i, 1); })));
      if (info) info.params.forEach((name, k) => card.append(this.slider(name, slot.p[k], 0, 1, (v) => S.paramText(slot.type, k, v),
        (v, key) => edit((l) => { l[i].p[k] = Math.fround(v); }, key), enabled)));
      else card.append(el('small', { textContent: 'VST plugins only play in the desktop app.' }));
      return card;
    });
    if (enabled && list.length < M.MAX_EFFECTS)
      out.push(el('div', { className: 'add' }, ...S.EFFECT_INFO.slice(1).map((info, k) =>
        el('button', { type: 'button', textContent: '+ ' + info.name, onclick: () => edit((l) => { l.push(S.newEffect(k + 1)); }) }))));
    else if (!list.length) out.push(el('small', { textContent: 'No effects.' }));
    return out;
  }
}

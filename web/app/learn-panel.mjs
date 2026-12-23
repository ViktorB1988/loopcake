// The "MIDI learn" dialog (MidiLearnComponent): one row per action with Learn and Clear.
import { ACTIONS, describe } from './midi-learn.mjs';

const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };

export class LearnPanel {
  constructor(box, learn) {
    this.box = box; this.learn = learn; this.isOpen = false;
    box.addEventListener('keydown', (e) => { if (e.key === 'Escape') this.close(); e.stopPropagation(); });
  }
  open() { this.isOpen = true; this.learn.changed = () => this.render(); this.box.style.display = 'flex'; this.build(); this.render(); this.box.querySelector('button').focus(); }
  close() { this.isOpen = false; this.learn.stopLearning(); this.box.style.display = 'none'; }
  build() {
    this.rows = ACTIONS.map(([action, label]) => {
      const binding = el('small'), learn = el('button', { type: 'button', onclick: () => this.learn.learn(action) }),
        clear = el('button', { type: 'button', textContent: 'Clear', onclick: () => this.learn.clear(action) });
      return { action, binding, learn, clear, row: el('div', { className: 'row' }, el('span', { textContent: label }), binding, learn, clear) };
    });
    this.last = el('small');
    this.box.replaceChildren(
      el('div', { className: 'head' }, el('b', { textContent: 'MIDI learn' }), el('button', { type: 'button', textContent: '\u00d7', title: 'Close (Esc)', onclick: () => this.close() })),
      el('small', { textContent: 'Click Learn, then move a knob or press a button on your controller. Mappings are remembered per device.' }),
      ...this.rows.map((r) => r.row), this.last);
  }
  // Called for every MIDI message while open: only texts change.
  render() {
    for (const r of this.rows) {
      const learning = this.learn.learning === r.action;
      r.binding.textContent = learning ? 'move a control...' : describe(this.learn.map[r.action]);
      r.learn.textContent = learning ? 'Cancel' : 'Learn';
      r.clear.disabled = !this.learn.map[r.action];
    }
    this.last.textContent = 'Last message received: ' + (this.learn.last || 'none yet');
  }
}

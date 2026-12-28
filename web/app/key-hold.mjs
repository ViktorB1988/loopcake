// A key with two uses (as M in the desktop app): let go within half a second it does the short one, held the long one.
export class KeyHold {
  constructor(long, ms = 500) { this.long = long; this.ms = ms; this.timer = 0; this.fired = false; this.short = null; }
  // The key went down (not its auto repeat); `short` is what a short press does now.
  down(short) {
    if (this.timer || this.fired) return;
    this.short = short;
    this.timer = setTimeout(() => { this.timer = 0; this.fired = true; this.long(); }, this.ms);
  }
  up() {
    const short = this.timer ? this.short : null;
    this.drop();
    short?.();
  }
  // Forgotten without doing anything (the window lost the keyboard).
  drop() { clearTimeout(this.timer); this.timer = 0; this.fired = false; this.short = null; }
}

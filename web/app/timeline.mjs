// The timeline view: draws the song on a canvas and turns mouse and keyboard input into model edits (web/model.mjs).
// The song itself lives in `app.history`; during a drag the timeline shows a preview song and commits it on mouse up.
import { uiScale, local, pointIn } from './scale.mjs';
import * as M from '../model.mjs';
import { drawDrumIcon } from './drum-icons.mjs';
import { C, trackColour, pitchColour, alpha, blend } from './palette.mjs';
import { noteLevel } from './highlight.mjs';
import { View, RULER_H, SCROLL_W } from './timeline-geometry.mjs';
import { ContextMenus } from './context-menus.mjs';
import { TimelineTouch } from './touch.mjs';
import { popupMenu } from './popup.mjs';
import { dbText, decay } from './mixer.mjs';
import { hasOwnSound } from './sound-knobs.mjs';
import { drawLoopBar } from './loop-follow.mjs';
import { HIDDEN, SHOWN, EDIT, lineAt, points as autoPoints, hitPoint, valueAt, setPoints, addPoint, movePoint, drawLines } from './auto-lines.mjs';

const AUTO = { HIDDEN, SHOWN, EDIT };

// '#rrggbb' between two colours.
const mixHex = (a, b, k) => '#' + [1, 3, 5].map((i) => Math.round(parseInt(a.slice(i, i + 2), 16) * (1 - k) + parseInt(b.slice(i, i + 2), 16) * k).toString(16).padStart(2, '0')).join('');
const ROUND = (ctx, x, y, w, h, r) => { ctx.beginPath(); ctx.roundRect(x, y, w, h, r); };
// The colour of a muted track's fader: most of the saturation and more than half of the opacity gone.
const faded = (hex) => {
  const rgb = [1, 3, 5].map((i) => parseInt(hex.slice(i, i + 2), 16)), top = Math.max(...rgb);
  return `rgba(${rgb.map((c) => Math.round(top - (top - c) * 0.25)).join(',')},0.45)`;
};

const hasClipArp = (c) => !!c.over?.ownArp && !!c.over.arp.on;

export class Timeline {
  // app: { history, engine?, commit(result, label, mergeKey), position() -> beats, playing() }
  constructor(canvas, app) {
    this.loopClips = []; this.loopTrack = -1; this.loopLane = -1; this.loopKey = '';   // what Loop repeats (app.mjs showLoop)
    this.headerPicked = false; this.pickedLane = 0;   // the last click was on a header; the take lane clicked last
    this.canvas = canvas; this.app = app; this.view = new View();
    this.sel = [];            // selected clips [[track, clip], ...]
    this.drag = null; this.preview = null; this.marquee = null; this.hover = null; this.cursor = 'default';
    this.autoModes = [];      // per track: volume lines hidden / shown / editable
    this.levels = new Array(16).fill(0);   // what each track plays right now, shown inside its fader
    this.peaks = new Array(16).fill(0);
    this.drags = 0; this.menus = new ContextMenus(app, this); this.dropLine = null;
    this.touch = new TimelineTouch(this); this.touchUi = false;
    this.setSong(app.history.current);
    this.attach();
  }
  get song() { return this.preview ?? this.app.history.current; }
  setSong(song) { this.view.song = song; this.preview = null; this.view.clampScroll(); this.redraw(); }
  setSelection(sel) { this.sel = sel; this.redraw(); }
  // Scrolls so that a clip is in view (both ways).
  reveal(t, i) {
    const v = this.view, c = v.song.tracks[t]?.clips[i]; if (!c) return;
    const at = v.warp(c.start);
    if (at < v.viewStart || at > v.viewStart + v.visibleBeats() - 1) v.viewStart = Math.max(0, at - 1);
    const top = v.trackTop(t) + v.scrollY - RULER_H, h = v.blockH(t), vis = v.height - RULER_H;
    if (top < v.scrollY) v.scrollY = top; else if (top + h > v.scrollY + vis) v.scrollY = top + h - vis;
    v.clampScroll(); this.redraw();
  }
  // Page-flips the view when the playhead runs off the right edge (or is left of it).
  follow(beat) {
    const v = this.view, at = v.warp(beat);
    if (at > v.viewStart + v.visibleBeats() - 0.5 || at < v.viewStart) { v.viewStart = Math.max(0, at - 1); this.redraw(); }
  }
  // "Follow line": the position line stays in the middle (clamped at the start of the song).
  centre(beat) {
    const v = this.view, want = Math.max(0, v.warp(Math.max(0, beat)) - (v.width - v.headerW) / v.ppb / 2);
    const at = Math.round(want * v.ppb) / v.ppb;   // whole pixels
    if (Math.abs(at - v.viewStart) * v.ppb >= 0.5) { v.viewStart = at; this.redraw(); }
  }
  // peaks: [0..15] the tracks
  meters(peaks) {   // the faders glide after the level: a soft rise, a slow fall
    if (!peaks) return;
    this.peaks = this.peaks.map((level, t) => decay(level, peaks[t]));
    this.levels = this.levels.map((shown, t) => {
      const to = this.peaks[t], next = shown + (to - shown) * (to > shown ? 0.22 : 0.07);
      return next < 0.002 && to < 0.002 ? 0 : next;
    });
  }
  isSel(t, i) { return this.sel.some(([a, b]) => a === t && b === i); }
  // Something dragged in from a panel: where it would land ({ t, lane, beat }; t == number of tracks: a new one), or null.
  dropSpot(clientX, clientY) {
    if (document.elementFromPoint(clientX, clientY) !== this.canvas) return null;
    const v = this.view, { x, y } = pointIn(this.canvas, { clientX, clientY });
    if (x < v.headerW || y < RULER_H || this.app.locked()) return null;
    const over = v.trackAt(y), t = over < 0 ? v.song.tracks.length : over;
    const lane = over >= 0 && !v.isCollapsed(t) ? v.laneAt(t, y) : 0, grid = v.snapStep(false);
    return { t, lane, beat: Math.max(0, Math.floor(v.xToBeat(x) / grid) * grid) };
  }
  // Its outline there: { t, lane, beat, length }, or null.
  showDrop(ghost) { this.ghost = ghost; this.redraw(); }
  drawDrop(ctx) {
    const g = this.ghost, v = this.view;
    if (!g) return;
    const fresh = g.t >= v.song.tracks.length, y = fresh ? v.trackTop(v.song.tracks.length) : v.clipTop(g.t, g.lane), h = fresh ? 40 : v.laneH(g.t);
    const x = v.beatToX(g.beat), w = v.beatToX(g.beat + g.length) - x;
    ctx.save(); ctx.beginPath(); ctx.rect(v.headerW, RULER_H, v.width - v.headerW, v.height - RULER_H); ctx.clip();
    ROUND(ctx, x, y + 2, w, h - 4, 5);
    ctx.fillStyle = alpha(C.accent, 0.25); ctx.fill(); ctx.strokeStyle = C.accent; ctx.lineWidth = 1.5; ctx.stroke();
    ctx.restore();
  }

  resize() {
    const r = this.canvas.getBoundingClientRect(), dpr = (window.devicePixelRatio || 1) * uiScale;
    const width = local(r.width), height = local(r.height);
    this.canvas.width = Math.round(width * dpr); this.canvas.height = Math.round(height * dpr);
    this.view.width = width; this.view.height = height; this.dpr = dpr;
    this.view.clampScroll();
    // Setting the size empties the canvas: draw at once, or a blank frame is shown (the panels below flicker it).
    if (this.view.song) this.draw(); else this.redraw();
  }
  redraw() { if (!this.queued) { this.queued = true; requestAnimationFrame(() => { this.queued = false; this.draw(); }); } }

  // ---- drawing --------------------------------------------------------------------------------------------------
  draw() {
    const v = this.view, ctx = this.canvas.getContext('2d'), song = this.song;
    const live = this.app.liveTake?.() ?? null;
    v.live = live && { t: live.t, lanes: Math.max(0, ...live.takes.map((k) => k.lane + 1)) };
    v.song = song; v.clampScroll();
    ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    ctx.fillStyle = C.bg; ctx.fillRect(0, 0, v.width, v.height);
    ctx.font = '12px system-ui, sans-serif'; ctx.textBaseline = 'middle';
    // tracks (clipped below the ruler)
    ctx.save(); ctx.beginPath(); ctx.rect(0, RULER_H, v.width, v.height - RULER_H); ctx.clip();
    song.tracks.forEach((tr, t) => this.drawTrack(ctx, t, tr, live?.t === t ? live.takes : null));
    this.drawArmedFrame(ctx, song);
    this.drawHint(ctx);
    this.drawSections(ctx);
    drawLines(ctx, v, song, this.autoModes);
    ctx.restore();
    this.drawDrop(ctx);
    this.drawRuler(ctx);
    this.drawPlayhead(ctx);
    if (this.marquee) {
      const m = this.marquee;
      ctx.fillStyle = alpha(C.accent, 0.15); ctx.strokeStyle = C.accent; ctx.lineWidth = 1;
      ctx.fillRect(m.x0, m.y0, m.x1 - m.x0, m.y1 - m.y0); ctx.strokeRect(m.x0 + .5, m.y0 + .5, m.x1 - m.x0, m.y1 - m.y0);
    }
    if (this.dropLine !== null) { ctx.fillStyle = C.armedMark; ctx.fillRect(0, this.dropLine - 2, v.width, 4); }
    if (this.touchUi || v.rail) this.drawHandles(ctx);
    this.drawScrollbar(ctx);
    this.app.drawn?.();
  }

  // The highlighted track: a line above and below it (the marker makes the left side); it goes on to the right.
  drawArmedFrame(ctx, song) {
    const v = this.view, t = this.app.armed;
    if (!song.tracks[t]) return;
    ctx.fillStyle = alpha(this.app.locked?.() ? C.recording : C.armedMark, 0.7);
    for (const y of [v.trackTop(t), v.trackTop(t) + v.blockH(t) - 2]) ctx.fillRect(0, y, v.width, 2);
  }

  // Large grips on the selected clips, for fingers.
  drawHandles(ctx) {
    const v = this.view;
    ctx.save(); ctx.beginPath(); ctx.rect(v.headerW, RULER_H, v.width - v.headerW, v.height); ctx.clip();
    for (const [t, i] of this.sel) {
      const c = this.song.tracks[t]?.clips[i]; if (!c || v.inCollapsedSection(t, c)) continue;
      const r = v.clipRect(t, i), h = Math.min(40, r.h - 6);
      for (const x of [r.x, r.x + r.w]) {
        ROUND(ctx, x - 7, r.y + (r.h - h) / 2, 14, h, 6); ctx.fillStyle = C.text; ctx.fill();
        ctx.fillStyle = C.deep; ctx.fillRect(x - 1, r.y + (r.h - h) / 2 + 9, 2, h - 18);
      }
    }
    ctx.restore();
  }

  drawTrack(ctx, t, tr, takes) {
    const v = this.view, top = v.trackTop(t), h = v.blockH(t), lh = v.laneH(t);
    if (top > v.height || top + h < RULER_H) return;
    const col = trackColour(tr), coll = v.isCollapsed(t), lanes = v.laneCount(t), armed = this.app.armed === t, rail = v.rail;
    const solos = this.app.soloLanes;
    // lane backgrounds + grid
    for (let l = 0; l < lanes; ++l) {
      ctx.fillStyle = armed ? C.laneLit : C.laneSunk;
      ctx.fillRect(v.headerW, top + l * lh, v.width - v.headerW, lh - 1);
    }
    this.drawGrid(ctx, top, h);
    tr.clips.forEach((c, i) => { if (!v.inCollapsedSection(t, c)) this.drawClip(ctx, t, i, c, col); });
    if (takes) this.drawTakes(ctx, t, takes);
    if (tr.mute) { ctx.fillStyle = alpha(C.muteWash, 0.6); ctx.fillRect(v.headerW, top, v.width - v.headerW, h - 1); }   // dims clips and empty space alike
    // header
    ctx.fillStyle = armed ? C.headerArmed : C.bg; ctx.fillRect(0, top, v.headerW, h - 1);
    ctx.fillStyle = tr.mute ? C.dim : C.text; ctx.textAlign = 'left'; ctx.font = '13px system-ui, sans-serif';
    if (rail) {   // a colour edge and a short name
      ctx.fillStyle = col; ctx.fillRect(0, top, 4, h - 1);
      ctx.save(); ctx.beginPath(); ctx.rect(5, top, v.headerW - 6, 20); ctx.clip(); ctx.textAlign = 'center'; ctx.font = 'bold 11px system-ui, sans-serif';
      ctx.fillStyle = tr.mute ? C.dim : col; ctx.fillText((tr.name || 'T' + (t + 1)).slice(0, 7), v.headerW / 2 + 2, top + (coll ? 9 : 12)); ctx.restore(); ctx.textAlign = 'left';
    } else {
      const nameY = top + (v.roomy(t) ? 15 : 12);
      ctx.fillText(coll ? '\u25b8' : '\u25be', 7, nameY);
      const chip = this.loopLane < 1 || coll ? this.loopChip(t) : null, drums = M.INSTRUMENTS[tr.instrument] === 'drums';
      ctx.save(); ctx.beginPath(); ctx.rect(22, top, chip ? chip.x - 25 : v.headerW - 96, 24); ctx.clip();
      if (drums) drawDrumIcon(ctx, 0, 22, nameY - 8, 16, col);   // a drum before the name: seen at once which track is the beat
      ctx.fillText(tr.name || 'Track ' + (t + 1), drums ? 41 : 22, nameY); ctx.restore();
    }
    for (const r of v.headerRects(t)) {
      if (r.key === 'collapse') continue;
      if (r.key === 'instrument') {
        const name = M.INSTRUMENTS[tr.instrument] ?? '';
        ctx.save(); ctx.beginPath(); ctx.rect(r.x, r.y, r.w, r.h); ctx.clip();
        ctx.fillStyle = col; ctx.font = '11.5px system-ui, sans-serif'; ctx.fillText(name.charAt(0).toUpperCase() + name.slice(1), r.x, r.y + 8); ctx.restore();
        continue;
      }
      const lane = r.lane === undefined ? null : tr.laneSet[r.lane];
      const on = r.key === 'mute' ? tr.mute : r.key === 'solo' ? this.app.solo === t : r.key === 'arp' ? tr.arp.on
        : r.key === 'sound' ? hasOwnSound(tr) : r.key === 'auto' ? this.autoModes[t] === AUTO.EDIT
        : r.key === 'laneSolo' ? solos.has(t + ':' + r.lane)
        : !!lane && ((r.key === 'laneSound' && (lane.ownSound || lane.ownFx)) || (r.key === 'laneARP' && lane.ownArp && lane.arp.on)
          || (r.key === 'laneMute' && lane.muted) || (r.key === 'lanePan' && lane.ownPan));
      const label = { solo: 'S', mute: 'M', laneSolo: 'S', laneMute: 'M', arp: 'ARP', arpMore: '\u25be', sound: 'Sound', laneSound: 'Sound' }[r.key] ?? r.key.replace('lane', '');
      ctx.globalAlpha = r.off ? 0.45 : 1;
      ROUND(ctx, r.x, r.y, r.w, r.h, 4); ctx.fillStyle = on ? (r.key === 'mute' ? C.armedMark : C.accent) : C.control; ctx.fill();
      // some clip of the track (or lane) has an arpeggiator of its own: the ARP button is half filled
      if (!on && (r.key === 'arp' || r.key === 'laneARP') && tr.clips.some((c) => hasClipArp(c) && (r.key === 'arp' || c.lane === r.lane))) {
        ctx.fillStyle = alpha(C.accent, 0.5); ctx.fillRect(r.x, r.y + r.h / 2, r.w, r.h / 2);
      }
      ctx.fillStyle = on ? C.deep : C.dim; ctx.textAlign = 'center'; ctx.font = '10.5px system-ui, sans-serif';
      if (r.key === 'auto') {   // the little "volume line" icon
        const mode = this.autoModes[t] ?? AUTO.HIDDEN, has = tr.volumeAuto.length || tr.laneAuto.some((l) => l.length);
        if (mode === AUTO.SHOWN) { ctx.strokeStyle = C.accent; ctx.lineWidth = 1.5; ROUND(ctx, r.x + .75, r.y + .75, r.w - 1.5, r.h - 1.5, 3); ctx.stroke(); }
        ctx.strokeStyle = on ? C.deep : has || mode ? C.accent : C.dim; ctx.lineWidth = 1.6; ctx.beginPath();
        ctx.moveTo(r.x + 3, r.y + r.h - 4); ctx.lineTo(r.x + 8, r.y + r.h - 8); ctx.lineTo(r.x + 11, r.y + r.h - 6); ctx.lineTo(r.x + r.w - 3, r.y + 4); ctx.stroke();
        // (a hidden line still shapes the sound: a warning dot)
        if (has && !mode) { ctx.beginPath(); ctx.arc(r.x + r.w - 4, r.y + 4, 2.5, 0, 7); ctx.fillStyle = C.armedMark; ctx.fill(); }
      } else ctx.fillText(label, r.x + r.w / 2, r.y + r.h / 2 + 1);
      ctx.textAlign = 'left'; ctx.globalAlpha = 1;
    }
    ctx.font = '11px system-ui, sans-serif';
    if (!coll) for (let l = 1; l < lanes; ++l) {   // like the track's name
      ctx.fillStyle = tr.mute || tr.laneSet[l]?.muted ? C.dim : C.text;
      ctx.fillText('Lane ' + (l + 1), rail ? 10 : 22, top + l * lh + (v.roomy(t) ? 16 : 12));
    }
    for (const r of v.paramRects(t)) this.drawFader(ctx, t, r, tr, col);
    ctx.font = '12px system-ui, sans-serif';
    if (lanes > 1 && !coll) { ctx.fillStyle = alpha(C.gridBar, 0.35); for (let l = 1; l < lanes; ++l) ctx.fillRect(0, top + l * lh - 1, v.width, 1); }
    this.drawLoopChip(ctx, t);
    if (armed) { ctx.fillStyle = C.armedMark; ctx.fillRect(0, top, 5, h - 1); }   // the armed track: an amber marker
  }

  // A wedge that grows to the right, filled up to the level (the track's, or a lane's own), with what the track plays
  // lighting up inside it; while it is held, the level in dB.
  drawFader(ctx, t, r, tr, col) {
    const lane = r.lane === undefined ? null : tr.laneSet[r.lane];
    const volume = r.lane === undefined ? tr.volume : lane?.volume ?? 1;
    const level = Math.min(M.MAX_VOLUME, Math.max(0, volume)), x = r.x + M.gainToFader(level) * r.w, cy = r.y + r.h / 2;
    const silent = tr.mute || !!lane?.muted, colour = silent ? faded(col) : col;
    const wedge = new Path2D();
    wedge.moveTo(r.x, cy + 5); wedge.lineTo(r.x + r.w, cy + 5); wedge.lineTo(r.x + r.w, cy - 5); wedge.closePath();
    ctx.fillStyle = alpha(C.dim, 0.25); ctx.fill(wedge);
    const fillTo = (width, style, a) => {
      ctx.save(); ctx.beginPath(); ctx.rect(r.x, cy - 6, width, 12); ctx.clip();
      ctx.globalAlpha = a; ctx.fillStyle = style; ctx.fill(wedge); ctx.restore();
    };
    fillTo(x - r.x, colour, 0.45);
    const playing = r.lane === undefined ? this.levels[t] ?? 0 : 0;
    if (playing > 0.001) {   // the colour turns gradually too: to amber when loud, to red close to the top
      const part = (from, width) => Math.min(1, Math.max(0, (playing - from) / width));
      const bright = mixHex(col, '#ffffff', 0.2);
      fillTo(r.w * Math.sqrt(Math.min(1, playing)), part(0.9, 0.08) ? mixHex(C.armedMark, C.alert, part(0.9, 0.08)) : mixHex(bright, C.armedMark, part(0.62, 0.16)), silent ? 0.45 : 1);
    }
    ctx.fillStyle = alpha(C.dim, 0.7); ctx.fillRect(r.x + M.UNITY_FADER * r.w, cy - 2, 1, 7);   // 0 dB: to the right of it the fader boosts
    if (this.drag?.kind !== 'param' || this.drag.p.t !== t || this.drag.p.lane !== r.lane) return;
    const lx = Math.max(r.x, Math.min(r.x + r.w - 54, x - 27));
    ROUND(ctx, lx, r.y - 17, 54, 16, 3); ctx.fillStyle = C.bg; ctx.fill();
    ctx.fillStyle = C.text; ctx.font = '10.5px system-ui, sans-serif'; ctx.textAlign = 'center';
    ctx.fillText(dbText(level), lx + 27, r.y - 8.5); ctx.textAlign = 'left';
  }
  setParamAt(p, x, drag) {
    const value = M.faderToGain(M.snapUnity(this.view.paramValue(p, x)));   // (paramValue: the place along the fader)
    if (p.lane === undefined) this.app.setParam(p.t, p.key, value, drag);
    else this.app.setLaneVolume(p.t, p.lane, value, drag);
  }
  // Double click or double tap on a fader: back to the level it starts with (same undo step as the last press).
  resetParam(p) {
    if (p.lane === undefined) this.app.setParam(p.t, p.key, M.newTrack('').volume, this.drags);
    else this.app.setLaneVolume(p.t, p.lane, 1, this.drags);
  }

  drawGrid(ctx, top, h) {
    const v = this.view, bb = v.barBeats, first = Math.floor(v.viewStart), last = Math.ceil(v.xToBeat(v.width));
    const subs = v.ppb >= 80 ? 4 : v.ppb >= 28 ? 2 : 1;
    const hidden = v.squeezed(), inBlock = (b) => hidden.some((r) => b > r.s + 1e-9 && b < r.e - 1e-9);
    for (let b = first; b <= last; ++b) {
      if (inBlock(b)) continue;
      for (let s = subs; --s >= 0;) {   // finest lines first so the beat line draws over them
        if (!s) break;
        ctx.fillStyle = alpha(C.gridSub, 0.35); ctx.fillRect(Math.round(v.beatToX(b + s / subs)), top, 1, h - 1);
      }
      const bar = b % bb === 0;
      if (!bar && v.ppb < 12) continue;
      ctx.fillStyle = bar ? alpha(C.gridBar, 0.55) : alpha(C.gridBeat, 0.4);
      ctx.fillRect(Math.round(v.beatToX(b)), top, 1, h - 1);
    }
  }

  drawClip(ctx, t, i, c, col) {
    const v = this.view, r = v.clipRect(t, i);
    if (r.x > v.width || r.x + r.w < v.headerW) return;
    const sel = this.isSel(t, i), muted = c.muted || this.song.tracks[t].mute;
    const lit = this.app.armed === t, fade = muted ? 0.4 : 1, all = fade * (lit ? 1 : 0.75);   // as ClipStyle in the desktop app
    ctx.save(); ctx.beginPath(); ctx.rect(v.headerW, RULER_H, v.width - v.headerW, v.height); ctx.clip();
    ROUND(ctx, r.x, r.y, r.w, r.h, 4);
    ctx.fillStyle = alpha(col, sel ? 0.42 : (lit ? 0.12 : 0.08) * all); ctx.fill();
    ctx.strokeStyle = sel ? C.text : alpha(col, muted ? 0.7 * all : lit ? 0.85 : 0.7); ctx.lineWidth = sel ? 2 : 1; ctx.stroke();
    const bar = !v.isCollapsed(t);
    if (bar) { ctx.beginPath(); ctx.roundRect(r.x, r.y, r.w, 13, [4, 4, 0, 0]); ctx.fillStyle = alpha(col, 0.45 * (lit ? 1 : 0.85) * fade); ctx.fill(); }
    // mini note preview
    let lo = 127, hi = 0, any = false;
    M.forEachClipNote(c, (_a, _l, n) => { lo = Math.min(lo, n.pitch); hi = Math.max(hi, n.pitch); any = true; });
    if (any) {
      ctx.beginPath(); ctx.rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2); ctx.clip();
      const span = Math.max(11, hi - lo + 1), room = r.h - (bar ? 21 : 8), nh = Math.max(3, Math.min(5, room / span));
      const plays = this.app.isPlaying?.() && this.app.sounds(t, i, this.song), heard = plays ? this.app.heard() : 0;
      M.forEachClipNote(c, (abs, len, n) => {
        const x = v.beatToX(abs), w = Math.max(2, len * v.ppb - 1);
        if (x + w < v.headerW || x > v.width) return;
        const y = r.y + 4 + (bar ? 13 : 0) + (hi - n.pitch) * (room / span);
        const level = plays && !n.muted && !this.app.silenced?.(n) ? noteLevel(this.song, t, i, n.pitch, abs, len, heard, this.app.arpLevel) : 0;
        const base = pitchColour(n.pitch);   // (a note that plays right now is just a little lighter, no glow)
        ctx.fillStyle = n.muted ? alpha(C.text, 0.3) : blend(base, muted ? all : lit ? 0.9 : 0.75, mixHex(base, C.soundingNote, 0.55), level);
        ctx.beginPath(); ctx.roundRect(x, y - level / 2, w, nh + level, (nh + level) / 2); ctx.fill();
      });
    }
    ctx.restore();
    if (bar && r.w > 60) {   // labels at the right of the title: LOOP, sound settings of its own, an arpeggiator of its own
      let right = r.x + r.w - 4;
      const label = (text) => {
        if (right - 28 < r.x + 8) return;
        ctx.fillStyle = C.accent; ctx.fillRect(right - 28, r.y + 1.5, 28, 10);
        ctx.fillStyle = C.bg; ctx.font = 'bold 8.5px system-ui, sans-serif'; ctx.textAlign = 'center'; ctx.fillText(text, right - 14, r.y + 7); ctx.textAlign = 'left';
        right -= 31;
      };
      if (this.loopClips.some(([a, b]) => a === t && b === i)) label('LOOP');
      if (M.clipOverrides(c)) label('SND');
      if (hasClipArp(c)) label('ARP');
    }
    if (bar) {
      ctx.save(); ctx.beginPath(); ctx.rect(Math.max(r.x + 2, v.headerW), r.y, Math.max(0, r.x + r.w - 2 - Math.max(r.x + 2, v.headerW)), 13); ctx.clip();
      ctx.fillStyle = alpha(C.text, 0.95 * fade); ctx.textAlign = 'left'; ctx.font = '10.5px system-ui, sans-serif';
      ctx.fillText((c.loop > 0 ? '\u21bb ' : '') + (c.name || (v.laneCount(t) > 1 ? 'Take ' + (c.lane + 1) : 'Clip ' + (i + 1))), Math.max(r.x + 5, v.headerW + 5), r.y + 7);
      ctx.font = '12px system-ui, sans-serif'; ctx.restore();
    }
  }

  // The LOOP chip in a header: beside the track's name, or beside "Lane N". Null: this track has none.
  loopChip(t) {
    const v = this.view;
    if (t !== this.loopTrack || v.rail) return null;
    const lane = this.loopLane, coll = v.isCollapsed(t);
    if (lane >= 1 && !coll) {
      if (v.laneH(t) < 56 || lane >= v.laneCount(t)) return null;
      return { x: 70, y: v.clipTop(t, lane) + (v.roomy(t) ? 8 : 4) + 2, w: 34, h: 12 };
    }
    const w = lane === 0 ? 48 : 34;
    return { x: 22 + v.headerW - 96 - w, y: v.trackTop(t) + (v.roomy(t) ? 7 : 4) + 3, w, h: 12 };
  }
  loopChipHit(t, x, y) { const r = this.loopChip(t); return !!r && x >= r.x - 2 && x <= r.x + r.w + 2 && y >= r.y - 2 && y <= r.y + r.h + 2; }
  drawLoopChip(ctx, t) {
    const r = this.loopChip(t);
    if (!r) return;
    ROUND(ctx, r.x, r.y, r.w, r.h, 2.5); ctx.fillStyle = C.accent; ctx.fill();
    ctx.fillStyle = C.bg; ctx.font = 'bold 9px system-ui, sans-serif'; ctx.textAlign = 'center';
    ctx.fillText(this.loopLane === 0 && !this.view.isCollapsed(t) ? 'LOOP L1' : 'LOOP', r.x + r.w / 2, r.y + r.h / 2 + 0.5);
    ctx.textAlign = 'left'; ctx.font = '12px system-ui, sans-serif';
  }

  // The take being recorded: grows with the playhead, the notes appear as they are played.
  drawTakes(ctx, t, takes) {
    const v = this.view, coll = v.isCollapsed(t);
    // (whole octaves, at least three: a note higher or lower than the others does not make them jump)
    const pitches = takes.flatMap((k) => k.notes.map((n) => n.pitch));
    let lo = Math.floor((pitches.length ? Math.min(...pitches) : 60) / 12) * 12, hi = Math.floor((pitches.length ? Math.max(...pitches) : 71) / 12) * 12 + 11;
    for (let down = true; hi - lo + 1 < 36; down = !down) if (down) lo -= 12; else hi += 12;
    ctx.save(); ctx.beginPath(); ctx.rect(v.headerW, RULER_H, v.width - v.headerW, v.height); ctx.clip();
    for (const take of takes) {
      const x = v.beatToX(take.from), y = v.clipTop(t, take.lane), w = Math.max(0, v.beatToX(take.to) - x), h = v.laneH(t) - 3;
      ROUND(ctx, x, y, w, h, 4); ctx.fillStyle = alpha(C.recording, 0.12); ctx.fill();
      ctx.strokeStyle = alpha(C.recording, 0.7); ctx.lineWidth = 1; ctx.stroke();
      const bar = !coll && take.lane > 0;
      if (bar) {
        ctx.fillStyle = alpha(C.recording, 0.7); ctx.fillRect(x, y, w, 13);
        if (w > 45) { ctx.fillStyle = C.text; ctx.font = '10.5px system-ui, sans-serif'; ctx.fillText('Take ' + (take.lane + 1), Math.max(x + 5, v.headerW + 5), y + 7); }
      }
      const top = y + (coll ? 4 : 15), room = h - (coll ? 8 : 20);
      ctx.fillStyle = C.recording;
      for (const n of take.notes) ctx.fillRect(v.beatToX(n.start), top + (hi - n.pitch) * (room / (hi - lo)), Math.max(2, n.length * v.ppb), 3);
    }
    ctx.font = '12px system-ui, sans-serif'; ctx.restore();
  }

  drawSections(ctx) {
    const v = this.view;
    ctx.save(); ctx.beginPath(); ctx.rect(v.headerW, RULER_H, v.width - v.headerW, v.height); ctx.clip();
    this.song.sections.forEach((s) => {
      const r = v.sectionRect(s), tab = v.sectionLabelRect(s);
      if (s.collapsed) { ROUND(ctx, r.x + 1, r.y + 1, r.w - 2, r.h - 2, 5); ctx.fillStyle = alpha(C.accent, 0.28); ctx.fill(); }
      ctx.strokeStyle = alpha(C.accent, 0.85); ctx.lineWidth = 1.5; ctx.strokeRect(r.x + .5, r.y + .5, r.w, r.h);
      ROUND(ctx, tab.x, tab.y, tab.w, tab.h, 4); ctx.fillStyle = C.accent; ctx.fill();
      ctx.fillStyle = C.bg; ctx.font = '11px system-ui, sans-serif'; ctx.textAlign = 'left';
      ctx.fillText((s.collapsed ? '\u25b8 ' : '\u25be ') + s.name, tab.x + 4, tab.y + 9);
      ctx.font = '12px system-ui, sans-serif';
    });
    ctx.restore();
  }

  drawHint(ctx) {
    const v = this.view, y = v.trackTop(v.song.tracks.length) + 20;
    ctx.fillStyle = alpha(C.faint, 0.8); ctx.textAlign = 'center';
    ctx.fillText(v.rail ? 'Long press for more' : 'T adds a track   -   I changes the instrument   -   R records on the armed track', v.headerW + (v.width - v.headerW) / 2, y);
    ctx.textAlign = 'left';
  }

  drawRuler(ctx) {
    const v = this.view, song = this.song, bb = v.barBeats;
    ctx.fillStyle = C.bg; ctx.fillRect(0, 0, v.width, RULER_H);
    ctx.save(); ctx.beginPath(); ctx.rect(v.headerW, 0, v.width - v.headerW, RULER_H); ctx.clip();
    // Top row: the bar number. Bottom row: the beats of the bar, while there is room for them.
    const first = Math.floor(v.viewStart / bb), last = Math.ceil(v.xToBeat(v.width) / bb);
    const barStep = Math.max(1, Math.ceil(46 / (v.ppb * bb)));   // label every n-th bar when zoomed out
    const beats = v.ppb >= 13;
    ctx.textAlign = 'left';
    drawLoopBar(ctx, this.app.loopBar(), (b) => v.beatToX(b), 0, RULER_H, (a) => alpha(C.accent, a), C.accent);
    const hidden = v.squeezed();
    for (let k = first; k <= last; ++k) {
      const start = k * bb;
      if (hidden.some((r) => start >= r.s - 1e-9 && start < r.e - 1e-9)) continue;
      const x = Math.round(v.beatToX(start));
      if (beats || k % barStep === 0) {
        ctx.fillStyle = C.gridBar; ctx.fillRect(x, 4, 1, RULER_H - 4);
        ctx.fillStyle = C.dim; ctx.fillText(String(k + 1), x + 4, 12);
      }
      if (!beats) continue;
      ctx.font = '10px system-ui, sans-serif';
      for (let j = 0; j < bb - 1e-9; ++j) {
        const bx = Math.round(v.beatToX(start + j));
        if (j) { ctx.fillStyle = C.gridBeat; ctx.fillRect(bx, RULER_H - 16, 1, 15); }
        ctx.fillStyle = alpha(C.dim, 0.65); ctx.fillText(String(j + 1), bx + 4, 30);
      }
      ctx.font = '12px system-ui, sans-serif';
    }
    song.markers.forEach((m) => {   // section marker flags, in the top row
      const x = v.beatToX(m.beat);
      ROUND(ctx, x, 3, ctx.measureText(m.name).width + 10, 17, 4); ctx.fillStyle = C.armedMark; ctx.fill();
      ctx.fillStyle = C.deep; ctx.fillText(m.name, x + 5, 12);
    });
    ctx.restore();
    ctx.fillStyle = C.bg; ctx.fillRect(0, 0, v.headerW, RULER_H);
    ctx.fillStyle = C.dim; ctx.fillText(v.rail ? '+ Track' : '+ Add track', v.rail ? 8 : 12, RULER_H / 2);
    ctx.fillStyle = C.edge; ctx.fillRect(0, RULER_H - 1, v.width, 1);
  }

  drawPlayhead(ctx) {
    const v = this.view, x = v.beatToX(this.app.heard?.() ?? this.app.position());
    if (x < v.headerW - 1 || x > v.width) return;
    ctx.fillStyle = C.playhead; ctx.fillRect(Math.round(x), 0, 2, v.height);
    ctx.beginPath(); ctx.moveTo(x - 5, 0); ctx.lineTo(x + 7, 0); ctx.lineTo(x + 1, 8); ctx.fill();
  }

  drawScrollbar(ctx) {
    const v = this.view, total = v.contentHeight(), vis = v.height - RULER_H;
    if (total <= vis) return;
    const th = Math.max(24, vis * vis / total), ty = RULER_H + (vis - th) * (v.scrollY / v.maxScrollY());
    ROUND(ctx, v.width - SCROLL_W + 3, ty, 6, th, 3); ctx.fillStyle = alpha(C.gridBar, 0.5); ctx.fill();
  }

  // ---- input ----------------------------------------------------------------------------------------------------
  attach() {
    const c = this.canvas;
    const finger = (e) => e.pointerType === 'touch';
    c.addEventListener('pointerdown', (e) => { this.touchUi = finger(e); if (finger(e)) this.touch.down(e); else this.down(e); });
    c.addEventListener('pointermove', (e) => (finger(e) ? this.touch.move(e) : this.move(e)));
    c.addEventListener('pointerup', (e) => (finger(e) ? this.touch.up(e) : this.up(e)));
    c.addEventListener('pointercancel', (e) => (finger(e) ? this.touch.cancel(e) : this.cancel()));
    c.addEventListener('dblclick', (e) => this.dbl(e));
    c.addEventListener('wheel', (e) => this.wheel(e), { passive: false });
    c.addEventListener('contextmenu', (e) => e.preventDefault());
    new ResizeObserver(() => this.resize()).observe(c);
  }
  pos(e) { return pointIn(this.canvas, e); }

  down(e) {
    const { x, y } = this.pos(e), v = this.view, song = this.app.history.current;
    if (x >= v.headerW) {
      this.headerPicked = false;
      const t = v.trackAt(y);
      if (t >= 0) this.pickedLane = !v.isCollapsed(t) && v.laneCount(t) > 1 ? v.laneAt(t, y) : 0;
    }
    this.canvas.setPointerCapture(e.pointerId);
    this.canvas.focus();
    if (e.button === 2) return this.rightClick(e, x, y);
    if (e.button === 1) { e.preventDefault(); this.drag = { kind: 'pan', x, y, start: v.viewStart, sy: v.scrollY }; return; }
    const mk = v.hitMarker(x, y);
    if (mk >= 0) { this.drag = { kind: 'marker', k: mk, song, moved: false, x0: x }; return; }
    const sec = v.hitSection(x, y);
    if (sec) {
      if (sec.toggle) return this.menus.toggleSection(sec.k);
      this.sel = M.clipsInSection(song, song.sections[sec.k]); this.app.selectionChanged?.();
      this.drag = { kind: 'section', k: sec.k, song, x0: x, beat0: v.xToBeat(x), moved: false }; return this.redraw();
    }
    if (y < RULER_H && x >= v.headerW) {                                   // ruler: move the playhead
      this.drag = { kind: 'seek', beat: v.snap(v.xToBeat(x), e.altKey) };
      return this.app.seek(this.drag.beat);
    }
    if (x < v.headerW) {
      if (y < RULER_H) return this.app.addTrack();
      const p = v.hitParam(x, y);
      if (p) { this.drag = { kind: 'param', p, id: ++this.drags }; this.redraw(); return this.setParamAt(p, x, this.drags); }
      const t = v.trackAt(y);
      if (t >= 0 && !v.hitHeader(x, y)) this.drag = { kind: 'track', t, y0: y, to: -1 };   // the header itself can be dragged to reorder
      return this.headerDown(x, y, e);
    }
    if (this.autoDown(e, x, y)) return;
    const hit = v.hitClip(x, y);
    if (!hit) {
      const t = v.trackAt(y);
      if (t === -2 && x < v.headerW) return;
      // outside of any track the selection stays, unless a frame is dragged from there
      const outside = t < 0;
      this.drag = { kind: 'marquee', x0: x, y0: y, add: e.shiftKey, base: e.shiftKey ? this.sel : [], outside, moved: false };
      if (!e.shiftKey && !outside) this.sel = [];
      this.marquee = { x0: x, y0: y, x1: x, y1: y };
      return this.redraw();
    }
    const { t, i } = hit, edge = v.edgeOf(t, i, x);
    if (e.shiftKey) {
      this.sel = this.isSel(t, i) ? this.sel.filter(([a, b]) => !(a === t && b === i)) : [...this.sel, [t, i]];
      this.app.selectionChanged?.(); if (this.isSel(t, i)) this.app.clipClicked(t, i); return this.redraw();
    }
    if (!this.isSel(t, i)) this.sel = [[t, i]];
    this.app.selectionChanged?.();
    this.app.clipClicked(t, i);
    const c = song.tracks[t].clips[i];
    if (edge) this.drag = { kind: 'trim', edge, t, i, song, start: c.start, end: c.start + c.length, moved: false };
    else this.drag = { kind: 'move', song, sel: this.sel.map((p) => [...p]), x0: x, y0: y, beat0: v.xToBeat(x), t, i, moved: false, track0: t };
    this.redraw();
  }

  // Is this press (on the page) on a clip?
  clipUnder(e) { if (e.target !== this.canvas) return false; const { x, y } = this.pos(e); return !!this.view.hitClip(x, y); }

  rightClick(e, x, y) {
    const v = this.view;
    if (y < RULER_H) {
      if (x < v.headerW) return;
      const k = v.hitMarker(x, y);
      return k >= 0 ? this.menus.marker(e, k) : this.menus.ruler(e, v.xToBeat(x));
    }
    const sec = v.hitSection(x, y); if (sec) return this.menus.section(e, sec.k);
    const t = v.trackAt(y); if (t < 0) return;
    if (x < v.headerW) return this.menus.track(e, t);
    if (this.autoDown(e, x, y)) return;
    const hit = v.hitClip(x, y);
    if (hit) this.app.clipClicked(hit.t, hit.i);
    return hit ? this.menus.clip(e, hit.t, hit.i) : this.menus.lane(e, t, v.laneAt(t, y), v.xToBeat(x));
  }

  // Editing a volume line: true when the press belongs to it.
  autoDown(e, x, y) {
    const v = this.view, t = v.trackAt(y);
    if (t < 0 || x < v.headerW || this.autoModes[t] !== AUTO.EDIT || v.isCollapsed(t)) return false;
    if (this.app.locked()) return true;
    const song = this.app.history.current, lane = lineAt(v, t, y), pts = autoPoints(song.tracks[t], lane), hit = hitPoint(v, t, lane, pts, x, y);
    const commit = (next, label) => this.app.commit(setPoints(song, t, lane, next).song, label, true);
    if (hit >= 0 && (e.button === 2 || e.shiftKey)) { commit(pts.filter((_p, k) => k !== hit), 'Remove volume point'); return true; }
    if (e.button === 2) { if (pts.length) popupMenu(e.clientX, e.clientY, [['Clear volume line', () => commit([], 'Clear volume line')]]); return true; }
    if (e.button !== 0) return false;
    let next = pts, at = hit;
    if (hit < 0) {
      const beat = v.xToBeat(x);
      ({ pts: next, at } = addPoint(pts, e.ctrlKey || e.metaKey ? Math.max(0, beat) : v.snap(beat), valueAt(v, t, lane, y)));
      this.preview = setPoints(song, t, lane, next).song;
    }
    this.drag = { kind: 'auto', song, t, lane, k: at, pts: next, moved: hit < 0 };
    this.redraw();
    return true;
  }

  headerDown(x, y) {
    const v = this.view, t = v.trackAt(y);
    if (t < 0) return;
    if (this.loopChipHit(t, x, y)) return this.app.toggleLoopScope(t, this.loopLane);   // (the chip switches it off)
    const r = v.hitHeader(x, y), edit = (change, label) => this.app.edit(M.changeTrack(this.app.history.current, t, change), label);
    const below = this.canvas.getBoundingClientRect().top + (r ? r.y + r.h + 2 : 0) * uiScale;
    if (!r) {
      this.headerPicked = true;   // Loop then means the whole track, or the take lane clicked
      this.pickedLane = !v.isCollapsed(t) && v.laneCount(t) > 1 ? v.laneAt(t, y) : 0;
      return this.app.selectTrack(t);
    }
    if (r.off) return;
    if (r.key === 'laneMute') return edit((tr) => { this.ownLane(tr, r.lane).muted = !tr.laneSet[r.lane]?.muted; }, 'Mute lane');
    if (r.key === 'laneSolo') return this.app.toggleLaneSolo(t, r.lane);
    if (r.key === 'sound') return this.app.openSoundView(t);
    if (r.key === 'laneSound') return this.app.openSoundView(t, r.lane);
    if (r.lane !== undefined) return this.app.openSound({ t, lane: r.lane, part: r.key.replace('lane', '').toLowerCase() });   // Pan or ARP
    if (r.key === 'mute') return edit((tr) => { tr.mute = !tr.mute; }, 'Mute');
    if (r.key === 'collapse') return edit((tr) => { tr.collapsed = !tr.collapsed; }, 'Collapse');
    if (r.key === 'solo') return this.app.toggleSolo(t);
    if (r.key === 'auto') { this.autoModes[t] = ((this.autoModes[t] ?? AUTO.HIDDEN) + 1) % 3; return this.redraw(); }
    if (r.key === 'arp') return this.app.toggleArp(t);
    if (r.key === 'arpMore') return this.app.openArp(t, below);
    if (r.key === 'instrument') return this.app.pickInstrument(t, below);
  }

  // The settings block of a lane, filling the list up to it.
  ownLane(tr, l) { while (tr.laneSet.length <= l) tr.laneSet.push(M.newLane()); return tr.laneSet[l]; }

  move(e) {
    const { x, y } = this.pos(e), v = this.view, d = this.drag;
    if (!d) return this.hoverAt(x, y);
    if (d.kind === 'pan') { v.viewStart = d.start - (x - d.x) / v.ppb; v.scrollY = d.sy - (y - d.y); v.clampScroll(); return this.redraw(); }
    if (d.kind === 'marker' || d.kind === 'section') {
      if (!d.moved && Math.abs(x - d.x0) < 4) return;
      d.moved = true;
      const r = d.kind === 'marker' ? M.moveMarker(d.song, d.k, v.snap(v.xToBeat(x), e.altKey))
        : M.moveSection(d.song, d.k, v.snap(v.xToBeat(x), e.altKey) - v.snap(d.beat0, e.altKey));
      if (r && !(d.kind === 'section' && this.collides(r.song, M.clipsInSection(r.song, r.song.sections[d.k])))) this.preview = r.song;
      return this.redraw();
    }
    if (d.kind === 'track') {
      if (d.to < 0 && Math.abs(y - d.y0) < 8) return;
      const n = v.song.tracks.length, over = v.trackAt(y);
      d.to = over >= 0 ? over : y < d.y0 ? 0 : n - 1;
      this.dropLine = d.to > d.t ? v.trackTop(d.to) + v.blockH(d.to) : v.trackTop(d.to);
      return this.redraw();
    }
    if (d.kind === 'auto') {
      d.moved = true;
      const beat = v.xToBeat(Math.max(v.headerW, x));
      this.preview = setPoints(d.song, d.t, d.lane, movePoint(d.pts, d.k, e.ctrlKey || e.metaKey ? Math.max(0, beat) : v.snap(beat), valueAt(v, d.t, d.lane, y))).song;
      return this.redraw();
    }
    if (d.kind === 'param') return this.setParamAt(d.p, x, d.id);
    if (d.kind === 'seek') { d.beat = v.snap(v.xToBeat(Math.max(v.headerW, x)), e.altKey); return this.app.seek(d.beat); }
    if (d.kind === 'marquee') {
      if (d.outside && !d.moved && Math.hypot(x - d.x0, y - d.y0) < 4) return;
      d.moved = true;
      this.marquee = { x0: Math.min(d.x0, x), y0: Math.min(d.y0, y), x1: Math.max(d.x0, x), y1: Math.max(d.y0, y) };
      const inside = v.clipsIn(this.marquee);
      this.sel = [...d.base, ...inside.filter(([t, i]) => !d.base.some(([a, b]) => a === t && b === i))];
      return this.redraw();
    }
    if (d.kind === 'move') {
      if (!d.moved && Math.hypot(x - d.x0, y - d.y0) < 4) return;
      d.moved = true;
      const dT = Math.max(0, Math.min(d.song.tracks.length - 1, v.trackAt(y) < 0 ? d.track0 : v.trackAt(y))) - d.track0;
      const tn = d.track0 + dT, dL = v.dropLanes(tn, y, d.song.tracks[d.t].clips[d.i].lane, dT, d.sel.length > 1);
      const r = M.moveClipsTo(d.song, d.sel, this.dragDelta(d, x, e.altKey, dT, dL), dT, dL);
      if (r && !this.collides(r.song, r.placed)) { this.preview = r.song; this.sel = r.placed; this.dropOK = true; }
      else this.dropOK = false;
      return this.redraw();
    }
    if (d.kind === 'trim') {
      d.moved = true;
      const b = v.snap(v.xToBeat(x), e.altKey);
      const r = d.edge === 'r' ? M.trimClip(d.song, d.t, d.i, d.start, Math.max(d.start + 1, b)) : M.trimClip(d.song, d.t, d.i, Math.min(b, d.end - 1), d.end);
      if (r) { this.preview = r.song; this.dropOK = true; }
      return this.redraw();
    }
  }
  // How far a dragged clip or group goes sideways: freely, without a grid (the phone's chosen "Snap" still counts).
  // One clip goes to the free place nearest to where it is held (Alt: a clip that fits into a bar onto the start of a bar);
  // a group dragged sideways stops where one of its clips touches another.
  dragDelta(d, x, alt, dT, dL) {
    const v = this.view, held = d.song.tracks[d.t].clips[d.i];
    let delta = v.snapFixed !== null ? v.snap(v.xToBeat(x)) - v.snap(d.beat0) : v.xToBeat(x) - d.beat0;
    delta = Math.max(delta, -Math.min(...d.sel.map(([t, i]) => d.song.tracks[t].clips[i].start)));
    if (d.sel.length > 1) return !dT && !dL ? M.stopAtClips(d.song, d.sel, delta) : delta;
    let start = held.start + delta;
    if (alt && held.length <= v.barBeats + 1e-9) start = Math.max(0, Math.round(start / v.barBeats) * v.barBeats);
    const target = d.song.tracks[d.t + dT];
    if (target) start = M.freeClipStart(target.clips, start, held.length, dT ? -1 : d.i, false, held.lane + dL);
    return start - held.start;
  }
  heldBeat() { return this.drag?.kind === 'seek' ? this.drag.beat ?? null : null; }   // the position bar while it is held, else null
  collides(song, placed) {   // two clips on the same lane overlapping in time: refuse the drop
    for (const [t] of placed) {
      const cl = song.tracks[t].clips;
      for (let a = 0; a < cl.length; ++a) for (let b = a + 1; b < cl.length; ++b) if (cl[a].lane === cl[b].lane && M.clipsOverlap(cl[a], cl[b])) return true;
    }
    return false;
  }

  up() {
    const d = this.drag; this.drag = null;
    this.dropLine = null;
    if (d?.kind === 'marquee') { this.marquee = null; if (!d.outside || d.moved) this.app.selectionChanged?.(); return this.redraw(); }
    if (d?.kind === 'auto') {
      const song = this.preview; this.preview = null;
      if (d.moved && song) this.app.commit(song, 'Volume line', true);
      this.setSong(this.app.history.current);
      return this.redraw();
    }
    if (d?.kind === 'track') { if (d.to >= 0 && d.to !== d.t) this.app.moveTrack(d.t, d.to); return this.redraw(); }
    if (d?.kind === 'marker' || d?.kind === 'section') {
      const song = this.preview; this.preview = null;
      if (d.moved && song) { this.app.commit(song, d.kind === 'marker' ? 'Move marker' : 'Move section'); this.setSong(this.app.history.current); }
      else if (!d.moved && d.kind === 'marker') this.app.seek(d.song.markers[d.k].beat);
      return this.redraw();
    }
    if ((d?.kind === 'move' || d?.kind === 'trim') && d.moved && this.preview) {
      const song = this.preview; this.preview = null;
      if (this.dropOK) this.app.commit(song, d.kind === 'move' ? 'Move clips' : 'Trim clip');
      this.setSong(this.app.history.current);
    } else this.preview = null;
    this.redraw();
  }
  cancel() {
    if (this.drag?.kind === 'move') this.sel = this.drag.sel;   // (it points into the dropped preview)
    this.drag = null; this.marquee = null; this.preview = null; this.dropLine = null; this.redraw();
  }

  hoverAt(x, y) {
    const v = this.view; let cur = 'default';
    const hit = x >= v.headerW && y >= RULER_H ? v.hitClip(x, y) : null;
    if (hit) cur = v.edgeOf(hit.t, hit.i, x) ? 'ew-resize' : 'grab';
    else if (y < RULER_H && x >= v.headerW) cur = 'pointer';
    else if (x < v.headerW && y >= RULER_H) cur = v.hitHeader(x, y)?.off ? 'not-allowed' : 'pointer';
    const tip = x < v.headerW && v.hitHeader(x, y)?.off ? 'Not in the web version yet' : '';
    if (this.canvas.title !== tip) this.canvas.title = tip;
    if (cur !== this.cursor) { this.cursor = cur; this.canvas.style.cursor = cur; }
  }

  dbl(e) {   // double click on an empty lane: a new empty clip of one bar
    if (this.touchUi) return;   // (double tap is handled by the touch input)
    const { x, y } = this.pos(e), v = this.view;
    const p = x < v.headerW && v.hitParam(x, y);
    if (p) return this.resetParam(p);
    if (x < v.headerW || y < RULER_H || v.hitSection(x, y)) return;
    const hit = v.hitClip(x, y);
    if (hit) { this.sel = [[hit.t, hit.i]]; return this.app.openRoll(hit.t, hit.i); }
    const t = v.trackAt(y); if (t < 0) return;
    const bb = v.barBeats, start = Math.floor(v.xToBeat(x) / bb) * bb;
    const r = M.pasteClip(this.app.history.current, M.newClip(0, bb), t, start, v.laneAt(t, y));
    if (r) { this.app.commit(r.song, 'New clip'); this.sel = [[r.track, r.clip]]; this.app.selectionChanged?.(); }
  }

  wheel(e) {
    e.preventDefault();
    const { x } = this.pos(e), v = this.view;
    if (e.ctrlKey || e.metaKey) v.zoomAt(Math.exp(-e.deltaY * 0.0025), x);
    else if (e.shiftKey || Math.abs(e.deltaX) > Math.abs(e.deltaY)) v.viewStart += (e.deltaX || e.deltaY) / v.ppb;
    else v.scrollY += e.deltaY;
    v.clampScroll(); this.redraw();
  }

  // Keyboard commands on the selection; returns true when the key was used.
  key(e) {
    const song = this.app.history.current, k = e.key.toLowerCase(), ctrl = e.ctrlKey || e.metaKey;
    const valid = this.sel.filter(([t, i]) => song.tracks[t]?.clips[i]);
    if (ctrl && k === 'c') return this.app.copy();
    if (ctrl && k === 'x') return this.app.cut();
    if (ctrl && k === 'v') return this.app.paste();
    if (k === 'delete' || k === 'backspace') {
      const r = M.deleteClips(song, valid); if (!r) return false;
      this.sel = []; this.app.commit(r.song, 'Delete clips'); return true;   // (first: the clip numbers change)
    }
    if (ctrl && k === 'a') { this.sel = song.tracks.flatMap((tr, t) => tr.clips.map((_c, i) => [t, i])); this.redraw(); return true; }
    if (k === 'd' && valid.length) {
      let s = song; const placed = [];
      for (const [t, i] of [...valid].sort((a, b) => a[0] - b[0] || b[1] - a[1])) { const r = M.duplicateClip(s, t, i); if (r) { s = r.song; placed.push([r.track, r.clip]); } }
      this.sel = placed; this.app.commit(s, 'Duplicate clips'); return true;
    }
    if (k === 's' && !ctrl && valid.length) {                               // split at the playhead
      let s = song, n = 0;
      for (const [t, i] of [...valid].sort((a, b) => a[0] - b[0] || b[1] - a[1])) { const r = M.splitClip(s, t, i, this.app.position()); if (r) { s = r.song; ++n; } }
      if (!n) return false;
      this.sel = []; this.app.commit(s, 'Split clips'); return true;
    }
    if (k === 'enter' && valid.length) { this.app.openRoll(valid[0][0], valid[0][1]); return true; }
    if (k === 'm' && !ctrl && valid.length) {                               // mute / unmute clips
      const on = !valid.every(([t, i]) => song.tracks[t].clips[i].muted); let s = song;
      for (const [t, i] of valid) s = M.changeTrack(s, t, (tr) => { tr.clips[i].muted = on; })?.song ?? s;
      this.app.commit(s, 'Mute clips'); return true;
    }
    if (k === 'l' && !ctrl && valid.length) {                               // loop on/off
      let s = song; for (const [t, i] of valid) s = M.toggleLoop(s, t, i)?.song ?? s;
      this.app.commit(s, 'Loop clips'); return true;
    }
    return false;
  }
}

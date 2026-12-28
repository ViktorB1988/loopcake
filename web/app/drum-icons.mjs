// A small line drawing for each of the drum machine's 16 first sounds (port of Source/DrumIcons.h). Canvas only.

// (the added sounds wear the picture of their nearest relative)
const LIKE = [0, 12, 0, 1, 1, 3, 4, 4, 9, 9, 10, 15, 2, 2, 14, 11];
export const iconOf = (sound) => (sound >= 16 && sound < 32 ? LIKE[sound - 16] : sound);

// Draws sound `drum` into a square of `side` pixels at (x, y). Everything is on a 16 x 16 grid.
export function drawDrumIcon(ctx, drum, x, y, side, colour) {
  ctx.save();
  ctx.translate(x, y); ctx.scale(side / 16, side / 16);
  ctx.strokeStyle = colour; ctx.lineWidth = 1.25; ctx.lineCap = 'round'; ctx.lineJoin = 'round';
  ctx.beginPath();
  const line = (x1, y1, x2, y2) => { ctx.moveTo(x1, y1); ctx.lineTo(x2, y2); };
  const oval = (ex, ey, w, h) => { ctx.moveTo(ex + w, ey + h / 2); ctx.ellipse(ex + w / 2, ey + h / 2, w / 2, h / 2, 0, 0, Math.PI * 2); };
  const round = (rx, ry, w, h, r) => { ctx.moveTo(rx + r, ry); ctx.arcTo(rx + w, ry, rx + w, ry + h, r); ctx.arcTo(rx + w, ry + h, rx, ry + h, r); ctx.arcTo(rx, ry + h, rx, ry, r); ctx.arcTo(rx, ry, rx + w, ry, r); ctx.closePath(); };
  const shell = (sx, sy, w, h) => {   // a drum seen a little from above
    oval(sx, sy, w, 3.6); line(sx, sy + 1.8, sx, sy + h); line(sx + w, sy + 1.8, sx + w, sy + h);
    ctx.moveTo(sx, sy + h); ctx.quadraticCurveTo(sx + w / 2, sy + h + 3, sx + w, sy + h);
  };
  const cymbal = (cx, cy, w, h) => { ctx.moveTo(cx, cy); ctx.quadraticCurveTo(cx + w / 2, cy - h, cx + w, cy); ctx.closePath(); };
  const stand = (from) => { line(8, from, 8, 15); line(5, 15, 11, 15); };
  const d = iconOf(drum);
  switch (d) {
    case 0: oval(2, 1.5, 12, 12); oval(6, 5.5, 4, 4); line(3.5, 12, 1.5, 15); line(12.5, 12, 14.5, 15); break;   // kick
    case 1: case 13:   // snare: a flat drum with its wires (13: a brush over it)
      shell(2, 5, 12, 6.5);
      for (let k = 3.5; k < 12; k += 3) { line(k, 9.8, k + 1.5, 12); line(k + 1.5, 12, k + 3, 9.8); }
      if (d === 13) for (const k of [9, 11.5, 14]) line(8, 6, k, 1);
      break;
    case 2: oval(2, 6, 12, 7); line(1, 14, 14.5, 2); break;   // rim
    case 3: round(2.5, 6, 5, 9, 2.4); round(8.5, 6, 5, 9, 2.4); line(8, 1, 8, 4); line(3.5, 2, 5, 4.5); line(12.5, 2, 11, 4.5); break;   // clap
    case 4: case 5: {   // hi-hat: closed or open
      const gap = d === 5 ? 3 : 0.8;
      cymbal(2, 6 - gap, 12, 3);
      ctx.moveTo(2, 6 + gap); ctx.quadraticCurveTo(8, 9.5 + gap, 14, 6 + gap); ctx.closePath();
      stand(8 + gap);
      break;
    }
    case 6: shell(1, 3, 14, 9.5); break;   // toms: the lower, the bigger
    case 7: shell(2.5, 4, 11, 8); break;
    case 8: shell(4, 5, 8, 6.5); break;
    case 9:   // crash
      ctx.moveTo(2, 9); ctx.quadraticCurveTo(6.5, 3, 14, 5); ctx.closePath();
      stand(7); line(2.5, 1.5, 4, 3.5); line(8, 0.5, 8, 2.5); line(13.5, 1, 12, 3);
      break;
    case 10: cymbal(0.5, 8, 15, 5); oval(6.5, 3.5, 3, 2.5); stand(8); break;   // ride
    case 11: ctx.moveTo(5, 4); ctx.lineTo(11, 4); ctx.lineTo(14, 14.5); ctx.lineTo(2, 14.5); ctx.closePath(); round(6.5, 1, 3, 3, 1); break;   // cowbell
    case 12: oval(1.5, 1.5, 13, 13); ctx.moveTo(4, 8); ctx.quadraticCurveTo(6, 2.5, 8, 8); ctx.quadraticCurveTo(10, 13.5, 12, 8); break;   // 808 kick
    case 14: oval(4, 1, 8, 3); ctx.moveTo(4, 2.5); ctx.quadraticCurveTo(1.5, 7, 5.5, 15); ctx.lineTo(10.5, 15); ctx.quadraticCurveTo(14.5, 7, 12, 2.5); break;   // conga
    default:   // shaker: a tilted tube, moving
      ctx.save(); ctx.translate(8, 8.5); ctx.rotate(0.7); ctx.translate(-8, -8.5); round(5.5, 3, 5.5, 11, 2.7); ctx.restore();
      line(1, 4, 3, 2); line(1, 7.5, 4.5, 4); line(12, 14.5, 15, 11.5);
  }
  ctx.stroke();
  ctx.restore();
}

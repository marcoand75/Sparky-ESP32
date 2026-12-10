// The face of the robot, drawn in the browser exactly as the firmware draws it on
// the glass.
//
// This is a faithful port, line by line, of:
//   src/face/FaceRenderer.cpp  the superellipse, the eyelids, the pupil, the mouth
//   src/face/Decor.cpp         the decorations (hearts, tears, zzz, blush...)
//   src/face/FaceEngine.cpp    the composition (gaze, blink, wobble)
//   src/core/Color.h           the colours
//   src/core/MathUtil.h        the easing and the spring
//
// The numbers never come from the browser: the device sends them (/api/face/exprs
// for the catalogue, /api/face/live for the frame that is on the glass) and the
// browser only draws them. That is why the face here is the face of the robot and
// not a drawing of it.
//
// Everything is in face units (1 unit = 2.875 px, the origin at y = 129 px) and
// the canvas transform does the conversion: see withFaceUnits().

export const FU_PX = 2.875;
export const FU_ORIGIN_Y = 129;
export const SCREEN_W = 368;
export const SCREEN_H = 448;
export const STAGE_W = 128;

export const EYE_ANCHOR_LX = 40;
export const EYE_ANCHOR_RX = 88;
export const EYE_ANCHOR_Y = 32;
export const GAZE_PX_X = 12;
export const GAZE_PX_Y = 7;

const TAU = Math.PI * 2;
const DEG2RAD = 0.01745329252;

// ---- colours (src/core/Color.h) ------------------------------------------------

export const INK = {
  BLACK: 0x000000,
  WHITE: 0xFFFFFF,
  CYAN: 0x35E0FF,
  MINT: 0x50FFBE,
  GREEN: 0x5BE36A,
  LIME: 0xB6F04A,
  YELLOW: 0xFFD84A,
  AMBER: 0xFFB020,
  ORANGE: 0xFF8A3A,
  RED: 0xFF4030,
  CRIMSON: 0xE8203A,
  PINK: 0xFF5A96,
  ROSE: 0xFF9EBB,
  PURPLE: 0xB07CFF,
  LILAC: 0xC8B0FF,
  INDIGO: 0x8478E6,
  BLUE: 0x4F8CFF,
  SKY: 0x8FD0FF,
  ICE: 0xC4ECFF,
  GRAY: 0x8A93A6,
  DARK: 0x2A3040,
  BROWN: 0xA86A3C,
};

// The colours of the decorations (src/face/Decor.cpp).
export const DECOR_INK = {
  TEAR: 0x6FC3FF,
  HEART: 0xFF3B6B,
  CHEEK: 0xFF5A8A,
  TONGUE: 0xFF7A9C,
  STEAM: 0xD0D8E4,
};

function toRgb(c) {
  return [(c >> 16) & 255, (c >> 8) & 255, c & 255];
}

export function mixRgb(a, b, t) {
  if (t <= 0) return a;
  if (t >= 1) return b;
  const k = Math.floor(t * 256);
  const A = toRgb(a), B = toRgb(b);
  const ch = (i) => A[i] + (((B[i] - A[i]) * k) >> 8);
  return (ch(0) << 16) | (ch(1) << 8) | ch(2);
}

export const lighten = (c, t) => mixRgb(c, 0xffffff, t);
export const darken = (c, t) => mixRgb(c, 0x000000, t);

export function hex(c) {
  return '#' + (c & 0xffffff).toString(16).padStart(6, '0');
}

// The colour of the glass for a canvas context.
export function css(c, alpha = 1) {
  const [r, g, b] = toRgb(c);
  return alpha >= 1 ? `rgb(${r},${g},${b})` : `rgba(${r},${g},${b},${alpha})`;
}

// A vertical gradient between two colours, from the row y0 to the row y1 (face units),
// exactly like Paint::gradient() of the firmware.
function gradient(ctx, top, bottom, y0, y1) {
  if (y1 <= y0) return css(top);
  const g = ctx.createLinearGradient(0, y0, 0, y1);
  g.addColorStop(0, css(top));
  g.addColorStop(1, css(bottom));
  return g;
}

// ---- maths (src/core/MathUtil.h) ------------------------------------------------

export const clampf = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
export const clamp01 = (v) => clampf(v, 0, 1);
export const lerpf = (a, b, t) => a + (b - a) * t;
export const smoothstepf = (e0, e1, x) => {
  const t = clamp01((x - e0) / (e1 - e0));
  return t * t * (3 - 2 * t);
};
const fract = (v) => v - Math.floor(v);

export const EASE = {
  LINEAR: 0,
  IN_OUT: 1,
  OUT: 2,
  OUT_BACK: 3,
  OUT_ELASTIC: 4,
  IN: 5,
};

export function ease(kind, t) {
  t = clamp01(t);
  switch (kind) {
    case EASE.IN_OUT:
      return t < 0.5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) * 0.5;
    case EASE.OUT: {
      const u = 1 - t;
      return 1 - u * u * u;
    }
    case EASE.OUT_BACK: {
      const c1 = 1.70158, c3 = c1 + 1;
      const u = t - 1;
      return 1 + c3 * u * u * u + c1 * u * u;
    }
    case EASE.OUT_ELASTIC:
      if (t <= 0) return 0;
      if (t >= 1) return 1;
      return Math.pow(2, -10 * t) * Math.sin((t * 10 - 0.75) * (TAU / 3)) + 1;
    case EASE.IN:
      return t * t * t;
    default:
      return t;
  }
}

// The critically damped spring of the gaze (MathUtil.h).
export class Spring {
  constructor(pos = 0) {
    this.pos = pos;
    this.vel = 0;
  }
  update(target, omega, dt) {
    const x = omega * dt;
    const e = 1 / (1 + x + 0.48 * x * x + 0.235 * x * x * x);
    const d = this.pos - target;
    const tmp = (this.vel + omega * d) * dt;
    this.vel = (this.vel - omega * tmp) * e;
    this.pos = target + (d + tmp) * e;
    return this.pos;
  }
}

// ---- the outline of the eye (src/face/FaceRenderer.cpp) --------------------------

const COLS = 32;
const HALF = COLS / 2;
const EXPONENTS = [1.2, 1.5, 2, 2.5, 3, 3.5, 4, 5, 6, 7, 8, 10, 12, 16];
const colX = new Float64Array(COLS + 1);
let profile = null;

function initTables() {
  if (profile) return;
  for (let i = 0; i <= COLS; i++) colX[i] = -Math.cos(Math.PI * i / COLS);
  colX[0] = -1;
  colX[HALF] = 0;
  colX[COLS] = 1;
  profile = EXPONENTS.map((n) => {
    const row = new Float64Array(HALF + 1);
    for (let i = 0; i <= HALF; i++) {
      const t = Math.abs(colX[i]);
      const v = 1 - Math.pow(t, n);
      row[i] = v <= 0 ? 0 : Math.pow(v, 1 / n);
    }
    return row;
  });
}

// Tangent of a small angle (the slope of an eyelid), without Math.tan().
function tanDeg(deg) {
  const x = clampf(deg, -60, 60) * DEG2RAD;
  const x2 = x * x;
  return x * (1 + x2 * (0.333333 + x2 * (0.133333 + x2 * 0.053968)));
}

// The heights of the outline for the exponent n, HALF + 1 numbers.
function profileFor(n) {
  initTables();
  n = clampf(n, EXPONENTS[0], EXPONENTS[EXPONENTS.length - 1]);
  let e = 0;
  while (e < EXPONENTS.length - 2 && n > EXPONENTS[e + 1]) e++;
  const t = (n - EXPONENTS[e]) / (EXPONENTS[e + 1] - EXPONENTS[e]);
  const out = new Float64Array(HALF + 1);
  for (let i = 0; i <= HALF; i++) out[i] = profile[e][i] + (profile[e + 1][i] - profile[e][i]) * t;
  return out;
}

// The outline of the eye: the superellipse cut by the two eyelids. Returns the points
// (x, y) in face units, 2 * (COLS + 1) of them, or null when there is nothing to draw.
export function eyeOutline(cx, cy, p, inner, grow) {
  initTables();
  const w = p.w < 2 ? 2 : p.w;
  const h = p.h < 2 ? 2 : p.h;
  const hw = w * 0.5, hh = h * 0.5;
  const ghw = hw + grow, ghh = hh + grow;
  if (ghw < 0.25 || ghh < 0.25) return null;

  // The eyelids never close completely: a closed eye is drawn by squashing h.
  let lidT = clampf(p.lidT || 0, 0, 0.95);
  let lidB = clampf(p.lidB || 0, 0, 0.95);
  const gap = h * (1 - lidT - lidB);
  if (gap < 1.5) {
    const k = (h - 1.5) / (h * (lidT + lidB));
    lidT *= k;
    lidB *= k;
  }
  const slopeT = tanDeg(p.lidTAng || 0) * inner;
  const slopeB = -tanDeg(p.lidBAng || 0) * inner;
  const topBase = -hh + lidT * h - grow;
  const botBase = hh - lidB * h + grow;
  const bendT = (p.lidTBend || 0) * hh;
  const bendB = (p.lidBBend || 0) * hh;
  const lids =
    lidT > 0.001 || lidB > 0.001 || slopeT !== 0 || slopeB !== 0 || bendT !== 0 || bendB !== 0;

  const pt = profileFor(p.nTop === undefined ? 2 : p.nTop);
  const pb = p.nBot === undefined || p.nBot === p.nTop ? pt : profileFor(p.nBot);

  const n = COLS + 1;
  const xy = new Float64Array(2 * (2 * n));
  for (let i = 0; i < n; i++) {
    const k = i <= HALF ? i : COLS - i;
    const u = colX[i] * ghw;
    let top = -ghh * pt[k];
    let bot = ghh * pb[k];
    if (lids) {
      const q = u / hw;
      const bow = 1 - q * q;
      const vt = topBase + slopeT * u + bendT * bow;
      const vb = botBase + slopeB * u - bendB * bow;
      let t = top, b = bot;
      if (vt > t) t = vt;
      if (vb < b) b = vb;
      if (t > b) {
        const m = clampf((t + b) * 0.5, top, bot);
        t = b = m;
      }
      top = t;
      bot = b;
    }
    // the upper edge left to right, the lower edge back
    xy[i * 2] = cx + u;
    xy[i * 2 + 1] = cy + top;
    const j = 2 * n - 1 - i;
    xy[j * 2] = cx + u;
    xy[j * 2 + 1] = cy + bot;
  }
  return xy;
}

// ---- the heart (the table is built once, as in FaceRenderer.cpp) ------------------

let heart = null;
function initHeart() {
  if (heart) return;
  const N = 36;
  const xs = new Float64Array(N), ys = new Float64Array(N);
  let x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
  for (let i = 0; i < N; i++) {
    const t = (i * TAU) / N;
    const s = Math.sin(t);
    xs[i] = 16 * s * s * s;
    ys[i] = -(13 * Math.cos(t) - 5 * Math.cos(2 * t) - 2 * Math.cos(3 * t) - Math.cos(4 * t));
    x0 = Math.min(x0, xs[i]);
    x1 = Math.max(x1, xs[i]);
    y0 = Math.min(y0, ys[i]);
    y1 = Math.max(y1, ys[i]);
  }
  for (let i = 0; i < N; i++) {
    xs[i] = (xs[i] - (x0 + x1) * 0.5) / ((x1 - x0) * 0.5);
    ys[i] = (ys[i] - (y0 + y1) * 0.5) / ((y1 - y0) * 0.5);
  }
  heart = { xs, ys, n: N };
}

// ---- the canvas helpers -----------------------------------------------------------
// The device draws in face units; the canvas transform turns them into pixels, so the
// geometry below is the geometry of the glass.

export function faceTransform(ctx, scale = 1) {
  ctx.setTransform(FU_PX * scale, 0, 0, FU_PX * scale, 0, FU_ORIGIN_Y * scale);
}

function addPoly(ctx, xy, n) {
  ctx.moveTo(xy[0], xy[1]);
  for (let i = 1; i < n; i++) ctx.lineTo(xy[i * 2], xy[i * 2 + 1]);
  ctx.closePath();
}

function addEllipsePath(ctx, cx, cy, rx, ry) {
  if (rx <= 0 || ry <= 0) return;
  ctx.moveTo(cx + rx, cy);
  ctx.ellipse(cx, cy, rx, ry, 0, 0, TAU);
}

// A thick line: the device adds a capsule for every segment (round ends), which is
// what a canvas stroke with round caps and joins draws.
function strokeLines(ctx, lines, width, paint) {
  ctx.lineWidth = width;
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';
  if (paint) ctx.strokeStyle = paint;
  ctx.beginPath();
  for (const [x0, y0, x1, y1] of lines) {
    ctx.moveTo(x0, y0);
    ctx.lineTo(x1, y1);
  }
  ctx.stroke();
}

// ---- the shapes of the eyes -------------------------------------------------------

function heartPath(ctx, cx, cy, rx, ry) {
  initHeart();
  ctx.moveTo(cx + heart.xs[0] * rx, cy + heart.ys[0] * ry);
  for (let i = 1; i < heart.n; i++) ctx.lineTo(cx + heart.xs[i] * rx, cy + heart.ys[i] * ry);
  ctx.closePath();
}

function star5Path(ctx, cx, cy, rx, ry, rot) {
  const inner = 0.46;
  for (let i = 0; i < 10; i++) {
    const a = rot - TAU * 0.25 + i * (TAU / 10);
    const k = i & 1 ? inner : 1;
    const x = cx + Math.cos(a) * rx * k;
    const y = cy + Math.sin(a) * ry * k + ry * 0.06;
    if (i === 0) ctx.moveTo(x, y);
    else ctx.lineTo(x, y);
  }
  ctx.closePath();
}

// Draws an eye of any kind with the given paint (a colour or a gradient).
// A superellipse is left to the caller (it also paints the halo and the pupil), so
// this returns false for SHAPE and true for everything else.
function pathEye(ctx, cx, cy, p, kind, inner, time, grow, paint) {
  const hw = (p.w < 2 ? 2 : p.w) * 0.5;
  const hh = (p.h < 2 ? 2 : p.h) * 0.5;
  switch (kind) {
    case 'HEART':
      if (hw + grow < 0.3 || hh + grow < 0.3) return true;
      ctx.beginPath();
      heartPath(ctx, cx, cy, hw + grow, hh + grow);
      ctx.fillStyle = paint;
      ctx.fill();
      return true;
    case 'CROSS': {
      const th = Math.max(2, Math.min(hw, hh) * 0.45);
      const ex = hw - th * 0.5, ey = Math.max(0.5, hh - th * 0.5);
      strokeLines(ctx, [
        [cx - ex, cy - ey, cx + ex, cy + ey],
        [cx - ex, cy + ey, cx + ex, cy - ey],
      ], th + grow * 2, paint);
      return true;
    }
    case 'CHEVRON': {
      const th = Math.max(2, Math.min(hw, hh) * 0.42);
      const ex = hw - th * 0.5, ey = Math.max(0.5, hh - th * 0.5);
      const tipX = cx + inner * ex * 0.7;
      const backX = cx - inner * ex;
      strokeLines(ctx, [
        [backX, cy - ey, tipX, cy],
        [backX, cy + ey, tipX, cy],
      ], th + grow * 2, paint);
      return true;
    }
    case 'SPIRAL': {
      const turns = 2.6, steps = 40;
      const rot = time * 6 * inner;
      const th = Math.min(hw, hh) * 0.13 + 0.4 + grow * 2;
      ctx.beginPath();
      ctx.moveTo(cx, cy);
      for (let i = 1; i <= steps; i++) {
        const f = i / steps;
        const a = f * turns * TAU + rot;
        ctx.lineTo(cx + Math.cos(a) * hw * f, cy + Math.sin(a) * hh * f);
      }
      ctx.lineWidth = th;
      ctx.lineCap = 'round';
      ctx.lineJoin = 'round';
      ctx.strokeStyle = paint;
      ctx.stroke();
      return true;
    }
    case 'STAR':
      if (hw + grow < 0.3 || hh + grow < 0.3) return true;
      ctx.beginPath();
      star5Path(ctx, cx, cy, hw + grow, hh + grow, Math.sin(time * 2.4) * 0.22 * inner);
      ctx.fillStyle = paint;
      ctx.fill();
      return true;
    case 'RING': {
      ctx.beginPath();
      if (grow !== 0) {
        addEllipsePath(ctx, cx, cy, hw + grow, hh + grow);
      } else if (hh < 2.5) {
        addEllipsePath(ctx, cx, cy, hw, hh);
      } else {
        const spacing = 0.34;
        const shift = fract(time * 0.55);
        for (let k = -1; k < 4; k++) {
          const r0 = (k + shift) * spacing;
          let r1 = r0 + spacing * 0.5;
          if (r1 <= 0.02 || r0 >= 1) continue;
          if (r1 > 1) r1 = 1;
          addEllipsePath(ctx, cx, cy, hw * r1, hh * r1);
          if (r0 > 0.02) addEllipsePath(ctx, cx, cy, hw * r0, hh * r0);
        }
      }
      ctx.fillStyle = paint;
      ctx.fill('evenodd');
      return true;
    }
    default:
      return false;  // the superellipse: the caller draws it
  }
}

function drawPupil(ctx, cx, cy, p, ink) {
  if (!p.pupil || p.pupil < 0.02) return;
  const w = p.w < 2 ? 2 : p.w;
  const h = p.h < 2 ? 2 : p.h;
  const r = Math.min(w, h) * 0.5 * p.pupil;
  const pupilW = p.pupilW || 0;
  let rx = r * (pupilW > 0.001 ? pupilW : 1);
  let ry = r;
  // a slit is as tall as the eye allows
  if (pupilW > 0.001 && pupilW < 0.6) ry = Math.min(h * 0.42, r * 1.7);
  if (rx < 0.7 || ry < 0.7) return;
  let roomX = w * 0.5 - rx - 1.5;
  let roomY = h * 0.5 - ry - 1.5;
  if (roomX < 0) roomX = 0;
  if (roomY < 0) roomY = 0;
  const x = cx + clampf(p.px || 0, -1, 1) * roomX;
  const y = cy + clampf(p.py || 0, -1, 1) * roomY;
  ctx.beginPath();
  addEllipsePath(ctx, x, y, rx, ry);
  ctx.fillStyle = css(darken(ink, 0.92));
  ctx.fill();
  if (rx > 3 && ry > 3) {
    ctx.beginPath();
    ctx.arc(x - rx * 0.35, y - ry * 0.35, Math.max(1, rx * 0.28), 0, TAU);
    ctx.fillStyle = css(INK.WHITE);
    ctx.fill();
  }
}

// ---- the eye ----------------------------------------------------------------------

const REACH = [6.4, 3.6, 1.5];
const LIGHT = [0.07, 0.12, 0.2];

// The glass is a rectangle now (368x448 px, the 128 unit wide stage), not a disc.
export function keepOnGlass(x, y, margin) {
  const x0 = margin, x1 = STAGE_W - margin;
  const y0 = 40 - 64 + margin, y1 = 40 + 64 - margin;
  return [clampf(x, x0, x1), clampf(y, y0, y1)];
}

export function drawHeart(ctx, cx, cy, rx, ry, paint) {
  if (rx < 0.3 || ry < 0.3) return;
  ctx.beginPath();
  heartPath(ctx, cx, cy, rx, ry);
  ctx.fillStyle = paint;
  ctx.fill();
}

export function drawDrop(ctx, cx, cy, r, paint) {
  if (r < 0.4) return;
  ctx.beginPath();
  addEllipsePath(ctx, cx, cy, r, r);
  ctx.moveTo(cx - r * 0.92, cy - r * 0.35);
  ctx.lineTo(cx + r * 0.92, cy - r * 0.35);
  ctx.lineTo(cx, cy - r * 2.4);
  ctx.closePath();
  ctx.fillStyle = paint;
  ctx.fill();
}

// Four thin spikes: |x|^0.5 + |y|^0.5 = r^0.5
export function drawStar4(ctx, cx, cy, r, paint) {
  if (r < 0.5) return;
  const k = 0.25;
  const xy = [
    cx, cy - r, cx + r * k, cy - r * k,
    cx + r, cy, cx + r * k, cy + r * k,
    cx, cy + r, cx - r * k, cy + r * k,
    cx - r, cy, cx - r * k, cy - r * k,
  ];
  ctx.beginPath();
  addPoly(ctx, new Float64Array(xy), 8);
  ctx.fillStyle = paint;
  ctx.fill();
}

export function drawStar5(ctx, cx, cy, rx, ry, rot, paint) {
  if (rx < 0.6 || ry < 0.6) return;
  ctx.beginPath();
  star5Path(ctx, cx, cy, rx, ry, rot);
  ctx.fillStyle = paint;
  ctx.fill();
}

export function drawBall(ctx, cx, cy, rx, ry, paint, alpha = 1) {
  ctx.beginPath();
  addEllipsePath(ctx, cx, cy, rx + 1.6, ry + 1.6);
  ctx.fillStyle = css(INK.BLACK, alpha);
  ctx.fill();
  ctx.beginPath();
  addEllipsePath(ctx, cx, cy, rx, ry);
  ctx.fillStyle = paint;
  ctx.fill();
}

// The eye. grow is the halo of the acts (1.8 for the black halo), lit is false for
// the halo itself. The default call is what the face does every frame.
export function drawEye(ctx, cx, cy, p, kind, left, time, ink, grow = 0, lit = true) {
  const inner = left ? 1 : -1;
  const hh = (p.h < 2 ? 2 : p.h) * 0.5;

  if (!lit) {
    pathEye(ctx, cx, cy, p, kind, inner, time, grow, css(ink));
    return;
  }

  const shine = clampf(hh / 6, 0.25, 1);
  const reach = clampf(hh / 8, 0.4, 1);
  const body = gradient(ctx, lighten(ink, 0.34), darken(ink, 0.06), cy - hh, cy + hh);

  if (kind === 'SHAPE' || kind === undefined) {
    const xy = eyeOutline(cx, cy, p, inner, grow);
    if (!xy) return;
    // the halo: the light that spills around the eye. Only the rim is painted.
    if (shine > 0.01) {
      for (let i = 0; i < 3 && shine > 0.01; i++) {
        const rim = eyeOutline(cx, cy, p, inner, grow + REACH[i] * reach);
        if (!rim) continue;
        ctx.beginPath();
        addPoly(ctx, rim, rim.length / 2);
        addPoly(ctx, xy, xy.length / 2);
        ctx.fillStyle = css(ink, LIGHT[i] * shine);
        ctx.fill('evenodd');
      }
    }
    ctx.beginPath();
    addPoly(ctx, xy, xy.length / 2);
    ctx.fillStyle = body;
    ctx.fill();
    if (grow === 0) drawPupil(ctx, cx, cy, p, ink);
    return;
  }

  if (shine > 0.01) {
    for (let i = 1; i < 3 && shine > 0.01; i++) {
      pathEye(ctx, cx, cy, p, kind, inner, time, grow + REACH[i] * reach, css(ink, LIGHT[i] * shine));
    }
  }
  pathEye(ctx, cx, cy, p, kind, inner, time, grow, body);
}

// ---- the mouth --------------------------------------------------------------------

export function drawMouth(ctx, cx, cy, m, ink) {
  if (m.w < 2) return;
  const hw = m.w * 0.5;
  const open = clamp01(m.open || 0);
  const gapMax = m.w * 0.42;
  const N = 14;

  const mid = new Float64Array((N + 1) * 2);
  const half = new Float64Array(N + 1);
  for (let i = 0; i <= N; i++) {
    const q = -1 + (2 * i) / N;
    const k = 1 - q * q;
    mid[i * 2] = cx + q * hw;
    mid[i * 2 + 1] = cy + (m.curve || 0) * k - (m.curve || 0) * 0.5 - (m.tilt || 0) * q * 0.5;
    half[i] = open * gapMax * Math.sqrt(k);
  }

  if (open * gapMax < 1.2) {
    // closed: a stroke
    ctx.beginPath();
    ctx.moveTo(mid[0], mid[1]);
    for (let i = 1; i <= N; i++) ctx.lineTo(mid[i * 2], mid[i * 2 + 1]);
    ctx.lineWidth = 2.2;
    ctx.lineCap = 'round';
    ctx.lineJoin = 'round';
    ctx.strokeStyle = css(ink);
    ctx.stroke();
    return;
  }

  // open: dark inside, bright lips
  const lens = new Float64Array((N + 1) * 4);
  for (let i = 0; i <= N; i++) {
    lens[i * 2] = mid[i * 2];
    lens[i * 2 + 1] = mid[i * 2 + 1] - half[i];
    const j = 2 * (N + 1) - 1 - i;
    lens[j * 2] = mid[i * 2];
    lens[j * 2 + 1] = mid[i * 2 + 1] + half[i];
  }
  const n = 2 * (N + 1);
  ctx.beginPath();
  addPoly(ctx, lens, n);
  ctx.fillStyle = css(darken(ink, 0.8));
  ctx.fill();
  ctx.lineWidth = 1.9;
  ctx.lineJoin = 'round';
  ctx.strokeStyle = css(ink);
  ctx.stroke();
}

// ---- the decorations (src/face/Decor.cpp) ------------------------------------------

const lifeScale = (phase) => smoothstepf(0, 0.18, phase) * (1 - smoothstepf(0.8, 1, phase));

function dZ(ctx, x, y, s, th, paint) {
  const pts = [x, y, x + s, y, x, y + s, x + s, y + s];
  ctx.beginPath();
  addPoly(ctx, new Float64Array(pts), 4);
  ctx.lineWidth = th;
  ctx.lineJoin = 'round';
  ctx.strokeStyle = paint;
  ctx.stroke();
}

function zzz(ctx, f, k) {
  const bx = f.cx[1] + 4;
  const by = f.cy[1] - f.h[1] * 0.5 - 4;
  for (let i = 0; i < 3; i++) {
    const ph = fract(f.time * 0.38 + i / 3);
    const s = (3 + ph * 7) * k * lifeScale(ph);
    if (s < 2) continue;
    const x = bx + ph * 8 + Math.sin(ph * 9 + i) * 2;
    const y = by - ph * 34;
    dZ(ctx, x, y, s, s > 6 ? 2 : 1.4, css(INK.ICE, 0.55 + 0.45 * (1 - ph)));
  }
}

function tears(ctx, f, k) {
  for (let e = 0; e < 2; e++) {
    const side = e === 0 ? -1 : 1;
    const top = f.cy[e] + f.h[e] * 0.5 + 1;
    for (let i = 0; i < 2; i++) {
      const ph = fract(f.time * 0.95 + e * 0.37 + i * 0.5);
      const y = top + ph * ph * (98 - top);
      const x = f.cx[e] + side * f.w[e] * (0.18 + 0.12 * i);
      const r = (1.8 + 1.6 * smoothstepf(0, 0.3, ph)) * k;
      drawDrop(ctx, x, y, r, gradient(ctx, INK.ICE, DECOR_INK.TEAR, y - r * 2, y + r));
    }
  }
}

function sweat(ctx, f, k) {
  const ph = fract(f.time * 0.55);
  let x = f.cx[1] + f.w[1] * 0.5 + 8;
  let y = f.cy[1] - f.h[1] * 0.5 - 2 + ph * 20;
  const p = keepOnGlass(x, y, 6);
  x = p[0];
  y = p[1];
  const r = 3.6 * k * lifeScale(ph);
  drawDrop(ctx, x, y, r, gradient(ctx, INK.ICE, DECOR_INK.TEAR, y - r * 2, y + r));
}

function anger(ctx, f, k) {
  const s = (1 + 0.18 * Math.sin(f.time * 9)) * k;
  const cx = 103, cy = 8;
  const a = 2 * s, b = 8 * s, m = 5 * s;
  const lines = [];
  for (let q = 0; q < 4; q++) {
    const sx = q & 1 ? 1 : -1;
    const sy = q & 2 ? 1 : -1;
    lines.push([cx + sx * b, cy + sy * a, cx + sx * m, cy + sy * a]);
    lines.push([cx + sx * m, cy + sy * a, cx + sx * a, cy + sy * m]);
    lines.push([cx + sx * a, cy + sy * m, cx + sx * a, cy + sy * b]);
  }
  ctx.strokeStyle = css(INK.RED);
  strokeLines(ctx, lines, 2.2);
}

function hearts(ctx, f, k) {
  const baseX = [15, 64, 113, 64];
  for (let i = 0; i < 4; i++) {
    const ph = fract(f.time * 0.42 + i * 0.27);
    const x = baseX[i] + Math.sin(f.time * 2.2 + i * 1.9) * 3.5;
    const y = 104 - ph * 128;
    let r = (2.8 + 3 * Math.sin(ph * Math.PI)) * k;
    if (i === 1 || i === 3) r *= 0.7;
    drawHeart(ctx, x, y, r, r, gradient(ctx, INK.ROSE, DECOR_INK.HEART, y - r, y + r * 0.4));
  }
}

function sparkle(ctx, f, k) {
  const px = [18, 110, 64, 10, 118, 64];
  const py = [10, 12, -12, 56, 58, 90];
  for (let i = 0; i < 6; i++) {
    const tw = Math.sin(f.time * 3.4 + i * 1.7);
    if (tw <= 0) continue;
    drawStar4(ctx, px[i], py[i], 6 * tw * k, css(i & 1 ? INK.WHITE : INK.YELLOW));
  }
}

// The "?" and "!" of the firmware are drawn with its 5x5 dot font: here they are
// text of the same height, the only place where the browser cannot be pixel-exact.
function glyph(ctx, f, k, s, wob, color) {
  if (k < 0.35) return;
  const scale = k > 0.8 ? 3 : 2;
  const w = scale * 4;  // the width of a 5x5 glyph at this scale
  const x = 64 - w * 0.5 + Math.sin(f.time * 17) * wob;
  const y = -19 + (3 - scale) * 3 + Math.sin(f.time * 3.2) * 1.2;
  ctx.fillStyle = color;
  ctx.font = `${((scale * 5) / FU_PX) * 1.35}px "Segoe UI", system-ui, sans-serif`;
  ctx.textAlign = 'center';
  ctx.textBaseline = 'top';
  ctx.fillText(s, x + w / 2, y);
}

function blush(ctx, f, k) {
  for (let e = 0; e < 2; e++) {
    const side = e === 0 ? -1 : 1;
    const bx = f.cx[e] + side * f.w[e] * 0.25;
    const by = f.cy[e] + f.h[e] * 0.5 + 7;
    ctx.beginPath();
    addEllipsePath(ctx, bx, by, 9 * k, 4.4 * k);
    ctx.fillStyle = css(DECOR_INK.CHEEK, 0.3);
    ctx.fill();
    ctx.beginPath();
    addEllipsePath(ctx, bx, by, 6.6 * k, 3 * k);
    ctx.fillStyle = css(DECOR_INK.CHEEK, 0.45);
    ctx.fill();
    ctx.strokeStyle = css(INK.ROSE, 0.9);
    ctx.lineWidth = 1;
    ctx.lineCap = 'round';
    ctx.beginPath();
    for (let i = -1; i <= 1; i++) {
      const x = bx + i * 4;
      const len = 1.7 * k;
      ctx.moveTo(x + len, by - len);
      ctx.lineTo(x - len, by + len);
    }
    ctx.stroke();
  }
}

function note(ctx, x, y, s, color) {
  // the head
  ctx.beginPath();
  addEllipsePath(ctx, x, y, 2.4 * s, 1.8 * s);
  ctx.fillStyle = color;
  ctx.fill();
  // the stem and the flag
  ctx.beginPath();
  ctx.moveTo(x + 1.9 * s, y);
  ctx.lineTo(x + 1.9 * s, y - 7 * s);
  ctx.moveTo(x + 1.9 * s, y - 7 * s);
  ctx.lineTo(x + 5.2 * s, y - 5.2 * s);
  ctx.lineWidth = 1.6;
  ctx.lineCap = 'round';
  ctx.strokeStyle = color;
  ctx.stroke();
}

function notes(ctx, f, k) {
  const COLOR = [INK.MINT, INK.YELLOW, INK.PINK];
  for (let i = 0; i < 3; i++) {
    const ph = fract(f.time * 0.5 + i / 3);
    const side = i & 1 ? 1 : -1;
    const x = 64 + side * (50 + Math.sin(ph * 8 + i) * 3);
    const y = 48 - ph * 44;
    const s = 1.25 * k * lifeScale(ph);
    if (s > 0.35) note(ctx, x, y, s, css(COLOR[i]));
  }
}

function stars(ctx, f, k) {
  for (let i = 0; i < 3; i++) {
    const a = f.time * 3.6 + i * (TAU / 3);
    const x = 64 + Math.cos(a) * 40;
    const y = 1 + Math.sin(a) * 6;
    const r = (3.6 + 1.8 * Math.sin(a)) * k;
    drawStar5(ctx, x, y, r, r, a * 0.7, css(INK.YELLOW));
  }
}

function shiver(ctx, f, k) {
  const j = Math.sin(f.time * 40) * 1.2;
  const lines = [];
  for (let s = 0; s < 2; s++) {
    const x = s === 0 ? 9 : STAGE_W - 9;
    for (let i = 0; i < 3; i++) {
      const y = 18 + i * 14 + j * (i === 1 ? -1 : 1);
      const d = 3 * k * (s === 0 ? 1 : -1);
      lines.push([x - d, y - 3, x + d, y]);
      lines.push([x + d, y, x - d, y + 3]);
    }
  }
  ctx.strokeStyle = css(INK.ICE);
  strokeLines(ctx, lines, 1.4);
}

function steam(ctx, f, k) {
  for (let s = 0; s < 2; s++) {
    const bx = s === 0 ? 14 : 24;
    const ph = fract(f.time * 0.6 + s * 0.5);
    const top = 36 - ph * 28;
    const len = 22 * k * lifeScale(ph);
    if (len < 1) continue;
    ctx.beginPath();
    for (let i = 0; i <= 12; i++) {
      const t = i / 12;
      const x = bx + Math.sin(t * 11 + f.time * 4) * 2;
      const y = top + t * len;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.lineWidth = 1.5;
    ctx.lineCap = 'round';
    ctx.strokeStyle = css(DECOR_INK.STEAM, 0.75);
    ctx.stroke();
  }
}

function glint(ctx, f, k) {
  for (let e = 0; e < 2; e++) {
    const r = Math.min(f.w[e], f.h[e]) * 0.17 * k;
    if (r < 1.2) continue;
    const wob = Math.sin(f.time * 5 + e) * 0.6;
    const x = f.cx[e] - f.w[e] * 0.17 + f.gazeX * 1.5;
    const y = f.cy[e] - f.h[e] * 0.2 + wob;
    ctx.beginPath();
    ctx.arc(x, y, r, 0, TAU);
    ctx.fillStyle = css(INK.WHITE, 0.95);
    ctx.fill();
    ctx.beginPath();
    ctx.arc(x + f.w[e] * 0.33, y + f.h[e] * 0.36, r * 0.5, 0, TAU);
    ctx.fillStyle = css(INK.WHITE, 0.85);
    ctx.fill();
  }
}

function dots(ctx, f, k) {
  for (let i = 0; i < 3; i++) {
    const ph = fract(f.time * 0.9 - i * 0.17);
    const hop = ph < 0.45 ? Math.sin((ph / 0.45) * Math.PI) : 0;
    const x = 24 + i * 10;
    const y = 4 - hop * 4;
    ctx.beginPath();
    ctx.arc(x, y, (2.9 + hop * 0.9) * k, 0, TAU);
    ctx.fillStyle = css(lighten(f.ink, 0.5));
    ctx.fill();
  }
}

function waves(ctx, f, k) {
  for (let s = 0; s < 2; s++) {
    const ox = s === 0 ? 20 : STAGE_W - 20;
    const mid = s === 0 ? Math.PI : 0;
    for (let i = 0; i < 3; i++) {
      const ph = fract(f.time * 1.1 - i * 0.22);
      if (ph > 0.75) continue;
      const r = (5 + i * 5) * k;
      ctx.beginPath();
      ctx.arc(ox, 32, r, mid - 0.95, mid + 0.95);
      ctx.lineWidth = 1.6;
      ctx.lineCap = 'round';
      ctx.strokeStyle = css(INK.MINT, 1 - i * 0.22);
      ctx.stroke();
    }
  }
}

function tongue(ctx, f, k) {
  if (f.mouthW < 4) return;
  const x = f.mouthX + f.mouthW * 0.18;
  const y = f.mouthY + 1.5;
  const rx = 3.8 * k;
  const ry = (5.2 + Math.sin(f.time * 5) * 0.8) * k;
  ctx.beginPath();
  addEllipsePath(ctx, x, y + ry * 0.55, rx, ry);
  ctx.moveTo(x - rx, y - 1);
  ctx.lineTo(x + rx, y - 1);
  ctx.lineTo(x + rx, y + ry * 0.6);
  ctx.lineTo(x - rx, y + ry * 0.6);
  ctx.closePath();
  ctx.fillStyle = gradient(ctx, DECOR_INK.TONGUE, 0xe8486f, y, y + ry * 1.5);
  ctx.fill();
  ctx.strokeStyle = '#b82a55';
  ctx.lineWidth = 0.9;
  ctx.lineCap = 'round';
  ctx.beginPath();
  ctx.moveTo(x, y + 2);
  ctx.lineTo(x, y + ry);
  ctx.stroke();
}

function fangs(ctx, f, k) {
  const y = 53 + Math.sin(f.time * 30) * 0.6;
  const x0 = 64 - 18 * k + f.gazeX * 4;
  const step = 6 * k;
  const pts = [];
  for (let i = 0; i <= 6; i++) {
    pts.push([x0 + i * step, i & 1 ? y + 5 * k : y]);
  }
  ctx.beginPath();
  ctx.moveTo(pts[0][0], pts[0][1]);
  for (let i = 1; i < pts.length; i++) ctx.lineTo(pts[i][0], pts[i][1]);
  ctx.lineWidth = 1.7;
  ctx.lineJoin = 'round';
  ctx.lineCap = 'round';
  ctx.strokeStyle = css(f.ink);
  ctx.stroke();
  ctx.fillStyle = css(INK.WHITE);
  for (const t of [0.4, 4.4]) {
    ctx.beginPath();
    ctx.moveTo(x0 + step * t, y);
    ctx.lineTo(x0 + step * (t + 1.2), y);
    ctx.lineTo(x0 + step * (t + 0.6), y + 8 * k);
    ctx.closePath();
    ctx.fill();
  }
}

const DECOR_DRAW = {
  ZZZ: zzz,
  TEARS: tears,
  SWEAT: sweat,
  ANGER: anger,
  HEARTS: hearts,
  SPARKLE: sparkle,
  QUESTION: (ctx, f, k) => glyph(ctx, f, k, '?', 0, css(INK.YELLOW)),
  EXCLAIM: (ctx, f, k) => glyph(ctx, f, k, '!', 1.2, css(INK.ORANGE)),
  BLUSH: blush,
  NOTES: notes,
  STARS: stars,
  SHIVER: shiver,
  STEAM: steam,
  GLINT: glint,
  DOTS: dots,
  WAVES: waves,
  TONGUE: tongue,
  FANGS: fangs,
};

// The flag of a decoration: the same bits as Decor.h.
export const DECOR = {
  ZZZ: 1 << 0,
  TEARS: 1 << 1,
  SWEAT: 1 << 2,
  ANGER: 1 << 3,
  HEARTS: 1 << 4,
  SPARKLE: 1 << 5,
  QUESTION: 1 << 6,
  EXCLAIM: 1 << 7,
  BLUSH: 1 << 8,
  NOTES: 1 << 9,
  STARS: 1 << 10,
  SHIVER: 1 << 11,
  STEAM: 1 << 12,
  GLINT: 1 << 13,
  DOTS: 1 << 14,
  WAVES: 1 << 15,
  TONGUE: 1 << 16,
  FANGS: 1 << 17,
};

export const DECOR_NAMES = Object.keys(DECOR);

// flag -> the function that draws it (the same switch as Decor::draw)
const DECOR_FN = {};
DECOR_NAMES.forEach((name) => {
  DECOR_FN[DECOR[name]] = DECOR_DRAW[name];
});

// The weight of a decoration in a frame: the decor array is indexed by the bit
// position (the same order as Decor.cpp).
export function decorWeight(decor, flag) {
  let i = 0;
  while (i < 18 && DECOR[DECOR_NAMES[i]] !== flag) i++;
  return decor && i < 18 ? decor[i] || 0 : 0;
}

export function drawDecor(ctx, flag, f, weight) {
  if (weight <= 0.02) return;
  const fn = DECOR_FN[flag];
  if (fn) fn(ctx, f, weight > 1 ? 1 : weight);
}

// ---- the frame on the glass --------------------------------------------------------

// The frame the firmware is drawing (see FaceEngine::Snapshot in FaceEngine.h):
// the eyes with the perspective, the blink and the gaze already applied, the mouth,
// the colour and the weight of every decoration.
export function faceFrame(snapshot) {
  const eyes = snapshot.eyes || [];
  return {
    eyes,
    mouth: snapshot.mouth || {},
    mouthX: snapshot.mouthX === undefined ? 64 : snapshot.mouthX,
    mouthY: snapshot.mouthY === undefined ? 52 : snapshot.mouthY,
    ink: snapshot.ink === undefined ? INK.CYAN : snapshot.ink,
    gazeX: snapshot.gazeX || 0,
    gazeY: snapshot.gazeY || 0,
    decor: snapshot.decor || [],
    time: snapshot.time || 0,
    blink: [0, 0],
  };
}

// ---- act props (mirrors src/face/ActsProps.cpp, ActsLife.cpp, ActsGames.cpp) --------

function drawActPropsBack(ctx, f, act, t, dur) {
  if (!act || act === '-') return;
  const u = dur > 0 ? clamp01(t / dur) : 0;
  const fade = Math.min(clamp01(t * 3), dur > 0 ? clamp01((dur - t) * 3) : 1);
  if (fade <= 0.01) return;
  ctx.save();
  switch (act) {
    case 'Rainbow': {
      const cols = [0xff4030, 0xff8a3a, 0xffd84a, 0x5be36a, 0x35e0ff, 0xb07cff];
      for (let i = 0; i < cols.length; i++) {
        ctx.beginPath();
        ctx.arc(64, 56, 56 - i * 4.2, Math.PI * 1.05, Math.PI * 1.95);
        ctx.strokeStyle = css(cols[i], 0.45 * fade);
        ctx.lineWidth = 3.2;
        ctx.stroke();
      }
      break;
    }
    case 'Matrix': {
      ctx.fillStyle = css(INK.GREEN, 0.55 * fade);
      ctx.font = 'bold 4.5px monospace';
      for (let col = 0; col < 12; col++) {
        const x = 6 + col * 10.5;
        const y0 = ((t * (28 + (col % 4) * 9) + col * 17) % 130) - 38;
        for (let k = 0; k < 5; k++) {
          ctx.fillStyle = css(k === 4 ? INK.LIME : INK.GREEN, (0.15 + k * 0.16) * fade);
          ctx.fillText(((col * 7 + k + Math.floor(t * 8)) % 2) ? '1' : '0', x, y0 + k * 6);
        }
      }
      break;
    }
    case 'Scanner': {
      const sy = -28 + (0.5 + 0.5 * Math.sin(t * 3.5)) * 100;
      ctx.fillStyle = css(INK.CYAN, 0.25 * fade);
      ctx.fillRect(4, sy - 3, 120, 6);
      ctx.fillStyle = css(INK.CYAN, 0.9 * fade);
      ctx.fillRect(4, sy - 0.6, 120, 1.2);
      break;
    }
    case 'Rain': {
      ctx.strokeStyle = css(DECOR_INK.TEAR, 0.65 * fade);
      ctx.lineWidth = 1.1;
      for (let i = 0; i < 16; i++) {
        const x = (i * 23 + 7) % 124 + 2;
        const y = ((t * 72 + i * 19) % 120) - 36;
        ctx.beginPath();
        ctx.moveTo(x, y);
        ctx.lineTo(x - 1.5, y + 6);
        ctx.stroke();
      }
      break;
    }
    case 'Snow': {
      ctx.fillStyle = css(INK.ICE, 0.75 * fade);
      for (let i = 0; i < 18; i++) {
        const x = (i * 19 + 11) % 120 + 4 + Math.sin(t * 2 + i) * 3;
        const y = ((t * 24 + i * 17) % 124) - 36;
        ctx.beginPath();
        ctx.arc(x, y, 1.2 + (i % 2) * 0.6, 0, TAU);
        ctx.fill();
      }
      break;
    }
    case 'Radar': {
      const cx = 64, cy = 32, R = 48;
      ctx.strokeStyle = css(INK.GREEN, 0.28 * fade);
      ctx.lineWidth = 0.8;
      for (let r = 16; r <= R; r += 16) {
        ctx.beginPath(); ctx.arc(cx, cy, r, 0, TAU); ctx.stroke();
      }
      const a = t * 2.8;
      ctx.strokeStyle = css(INK.GREEN, 0.75 * fade);
      ctx.lineWidth = 1.4;
      ctx.beginPath(); ctx.moveTo(cx, cy); ctx.lineTo(cx + Math.cos(a) * R, cy + Math.sin(a) * R); ctx.stroke();
      break;
    }
    case 'Aquarium': {
      for (let i = 0; i < 6; i++) {
        const bx = 18 + i * 18 + Math.sin(t * 2.5 + i) * 2;
        const by = 78 - ((t * 18 + i * 16) % 105);
        ctx.strokeStyle = css(INK.ICE, 0.5 * fade);
        ctx.lineWidth = 0.9;
        ctx.beginPath(); ctx.arc(bx, by, 1.6 + (i % 2) * 0.8, 0, TAU); ctx.stroke();
      }
      break;
    }
    case 'ShootingStar': {
      const p = fract(t * 0.6);
      const sx = 12 + p * 104, sy = -24 + p * 68;
      ctx.strokeStyle = css(INK.YELLOW, 0.85 * fade);
      ctx.lineWidth = 1.8;
      ctx.beginPath(); ctx.moveTo(sx, sy); ctx.lineTo(sx - 16, sy - 10); ctx.stroke();
      ctx.fillStyle = css(INK.WHITE, fade);
      ctx.beginPath(); ctx.arc(sx, sy, 2.2, 0, TAU); ctx.fill();
      break;
    }
    case 'Fireworks': {
      const cols = [INK.YELLOW, INK.PINK, INK.CYAN, INK.MINT];
      for (let b = 0; b < 3; b++) {
        const ph = fract(t * 0.7 + b * 0.33);
        const cx = 26 + b * 38, cy = -8 + (b % 2) * 14;
        const col = cols[b % cols.length];
        for (let k = 0; k < 10; k++) {
          const a = (k / 10) * TAU;
          const r = ph * 20;
          ctx.fillStyle = css(col, (1 - ph) * fade);
          ctx.beginPath();
          ctx.arc(cx + Math.cos(a) * r, cy + Math.sin(a) * r, 1.4, 0, TAU);
          ctx.fill();
        }
      }
      break;
    }
    default:
      break;
  }
  ctx.restore();
}

function drawActPropsFront(ctx, f, act, t, dur, actText) {
  if (!act || act === '-') return;
  const fade = Math.min(clamp01(t * 4), dur > 0 ? clamp01((dur - t) * 4) : 1);
  if (fade <= 0.01) return;
  const lx = f.cx[0] ?? EYE_ANCHOR_LX, ly = f.cy[0] ?? EYE_ANCHOR_Y;
  const rx = f.cx[1] ?? EYE_ANCHOR_RX, ry = f.cy[1] ?? EYE_ANCHOR_Y;
  ctx.save();
  switch (act) {
    case 'Sunglasses': {
      const drop = (1 - ease(EASE.OUT_BACK, clamp01(t * 1.8))) * -36;
      const y0 = (ly + ry) * 0.5 - 12 + drop;
      ctx.fillStyle = css(0x0b0f18, 0.88 * fade);
      ctx.strokeStyle = css(INK.WHITE, 0.9 * fade);
      ctx.lineWidth = 2.0;
      for (const cx of [lx, rx]) {
        ctx.beginPath();
        ctx.roundRect(cx - 17, y0, 34, 22, 5);
        ctx.fill();
        ctx.stroke();
        ctx.strokeStyle = css(INK.CYAN, 0.35 * fade);
        ctx.beginPath(); ctx.moveTo(cx - 11, y0 + 5); ctx.lineTo(cx - 3, y0 + 16); ctx.stroke();
        ctx.strokeStyle = css(INK.WHITE, 0.9 * fade);
      }
      ctx.beginPath(); ctx.moveTo(lx + 17, y0 + 7); ctx.lineTo(rx - 17, y0 + 7); ctx.stroke();
      break;
    }
    case 'Headphones': {
      ctx.strokeStyle = css(INK.CYAN, 0.92 * fade);
      ctx.lineWidth = 3.2;
      ctx.beginPath(); ctx.arc(64, 30, 52, Math.PI * 1.12, Math.PI * 1.88); ctx.stroke();
      ctx.fillStyle = css(0x1f2a3c, 0.95 * fade);
      ctx.strokeStyle = css(INK.CYAN, 0.9 * fade);
      ctx.lineWidth = 1.6;
      for (const sx of [7, 111]) {
        ctx.beginPath(); ctx.roundRect(sx, 14, 10, 26, 4); ctx.fill(); ctx.stroke();
      }
      break;
    }
    case 'Coffee':
    case 'Drink': {
      const cx = 64, cy = 62;
      ctx.fillStyle = css(INK.WHITE, 0.92 * fade);
      ctx.beginPath(); ctx.roundRect(cx - 10, cy - 8, 20, 18, 3); ctx.fill();
      ctx.strokeStyle = css(INK.WHITE, 0.9 * fade);
      ctx.lineWidth = 2.0;
      ctx.beginPath(); ctx.arc(cx + 11, cy, 4.5, -Math.PI * 0.5, Math.PI * 0.5); ctx.stroke();
      ctx.fillStyle = css(INK.BROWN, 0.9 * fade);
      ctx.fillRect(cx - 8, cy - 7, 16, 3);
      for (let i = 0; i < 3; i++) {
        const sy = cy - 12 - ((t * 10 + i * 4) % 12);
        ctx.strokeStyle = css(DECOR_INK.STEAM, 0.55 * fade);
        ctx.lineWidth = 1.2;
        ctx.beginPath();
        ctx.moveTo(cx - 5 + i * 5, sy);
        ctx.quadraticCurveTo(cx - 3 + i * 5, sy - 3, cx - 5 + i * 5, sy - 6);
        ctx.stroke();
      }
      break;
    }
    case 'Book': {
      ctx.fillStyle = css(0x2a3548, 0.95 * fade);
      ctx.strokeStyle = css(INK.ICE, 0.85 * fade);
      ctx.lineWidth = 1.5;
      ctx.beginPath(); ctx.roundRect(36, 52, 27, 20, 2); ctx.fill(); ctx.stroke();
      ctx.beginPath(); ctx.roundRect(65, 52, 27, 20, 2); ctx.fill(); ctx.stroke();
      ctx.strokeStyle = css(INK.MUTED || INK.GRAY, 0.7 * fade);
      for (let y = 57; y <= 67; y += 4) {
        ctx.beginPath(); ctx.moveTo(40, y); ctx.lineTo(59, y); ctx.moveTo(69, y); ctx.lineTo(88, y); ctx.stroke();
      }
      break;
    }
    case 'Fly': {
      const fx = 64 + Math.sin(t * 4.2) * 38;
      const fy = 22 + Math.cos(t * 6.5) * 18;
      ctx.fillStyle = css(INK.WHITE, 0.85 * fade);
      const wing = Math.sin(t * 45) * 2.5;
      ctx.beginPath(); ctx.ellipse(fx - 2, fy - 2, 2.5, Math.abs(wing) + 1, -0.4, 0, TAU); ctx.fill();
      ctx.beginPath(); ctx.ellipse(fx + 2, fy - 2, 2.5, Math.abs(wing) + 1, 0.4, 0, TAU); ctx.fill();
      ctx.fillStyle = css(INK.DARK, fade);
      ctx.beginPath(); ctx.arc(fx, fy, 1.8, 0, TAU); ctx.fill();
      break;
    }
    case 'Butterfly': {
      const bx = 64 + Math.sin(t * 1.9) * 36;
      const by = 18 + Math.sin(t * 3.1) * 14;
      const flap = 0.4 + 0.6 * Math.abs(Math.sin(t * 12));
      ctx.fillStyle = css(INK.ORANGE, 0.9 * fade);
      ctx.beginPath(); ctx.ellipse(bx - 3.5 * flap, by - 1, 4 * flap, 3.2, -0.3, 0, TAU); ctx.fill();
      ctx.beginPath(); ctx.ellipse(bx + 3.5 * flap, by - 1, 4 * flap, 3.2, 0.3, 0, TAU); ctx.fill();
      ctx.fillStyle = css(INK.YELLOW, 0.85 * fade);
      ctx.beginPath(); ctx.arc(bx, by, 1.2, 0, TAU); ctx.fill();
      break;
    }
    case 'Ball': {
      const bx = 64 + Math.sin(t * 2.7) * 44;
      const by = 64 - Math.abs(Math.sin(t * 4.2)) * 46;
      ctx.fillStyle = css(INK.ORANGE, fade);
      ctx.beginPath(); ctx.arc(bx, by, 5.5, 0, TAU); ctx.fill();
      ctx.strokeStyle = css(INK.WHITE, 0.7 * fade);
      ctx.lineWidth = 1.0;
      ctx.beginPath(); ctx.arc(bx, by, 5.5, 0.3, 2.1); ctx.stroke();
      break;
    }
    case 'Hula': {
      ctx.strokeStyle = css(INK.PINK, 0.9 * fade);
      ctx.lineWidth = 2.4;
      ctx.beginPath();
      ctx.ellipse(64 + Math.sin(t * 7) * 6, 56, 36, 9, 0, 0, TAU);
      ctx.stroke();
      break;
    }
    case 'Rocket': {
      const p = clamp01(t / (dur || 5.6));
      const ry0 = 80 - p * 115;
      const rx0 = 64 + Math.sin(t * 5) * 4;
      ctx.fillStyle = css(INK.WHITE, fade);
      ctx.beginPath(); ctx.roundRect(rx0 - 5, ry0 - 10, 10, 18, 4); ctx.fill();
      ctx.fillStyle = css(INK.RED, fade);
      ctx.beginPath(); ctx.moveTo(rx0, ry0 - 16); ctx.lineTo(rx0 - 5, ry0 - 8); ctx.lineTo(rx0 + 5, ry0 - 8); ctx.closePath(); ctx.fill();
      ctx.fillStyle = css(INK.ORANGE, fade);
      ctx.beginPath(); ctx.moveTo(rx0 - 3, ry0 + 8); ctx.lineTo(rx0 + 3, ry0 + 8); ctx.lineTo(rx0, ry0 + 16 + Math.sin(t * 30) * 3); ctx.closePath(); ctx.fill();
      break;
    }
    case 'Pacman': {
      const px = (t * 28) % 140 - 6;
      const mouth = 0.25 + 0.55 * Math.abs(Math.sin(t * 14));
      ctx.fillStyle = css(INK.YELLOW, fade);
      ctx.beginPath();
      ctx.moveTo(px, 68);
      ctx.arc(px, 68, 7, mouth, TAU - mouth);
      ctx.closePath();
      ctx.fill();
      break;
    }
    case 'Pong': {
      const bx = 20 + Math.abs(((t * 60) % 176) - 88);
      const by = -12 + Math.abs(((t * 46) % 148) - 74);
      ctx.fillStyle = css(INK.WHITE, 0.9 * fade);
      ctx.fillRect(6, clampf(by - 8, -22, 62), 3, 16);
      ctx.fillRect(119, clampf(by - 8, -22, 62), 3, 16);
      ctx.beginPath(); ctx.arc(bx, by, 2.5, 0, TAU); ctx.fill();
      break;
    }
    case 'Bubbles': {
      for (let i = 0; i < 8; i++) {
        const bx = 20 + i * 13 + Math.sin(t * 2 + i) * 4;
        const by = 76 - ((t * 22 + i * 14) % 110);
        ctx.strokeStyle = css(INK.SKY, 0.7 * fade);
        ctx.lineWidth = 1.1;
        ctx.beginPath(); ctx.arc(bx, by, 2.5 + (i % 3) * 1.4, 0, TAU); ctx.stroke();
      }
      break;
    }
    case 'Heartbeat': {
      const pulse = Math.pow(Math.max(0, Math.sin(t * 4.5)), 4);
      ctx.strokeStyle = css(INK.RED, (0.35 + 0.65 * pulse) * fade);
      ctx.lineWidth = 1.8;
      ctx.beginPath();
      ctx.moveTo(10, 66); ctx.lineTo(44, 66); ctx.lineTo(52, 66 - 14 * pulse);
      ctx.lineTo(60, 66 + 8 * pulse); ctx.lineTo(68, 66 - 18 * pulse);
      ctx.lineTo(76, 66); ctx.lineTo(118, 66);
      ctx.stroke();
      break;
    }
    case 'Orbit': {
      for (let i = 0; i < 3; i++) {
        const a = t * 3.2 + i * (TAU / 3);
        const ox = 64 + Math.cos(a) * 42, oy = 30 + Math.sin(a) * 18;
        ctx.fillStyle = css(i === 0 ? INK.CYAN : i === 1 ? INK.MINT : INK.YELLOW, 0.9 * fade);
        ctx.beginPath(); ctx.arc(ox, oy, 3, 0, TAU); ctx.fill();
      }
      break;
    }
    case 'Loading':
    case 'Wait': {
      const cx = 64, cy = 66, R = 8;
      for (let i = 0; i < 8; i++) {
        const a = (i / 8) * TAU + t * 5;
        const al = (0.2 + 0.8 * ((i + Math.floor(t * 8)) % 8) / 7) * fade;
        ctx.fillStyle = css(INK.CYAN, al);
        ctx.beginPath(); ctx.arc(cx + Math.cos(a) * R, cy + Math.sin(a) * R, 1.5, 0, TAU); ctx.fill();
      }
      break;
    }
    case 'Listen': {
      for (let i = 0; i < 5; i++) {
        const h = 3 + Math.abs(Math.sin(t * 9 + i * 0.9)) * 10;
        ctx.fillStyle = css(INK.CYAN, 0.9 * fade);
        ctx.beginPath(); ctx.roundRect(48 + i * 7, 68 - h, 4, h * 2, 2); ctx.fill();
      }
      break;
    }
    case 'Plant': {
      const grow = clamp01(t * 0.6);
      ctx.fillStyle = css(INK.BROWN, fade);
      ctx.beginPath(); ctx.roundRect(54, 64, 20, 12, 2); ctx.fill();
      ctx.strokeStyle = css(INK.GREEN, fade);
      ctx.lineWidth = 2.0;
      ctx.beginPath(); ctx.moveTo(64, 64); ctx.lineTo(64, 64 - 18 * grow); ctx.stroke();
      if (grow > 0.4) {
        ctx.fillStyle = css(INK.MINT, fade);
        ctx.beginPath(); ctx.ellipse(58, 64 - 14 * grow, 5 * grow, 2.6 * grow, -0.4, 0, TAU); ctx.fill();
        ctx.beginPath(); ctx.ellipse(70, 64 - 16 * grow, 5 * grow, 2.6 * grow, 0.4, 0, TAU); ctx.fill();
      }
      break;
    }
    case 'Search': {
      const mx = 64 + Math.sin(t * 2.4) * 28, my = 28 + Math.cos(t * 1.9) * 16;
      ctx.strokeStyle = css(INK.CYAN, 0.9 * fade);
      ctx.lineWidth = 2.2;
      ctx.beginPath(); ctx.arc(mx, my, 12, 0, TAU); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(mx + 8.5, my + 8.5); ctx.lineTo(mx + 17, my + 17); ctx.stroke();
      break;
    }
    case 'Photo': {
      const flash = Math.max(0, 1 - Math.abs(t - 1.5) * 4);
      ctx.strokeStyle = css(INK.WHITE, 0.8 * fade);
      ctx.lineWidth = 1.5;
      ctx.strokeRect(10, -24, 108, 96);
      if (flash > 0.05) {
        ctx.fillStyle = css(INK.WHITE, flash * 0.7);
        ctx.fillRect(0, -40, 128, 150);
      }
      break;
    }
    case 'Notify': {
      ctx.fillStyle = css(INK.AMBER, fade);
      ctx.beginPath(); ctx.arc(104, -14, 5, 0, TAU); ctx.fill();
      ctx.fillStyle = css(INK.BLACK, fade);
      ctx.font = 'bold 7px sans-serif';
      ctx.fillText('!', 102.5, -11.5);
      break;
    }
    case 'Say': {
      if (actText) {
        ctx.fillStyle = css(0x141b2b, 0.94 * fade);
        ctx.strokeStyle = css(INK.CYAN, 0.9 * fade);
        ctx.lineWidth = 1.4;
        ctx.beginPath(); ctx.roundRect(8, -32, 112, 22, 5); ctx.fill(); ctx.stroke();
        ctx.fillStyle = css(INK.WHITE, fade);
        ctx.font = 'bold 6px monospace';
        const shown = actText.slice(0, Math.min(actText.length, Math.max(1, Math.floor(t * 16))));
        ctx.fillText(shown.slice(0, 22), 14, -19);
      }
      break;
    }
    default:
      break;
  }
  ctx.restore();
}

// The whole face: the eyes, the mouth, the decorations and (when an act is active) its props.
export function drawFrame(ctx, snapshot, options = {}) {
  const f = faceFrame(snapshot);
  const open = 1 - Math.max(...(f.eyes.map((e) => e.blink || 0)), 0);
  const showDecor = options.decor !== false;
  const actName = snapshot.act || '';
  const actTime = snapshot.actTime || 0;
  const actDur = snapshot.actDur || 0;
  const actText = snapshot.actText || '';

  ctx.save();
  faceTransform(ctx, options.scale || 1);
  ctx.lineJoin = 'round';

  const frame = {
    cx: f.eyes.map((e) => (e ? e.x : 0)),
    cy: f.eyes.map((e) => (e ? e.y : 0)),
    w: f.eyes.map((e) => (e ? e.w : 0)),
    h: f.eyes.map((e) => (e ? e.h : 0)),
    gazeX: f.gazeX,
    gazeY: f.gazeY,
    mouthX: f.mouthX,
    mouthY: f.mouthY,
    mouthW: f.mouth.w || 0,
    time: f.time,
    ink: f.ink,
  };

  drawActPropsBack(ctx, frame, actName, actTime, actDur);

  for (let e = 0; e < 2; e++) {
    const p = f.eyes[e];
    if (!p) continue;
    drawEye(ctx, p.x, p.y, p, p.kind || 'SHAPE', e === 0, f.time, f.ink);
  }
  drawMouth(ctx, f.mouthX, f.mouthY, f.mouth, f.ink);

  if (showDecor) {
    for (const name of DECOR_NAMES) {
      let w = decorWeight(f.decor, DECOR[name]);
      if (DECOR[name] === DECOR.GLINT) w *= open;  // no sparkle on a closed eye
      if (w > 0.02) drawDecor(ctx, DECOR[name], frame, w);
    }
  }

  drawActPropsFront(ctx, frame, actName, actTime, actDur, actText);

  ctx.restore();
}

// ---- the life of an expression (for the catalogue) ---------------------------------
// The gallery draws every expression as the robot would live it: the wobble of the
// expression, the gaze that wanders inside its range, the blink now and then. This
// mirrors FaceEngine::update()/compose() without the graph (the gallery is a snapshot
// of a face, not the robot).

export class FaceSim {
  constructor(def) {
    this.def = def;
    this.t = Math.random() * 40;       // a different phase for every tile
    this.gx = new Spring(0);
    this.gy = new Spring(0);
    this.gazeX = 0;
    this.gazeY = 0;
    this.gazeNext = 0.8 + Math.random() * 2;
    this.blinkT = -1;
    this.blinkNext = 1 + Math.random() * 4;
    this.decor = new Array(18).fill(0);
    const flags = def.decor || 0;
    for (let i = 0; i < 18; i++) this.decor[i] = flags & (1 << i) ? 1 : 0;
  }

  // Advances the life of the face by dt seconds.
  update(dt) {
    this.t += dt;
    const def = this.def;

    // the gaze wanders inside the range of the expression
    const range = def.gazeRange === undefined ? 1 : def.gazeRange;
    this.gazeNext -= dt;
    if (this.gazeNext <= 0) {
      this.gazeX = (Math.random() * 1.9 - 0.95) * range;
      this.gazeY = (Math.random() * 1.5 - 0.75) * range;
      this.gazeNext = 0.9 + Math.random() * 3.3;
    }
    this.gx.update(this.gazeX, 24, dt);
    this.gy.update(this.gazeY, 24, dt);

    // the blink
    const rate = def.blinkRate === undefined ? 1 : def.blinkRate;
    this.blinkNext -= dt;
    if (this.blinkNext <= 0 && this.blinkT < 0 && rate > 0.05) {
      this.blinkT = 0;
      this.blinkNext = 2.2 + Math.random() * 3.8 / Math.max(0.2, rate);
    }
    let b = 0;
    if (this.blinkT >= 0) {
      this.blinkT += dt;
      const CLOSE = 0.075, HOLD = 0.035, OPEN = 0.13;
      const total = CLOSE + HOLD + OPEN;
      const t = this.blinkT;
      if (t < CLOSE) b = ease(EASE.IN_OUT, t / CLOSE);
      else if (t < CLOSE + HOLD) b = 1;
      else if (t < total) b = 1 - ease(EASE.OUT, (t - CLOSE - HOLD) / OPEN);
      else this.blinkT = -1;
    }
    this.blink = b;
    return this;
  }

  // The layer of life motion of the expression (FaceEngine::wobble).
  // The device sends the wobble as [name, amplitude, hertz]; an object with the same
  // three fields is accepted too (the gallery of the page builds it that way).
  layer() {
    const raw = this.def.wobble;
    const w = Array.isArray(raw)
      ? { kind: raw[0], amp: raw[1], hz: raw[2] }
      : (raw || { kind: 'NONE', amp: 0, hz: 1 });
    const l = { dx: 0, dy: 0, sw: 1, sh: 1, lid: 0 };
    const ph = this.t * (w.hz || 1);
    switch (w.kind) {
      case 'BREATHE': {
        const s = Math.sin(TAU * ph);
        l.sh = 1 + w.amp * s;
        l.dy = -w.amp * s * 8;
        break;
      }
      case 'BOUNCE': {
        const s = Math.abs(Math.sin(Math.PI * ph));
        l.dy = -w.amp * s;
        l.sh = 0.96 + 0.08 * s;
        l.sw = 1.03 - 0.05 * s;
        break;
      }
      case 'SHAKE':
        l.dx = w.amp * Math.sin(TAU * ph);
        break;
      case 'TREMBLE':
        l.dx = w.amp * Math.sin(TAU * ph) * 0.8;
        l.dy = w.amp * Math.sin(TAU * ph * 1.37 + 1.3) * 0.6;
        break;
      case 'SWAY':
        l.dx = w.amp * Math.sin(TAU * ph);
        break;
      case 'PULSE': {
        const s = Math.sin(TAU * ph);
        const beat = s > 0 ? s * s : 0;
        l.sw = l.sh = 1 + w.amp * beat;
        break;
      }
      case 'NOD': {
        const f = fract(ph);
        const sink = f < 0.78 ? smoothstepf(0, 0.78, f) : 1 - smoothstepf(0.78, 0.86, f);
        l.dy = w.amp * sink;
        l.lid = 0.2 * sink;
        break;
      }
      default:
        break;
    }
    return l;
  }

  // The frame this expression shows now, in the shape of /api/face/live.
  frame() {
    const def = this.def;
    const l = this.layer();
    const gx = this.gx.pos, gy = this.gy.pos;
    const close = this.blink || 0;
    const eyes = [];
    for (let e = 0; e < 2; e++) {
      const src = def.eyes[e] || {};
      const side = e === 0 ? -1 : 1;
      const p = Object.assign({}, src);
      const par = 1 - 0.13 * gx * side;
      const h0 = p.h * l.sh * par * (1 - 0.16 * Math.abs(gy));
      p.w = p.w * l.sw * (1 + 0.1 * close);
      p.h = lerpf(h0, 2, close);
      p.lidT = (p.lidT || 0) + l.lid;
      p.px = clampf(-side * (p.px || 0) + gx * 0.9, -1, 1);
      p.py = clampf((p.py || 0) - gy * 0.9, -1, 1);
      p.pupil = (p.pupil || 0) * (1 - close);
      const ax = e === 0 ? EYE_ANCHOR_LX - p.x : EYE_ANCHOR_RX + p.x;
      p.x = ax + gx * GAZE_PX_X + l.dx;
      p.y = EYE_ANCHOR_Y + p.y - gy * GAZE_PX_Y + l.dy + close * h0 * 0.1;
      p.kind = src.kind || 'SHAPE';
      p.blink = close;
      eyes.push(p);
    }
    return {
      eyes,
      mouth: Object.assign({}, def.mouth || {}),
      mouthX: 64 + gx * GAZE_PX_X * 0.5 + l.dx * 0.7,
      mouthY: EYE_ANCHOR_Y + (def.mouth ? def.mouth.y : 0) - gy * GAZE_PX_Y * 0.4 + l.dy * 0.5,
      ink: def.ink === undefined ? INK.CYAN : def.ink,
      gazeX: gx,
      gazeY: gy,
      decor: this.decor.slice(),
      time: this.t,
    };
  }
}
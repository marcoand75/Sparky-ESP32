// Sparky-ESP32 — Hero face animation
// Port of src/web/assets/face/face.js drawing primitives.
// Renders the robot's animated face on a <canvas>, cycling through expressions.
// Self-contained: no network requests, no API needed.

const FU_PX = 2.875;
const FU_ORIGIN_Y = 129;
const SCREEN_W = 368;
const SCREEN_H = 448;
const EYE_ANCHOR_LX = 40;
const EYE_ANCHOR_RX = 88;
const EYE_ANCHOR_Y = 32;
const GAZE_PX_X = 12;
const GAZE_PX_Y = 7;

const INK = {
  BLACK: 0x000000, WHITE: 0xFFFFFF, CYAN: 0x35E0FF, MINT: 0x50FFBE,
  GREEN: 0x5BE36A, LIME: 0xB6F04A, YELLOW: 0xFFD84A, AMBER: 0xFFB020,
  ORANGE: 0xFF8A3A, RED: 0xFF4030, PINK: 0xFF5A96, PURPLE: 0xB07CFF,
};
const DEG2RAD = 0.01745329252;
const TAU = Math.PI * 2;

function mixRgb(a, b, t) {
  if (t <= 0) return a;
  if (t >= 1) return b;
  const k = Math.floor(t * 256);
  const A = [a >> 16 & 255, a >> 8 & 255, a & 255];
  const B = [b >> 16 & 255, b >> 8 & 255, b & 255];
  const ch = i => A[i] + ((B[i] - A[i]) * k >> 8);
  return (ch(0) << 16) | (ch(1) << 8) | ch(2);
}
function lighten(c, t) { return mixRgb(c, 0xffffff, t); }
function darken(c, t) { return mixRgb(c, 0x000000, t); }
function css(c, alpha = 1) {
  const r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
  return alpha >= 1 ? `rgb(${r},${g},${b})` : `rgba(${r},${g},${b},${alpha})`;
}
function clampf(v, lo, hi) { return v < lo ? lo : v > hi ? hi : v; }
function clamp01(v) { return clampf(v, 0, 1); }
function lerpf(a, b, t) { return a + (b - a) * t; }

function easeOut(t) { t = clamp01(t); return 1 - Math.pow(1 - t, 3); }
function easeInOut(t) { t = clamp01(t); return t < 0.5 ? 4*t*t*t : 1 - Math.pow(-2*t+2,3)*0.5; }

class Spring {
  constructor(pos = 0) { this.pos = pos; this.vel = 0; }
  update(target, omega, dt) {
    const x = omega * dt;
    const e = 1 / (1 + x + 0.48*x*x + 0.235*x*x*x);
    const d = this.pos - target;
    const tmp = (this.vel + omega * d) * dt;
    this.vel = (this.vel - omega * tmp) * e;
    this.pos = target + (d + tmp) * e;
    return this.pos;
  }
}

// ---- eye outline (superellipse profile) -----------------------------------
const COLS = 32;
const HALF = COLS / 2;
const EXPONENTS = [1.2, 1.5, 2, 2.5, 3, 3.5, 4, 5, 6, 7, 8, 10, 12, 16];
let colX = null, profile = null;

function initTables() {
  if (profile) return;
  colX = new Float64Array(COLS + 1);
  for (let i = 0; i <= COLS; i++) colX[i] = -Math.cos(Math.PI * i / COLS);
  colX[0] = -1; colX[HALF] = 0; colX[COLS] = 1;
  profile = EXPONENTS.map(n => {
    const row = new Float64Array(HALF + 1);
    for (let i = 0; i <= HALF; i++) {
      const t = Math.abs(colX[i]);
      const v = 1 - Math.pow(t, n);
      row[i] = v <= 0 ? 0 : Math.pow(v, 1/n);
    }
    return row;
  });
}
initTables();

const REACH = [0.15, 0.3, 0.5], LIGHT = [0.25, 0.15, 0.08];

function tanDeg(deg) {
  const x = clampf(deg, -60, 60) * DEG2RAD;
  const x2 = x*x;
  return x * (1 + x2*(0.333333 + x2*(0.133333 + x2*0.053968)));
}

function eyeOutline(cx, cy, p, inner, grow) {
  if (!p || p.h < 0.5) return null;
  const hh = p.h * 0.5;
  const pts = [];
  for (let i = 0; i <= COLS; i++) {
    const xfu = colX[i];
    const prof = profile[p.kind === 'HAPPY' ? 1 : p.kind === 'SAD' ? 0 : p.kind === 'SURPRISED' ? 2 : 6][Math.min(HALF, Math.round(Math.abs(xfu) * HALF))];
    const wy = cx + xfu * (40 + grow * 4) * (p.wobble || 0) * 0.1;
    const ey = cy - hh * prof + (p.hClose || 0) * 8;
    const ex = cx + xfu * (40 + grow * 4);
    pts.push(ex, ey);
  }
  return new Float64Array(pts);
}

function drawEye(ctx, cx, cy, p, kind, left, time, ink, grow = 0, lit = true) {
  if (!lit) return;
  const inner = left ? 1 : -1;
  const hh = (p.h < 2 ? 2 : p.h) * 0.5;
  const shine = clampf(hh / 6, 0.25, 1);
  const reach = clampf(hh / 8, 0.4, 1);
  const bodyGrad = ctx.createLinearGradient(0, cy - hh, 0, cy + hh);
  bodyGrad.addColorStop(0, css(lighten(ink, 0.34)));
  bodyGrad.addColorStop(1, css(darken(ink, 0.06)));

  // halo rings
  if (shine > 0.01) {
    for (let i = 0; i < 3 && shine > 0.01; i++) {
      const rim = eyeOutline(cx, cy, p, inner, grow + REACH[i] * reach);
      if (!rim) continue;
      ctx.beginPath();
      for (let j = 0; j < rim.length; j += 2) {
        j === 0 ? ctx.moveTo(rim[j], rim[j+1]) : ctx.lineTo(rim[j], rim[j+1]);
      }
      const xy2 = eyeOutline(cx, cy, p, inner, grow);
      if (xy2) { for (let j = 0; j < xy2.length; j += 2) ctx.lineTo(xy2[j], xy2[j+1]); ctx.closePath(); }
      ctx.fillStyle = css(ink, LIGHT[i] * shine);
      ctx.fill('evenodd');
    }
  }
  // eye body
  const xy = eyeOutline(cx, cy, p, inner, grow);
  if (!xy) return;
  ctx.beginPath();
  ctx.moveTo(xy[0], xy[1]);
  for (let i = 2; i < xy.length; i += 2) ctx.lineTo(xy[i], xy[i+1]);
  ctx.closePath();
  ctx.fillStyle = bodyGrad;
  ctx.fill();
  // pupil
  drawPupil(ctx, cx, cy, p, ink);
}

function drawPupil(ctx, cx, cy, p, ink) {
  const px = cx + (p.gazeX || 0) * GAZE_PX_X * 0.5;
  const py = cy - (p.h || 0.5) * 4 + (p.gazeY || 0) * GAZE_PX_Y * 0.3;
  const r = Math.max(2, (p.h || 0.5) * 3.5);
  ctx.beginPath();
  ctx.arc(px, py, r, 0, TAU);
  ctx.fillStyle = css(ink);
  ctx.fill();
  // shine
  ctx.beginPath();
  ctx.arc(px - r*0.3, py - r*0.3, r*0.25, 0, TAU);
  ctx.fillStyle = css(INK.WHITE, 0.9);
  ctx.fill();
}

function drawMouth(ctx, cx, cy, m, ink) {
  if (!m) return;
  const y = cy + 22;
  ctx.beginPath();
  const open = m.open || 0;
  const width = 20;
  const curve = m.curve || 0;
  ctx.moveTo(cx - width, y);
  ctx.quadraticCurveTo(cx, y + curve + open * 6, cx + width, y);
  ctx.strokeStyle = css(ink);
  ctx.lineWidth = 2.5;
  ctx.lineCap = 'round';
  ctx.stroke();
  if (open > 0.3) {
    ctx.beginPath();
    ctx.ellipse(cx, y + open * 4, width * 0.6, open * 4, 0, 0, TAU);
    ctx.fillStyle = css(darken(ink, 0.5));
    ctx.fill();
  }
}

// ---- expression catalog --------------------------------------------------
const EXPRESSIONS = [
  { name: 'neutral',   eyes: 'NORMAL', hL: 0.95, hR: 0.95, wobble: 0, gazeX: 0, gazeY: 0, mouth: {curve: 0, open: 0}, blinkMs: 2800 },
  { name: 'happy',     eyes: 'HAPPY',  hL: 0.7,  hR: 0.7,  wobble: 0.3, gazeX: 0.2, gazeY: -0.1, mouth: {curve: 8, open: 0}, blinkMs: 3200 },
  { name: 'curious',   eyes: 'NORMAL', hL: 0.85, hR: 0.95, wobble: 0.1, gazeX: 0.5, gazeY: 0.2, mouth: {curve: 1, open: 0}, blinkMs: 2600 },
  { name: 'sleepy',    eyes: 'NORMAL', hL: 0.4,  hR: 0.35, wobble: 0, gazeX: 0, gazeY: 0.1, mouth: {curve: 0, open: 0}, blinkMs: 4000 },
  { name: 'surprised', eyes: 'SURPRISED', hL: 1.0, hR: 1.0, wobble: 0.2, gazeX: 0, gazeY: -0.3, mouth: {curve: 0, open: 0.6}, blinkMs: 2400 },
  { name: 'love',      eyes: 'HAPPY',  hL: 0.5,  hR: 0.5,  wobble: 0.1, gazeX: 0.3, gazeY: -0.2, mouth: {curve: 10, open: 0}, blinkMs: 3000 },
];

// ---- main renderer -------------------------------------------------------
export class HeroFace {
  constructor(canvas, options = {}) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.scale = options.scale || 0.54; // ~200px wide from 368
    this.currentExpr = 0;
    this.nextExpr = 1;
    this.exprTime = 0;
    this.blinkSpring = new Spring(0);
    this.time = 0;
    this.lastFrame = performance.now();
    this.inkColor = options.ink || INK.CYAN;
    this.autoCycle = options.autoCycle !== false;
    this.running = false;
  }

  resize() {
    const w = Math.round(SCREEN_W * this.scale);
    const h = Math.round(SCREEN_H * this.scale);
    this.canvas.width = w;
    this.canvas.height = h;
    this.canvas.style.width = w + 'px';
    this.canvas.style.height = h + 'px';
  }

  start() {
    if (this.running) return;
    this.running = true;
    this.resize();
    this._loop();
  }

  stop() { this.running = false; }

  _loop() {
    if (!this.running) return;
    const now = performance.now();
    const dt = Math.min(32, now - this.lastFrame) / 1000;
    this.lastFrame = now;
    this.time += dt;
    this.exprTime += dt;

    // auto-cycle expressions
    if (this.autoCycle && this.exprTime > 3.5) {
      this.exprTime = 0;
      this.currentExpr = this.nextExpr;
      this.nextExpr = (this.nextExpr + 1) % EXPRESSIONS.length;
    }

    this._render(dt);
    requestAnimationFrame(() => this._loop());
  }

  _render(dt) {
    const ctx = this.ctx;
    const s = this.scale;
    ctx.clearRect(0, 0, this.canvas.width, this.canvas.height);

    // black background (AMOLED off pixels)
    ctx.fillStyle = '#000';
    ctx.fillRect(0, 0, this.canvas.width, this.canvas.height);

    ctx.save();
    ctx.setTransform(FU_PX * s, 0, 0, FU_PX * s, 0, FU_ORIGIN_Y * s);

    const exprs = EXPRESSIONS;
    const cur = exprs[this.currentExpr];
    const nxt = exprs[this.nextExpr];
    const t = easeInOut(clamp01(this.exprTime / 1.2));

    // interpolate params
    const hL = lerpf(cur.hL, nxt.hL, t) + this.blinkSpring.pos;
    const hR = lerpf(cur.hR, nxt.hR, t) + this.blinkSpring.pos;
    const wobble = lerpf(cur.wobble, nxt.wobble, t);
    const gazeX = lerpf(cur.gazeX, nxt.gazeX, t);
    const gazeY = lerpf(cur.gazeY, nxt.gazeY, t);
    const mc = lerpf(cur.mouth.curve, nxt.mouth.curve, t);
    const mo = lerpf(cur.mouth.open, nxt.mouth.open, t);

    // subtle ambient glow behind eyes
    const glow = ctx.createRadialGradient(64, 28, 0, 64, 28, 50);
    glow.addColorStop(0, css(this.inkColor, 0.08));
    glow.addColorStop(1, 'transparent');
    ctx.fillStyle = glow;
    ctx.fillRect(0, 0, SCREEN_W, 80);

    // left eye
    const lp = { h: hL, wobble, gazeX, gazeY, kind: cur.eyes };
    drawEye(ctx, EYE_ANCHOR_LX, EYE_ANCHOR_Y, lp, cur.eyes, true, this.time, this.inkColor, 0, true);

    // right eye
    const rp = { h: hR, wobble, gazeX, gazeY, kind: nxt.eyes };
    drawEye(ctx, EYE_ANCHOR_RX, EYE_ANCHOR_Y, rp, nxt.eyes, false, this.time, this.inkColor, 0, true);

    // mouth
    drawMouth(ctx, 64, 50, { curve: mc, open: mo }, this.inkColor);

    // blink
    const blinkTarget = Math.sin(this.time * 0.8) > 0.97 ? -0.9 : 0;
    this.blinkSpring.update(blinkTarget, 18, dt);

    ctx.restore();

    // subtle screen glow overlay
    const grad = ctx.createLinearGradient(0, 0, 0, this.canvas.height);
    grad.addColorStop(0, css(this.inkColor, 0.03));
    grad.addColorStop(1, 'transparent');
    ctx.fillStyle = grad;
    ctx.fillRect(0, 0, this.canvas.width, this.canvas.height);
  }
}

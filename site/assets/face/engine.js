// The face engine of the firmware, ported to the browser.
//
// Sources (the port is line by line, the names are the same):
//   sparky-amoled/src/face/FaceEngine.cpp        the engine: transitions, acts, life
//   sparky-amoled/src/face/FaceMath.h            the blending of the poses
//   sparky-amoled/src/face/ExpressionGraph.cpp   the graph of the expressions
//   sparky-amoled/src/face/ActKit.h              the toolbox of the acts
//   sparky-amoled/src/face/ActsMotion.cpp        the acts ported here
//   sparky-amoled/src/core/MathUtil.h             the random numbers and the springs
//
// The numbers never come from the browser: the catalogue of the expressions is the
// same file that the device serves on /api/face/exprs (sparky-amoled/tools/facecheck/
// exprs.json), and the renderer is the same port that the web UI of the robot uses
// (site/assets/face/face.js). The homepage shows the face of the robot, not a
// drawing that looks like it.

import {
  EASE,
  ease,
  clampf,
  clamp01,
  lerpf,
  smoothstepf,
  mixRgb,
  lighten,
  darken,
  css,
  Spring,
  INK,
} from './face.js';
import { EX, EX_NAMES, EDGES, MOOD_HUB } from './graph.js';

const TAU = Math.PI * 2;
const EX_NONE = 0xff;

// The graph stores the name of the easing (as the C++ does with its macros).
const EASE_BY_NAME = {
  LINEAR: EASE.LINEAR,
  IN_OUT: EASE.IN_OUT,
  OUT: EASE.OUT,
  OUT_BACK: EASE.OUT_BACK,
};

// ---- the random numbers of the firmware (MathUtil.h: xorshift32) -----------------

export class Rng {
  constructor(seed = 0x1234abcd) {
    this.s = (seed >>> 0) || 0x1234abcd;
  }

  seed(seed) {
    this.s = (seed >>> 0) || 0x1234abcd;
  }

  next() {
    let x = this.s >>> 0;
    x = (x ^ (x << 13)) >>> 0;
    x = (x ^ (x >>> 17)) >>> 0;
    x = (x ^ (x << 5)) >>> 0;
    this.s = x;
    return x;
  }

  unit() {
    return (this.next() >>> 8) * (1 / 16777216);
  }

  range(lo, hi) {
    return lo + (hi - lo) * this.unit();
  }

  rangeInt(lo, hi) {
    return hi > lo ? lo + (this.next() % (hi - lo)) : lo;
  }

  chance(p) {
    return this.unit() < p;
  }
}

// ---- the blending of the poses (FaceMath.h) --------------------------------------

export function lerpEye(a, b, t) {
  const r = {};
  const keys = [
    'x', 'y', 'w', 'h', 'nTop', 'nBot',
    'lidT', 'lidTAng', 'lidTBend', 'lidB', 'lidBAng', 'lidBBend',
    'pupil',
  ];
  for (const key of keys) r[key] = lerpf(a[key] || 0, b[key] || 0, t);

  // An eye without pupil has no opinion about its shape or place.
  const pa = a.pupil > 0.001;
  const pb = b.pupil > 0.001;
  const wa = a.pupilW > 0.001 ? a.pupilW : 1.0;
  const wb = b.pupilW > 0.001 ? b.pupilW : 1.0;
  if (pa && !pb) {
    r.pupilW = wa;
    r.px = a.px;
    r.py = a.py;
  } else if (pb && !pa) {
    r.pupilW = wb;
    r.px = b.px;
    r.py = b.py;
  } else {
    r.pupilW = lerpf(wa, wb, t);
    r.px = lerpf(a.px, b.px, t);
    r.py = lerpf(a.py, b.py, t);
  }
  return r;
}

export function lerpMouth(a, b, t) {
  const ha = a.w >= 2.0;
  const hb = b.w >= 2.0;
  if (!ha && !hb) return { w: 0, curve: 0, open: 0, y: 0, tilt: 0 };
  if (!ha) return { ...b, w: b.w * t, open: b.open * t };
  if (!hb) return { ...a, w: a.w * (1.0 - t), open: a.open * (1.0 - t) };
  return {
    w: lerpf(a.w, b.w, t),
    curve: lerpf(a.curve, b.curve, t),
    open: lerpf(a.open, b.open, t),
    y: lerpf(a.y, b.y, t),
    tilt: lerpf(a.tilt, b.tilt, t),
  };
}

// ---- the graph of the expressions (ExpressionGraph.cpp) ---------------------------

export const GRAPH = {
  edges: EDGES,

  find(a, b) {
    for (const edge of EDGES) {
      if ((edge[0] === a && edge[1] === b) || (edge[0] === b && edge[1] === a)) return edge;
    }
    return null;
  },

  // Dijkstra over a handful of nodes; runs only when a new target is requested.
  path(from, to, maxLen = 16) {
    if (from >= EX_NAMES.length || to >= EX_NAMES.length || from === to) return [];
    const count = EX_NAMES.length;
    const dist = new Uint32Array(count).fill(0xffffffff);
    const prev = new Uint8Array(count).fill(EX_NONE);
    const done = new Uint8Array(count);
    dist[from] = 0;

    for (;;) {
      let u = -1;
      let best = 0xffffffff;
      for (let i = 0; i < count; i++) {
        if (!done[i] && dist[i] < best) {
          best = dist[i];
          u = i;
        }
      }
      if (u < 0 || u === to) break;
      done[u] = 1;
      for (const edge of EDGES) {
        let v = -1;
        if (edge[0] === u) v = edge[1];
        else if (edge[1] === u) v = edge[0];
        if (v < 0 || done[v]) continue;
        // Every hop also costs a little, so short chains win over long ones.
        const nd = (dist[u] + edge[2] + 120) >>> 0;
        if (nd < dist[v]) {
          dist[v] = nd;
          prev[v] = u;
        }
      }
    }

    if (prev[to] === EX_NONE) return [to];

    const rev = [];
    for (let v = to; v !== from && rev.length < count; v = prev[v]) rev.push(v);
    const n = Math.min(rev.length, maxLen);
    const out = [];
    for (let i = 0; i < n; i++) out.push(rev[rev.length - 1 - i]);
    return out;
  },

  hub(mood) {
    return mood < MOOD_HUB.length ? MOOD_HUB[mood] : EX.NORMAL;
  },
};

// ---- the toolbox of the acts (ActKit.h) ------------------------------------------

const seg = (t, a, b) => clamp01((t - a) / (b - a));
const inOut = (x) => ease(EASE.IN_OUT, x);
const outBack = (x) => ease(EASE.OUT_BACK, x);
const easeOut = (x) => ease(EASE.OUT, x);
const easeIn = (x) => ease(EASE.IN, x);
const fractf = (v) => v - Math.floor(v);

// Rises during `in` seconds, stays at 1 and falls during the last `out` seconds.
const envelope = (f, inSec, outSec) =>
  inOut(seg(f.t, 0, inSec)) * (1 - inOut(seg(f.t, f.duration - outSec, f.duration)));

// 0 -> 1 -> 0 between a and b.
const bump = (t, a, b) => Math.sin(seg(t, a, b) * Math.PI);

// Repeatable pseudo random number in 0..1 for an integer.
function hash01(n) {
  let x = (Math.imul(n | 0, 374761393) + 668265263) >>> 0;
  x = Math.imul(x ^ (x >>> 13), 1274126177) >>> 0;
  x = (x ^ (x >>> 16)) >>> 0;
  return (x & 0xffffff) * (1 / 16777216);
}

// Round dot of `size` units, the usual target when the eyes turn into things.
const dotEye = (x, y, size) => ({
  x, y, w: size, h: size, nTop: 2, nBot: 2,
  lidT: 0, lidTAng: 0, lidTBend: 0, lidB: 0, lidBAng: 0, lidBBend: 0,
  pupil: 0, pupilW: 1, px: 0, py: 0,
});

const mixEye = (eye, target, k) => Object.assign(eye, lerpEye(eye, target, k));

function blinkBoth(f, amount) {
  if (amount > f.blink[0]) f.blink[0] = amount;
  if (amount > f.blink[1]) f.blink[1] = amount;
}

// A quick blink centered on the moment `at`.
const blinkAt = (f, at) => blinkBoth(f, bump(f.t, at - 0.09, at + 0.11));

// Blends the color of the face towards `to`.
const tint = (f, to, k) => {
  f.ink = mixRgb(f.ink, to, clamp01(k));
};

function setEars(f, l, r, gesture = 'STILL', amp = 0, hz = 0) {
  f.ears.left = l;
  f.ears.right = r;
  f.ears.gesture = gesture;
  f.ears.amp = amp;
  f.ears.hz = hz;
}

// ---- the acts (ActsMotion.cpp) ----------------------------------------------------

// Yes: nods.
function actYesPose(f) {
  const k = envelope(f, 0.2, 0.35);
  const s = Math.sin((f.t - 0.15) * TAU * 1.7);
  f.dy[0] = f.dy[1] = 7.0 * s * k;
  for (let e = 0; e < 2; e++) {
    f.pose.eye[e].lidB += 0.14 * k;
    f.pose.eye[e].lidBBend += 0.2 * k;
    if (s > 0) f.pose.eye[e].h *= 1 - 0.10 * k * s;
  }
  tint(f, INK.MINT, 0.7 * k);
  setEars(f, f.ears.left + 12.0 * k, f.ears.right + 12.0 * k, 'WIGGLE', 14.0 * k, 1.7);
  if (f.crossed(0.2)) f.chirp = 'HAPPY';
}

// No: shakes the head.
function actNoPose(f) {
  const k = envelope(f, 0.2, 0.35);
  const s = Math.sin((f.t - 0.1) * TAU * 2.0);
  f.dx[0] = f.dx[1] = 10.0 * s * k;
  // the eye that leads the turn is seen narrower
  f.pose.eye[0].w *= 1 + 0.12 * s * k;
  f.pose.eye[1].w *= 1 - 0.12 * s * k;
  for (let e = 0; e < 2; e++) f.pose.eye[e].lidT += 0.12 * k;
  tint(f, INK.ORANGE, 0.7 * k);
  setEars(f, f.ears.left, f.ears.right, 'FLAP', 16.0 * k, 2.0);
  if (f.crossed(0.2)) f.chirp = 'SAD';
}

// EyeRoll.
function actEyeRollPose(f) {
  const k = envelope(f, 0.3, 0.35);
  const u = inOut(seg(f.t, 0.35, 1.75));
  const gx = Math.sin(TAU * u);
  const gy = (1 - Math.cos(TAU * u)) * 0.5;
  f.gazeX = gx * 0.5;
  f.gazeY = gy * 0.6;
  for (let e = 0; e < 2; e++) {
    const p = f.pose.eye[e];
    const inner = e === 0 ? 1.0 : -1.0;
    p.pupil = 0.5 * k;
    p.pupilW = 1.0;
    p.px = gx * inner * 0.6;
    p.py = -gy * 0.9;
    p.lidT -= 0.22 * k * gy; // opens the eyes to look up
    p.h += 6.0 * k;
  }
  setEars(f, 42.0, 42.0);
}

// Peek: hides under the screen and looks over the edge.
const PEEK_HIDDEN = 92.0;
const PEEK_EDGE = 66.0;

function actPeekPose(f) {
  const t = f.t;
  let y;
  if (t < 0.5) {
    const a = t / 0.5;
    y = a < 0.3 ? -5.0 * easeOut(a / 0.3) : lerpf(-5.0, PEEK_HIDDEN, easeIn((a - 0.3) / 0.7));
  } else if (t < 1.2) {
    y = PEEK_HIDDEN;
  } else if (t < 1.9) {
    y = lerpf(PEEK_HIDDEN, PEEK_EDGE, inOut(seg(t, 1.2, 1.9)));
  } else if (t < 3.2) {
    y = PEEK_EDGE;
    f.gazeX = -0.85 * bump(t, 1.95, 2.55) + 0.85 * bump(t, 2.6, 3.2);
  } else {
    y = lerpf(PEEK_EDGE, 0.0, outBack(seg(t, 3.2, 3.7)));
  }
  f.dy[0] = f.dy[1] = y;
  // closer together, so both fit in the bottom of the glass
  const low = clamp01(y / PEEK_EDGE);
  for (let e = 0; e < 2; e++) f.pose.eye[e].x -= 5.0 * low;
  blinkAt(f, 4.1);
  if (t < 1.2) setEars(f, 10.0, 10.0);
  else if (t < 3.2) setEars(f, 70.0, 70.0, 'TWITCH', 12.0, 2.0);
  else setEars(f, 105.0, 105.0);
  if (f.crossed(3.2)) f.chirp = 'HELLO';
}

// Dash: runs out of the screen and comes back from the other side.
function dashX(t) {
  if (t < 0.0) return 0.0;
  if (t < 0.35) return -8.0 * inOut(t / 0.35);
  if (t < 0.8) return -8.0 + easeIn((t - 0.35) / 0.45) * 170.0;
  if (t < 1.5) return -170.0 * (1 - outBack((t - 0.8) / 0.7));
  return 0.0;
}

function actDashPose(f) {
  const x = dashX(f.t);
  let v = (x - dashX(f.t - 0.02)) / 0.02;
  if (f.t >= 0.8 && f.t < 0.82) v = 900.0; // the jump between the two edges is not speed
  const stretch = clamp01(Math.abs(v) / 900.0);
  f.dx[0] = f.dx[1] = x;
  for (let e = 0; e < 2; e++) {
    f.pose.eye[e].w *= 1 + 0.30 * stretch;
    f.pose.eye[e].h *= 1 - 0.18 * stretch;
  }
  f.gazeX = 0.7 * seg(f.t, 0.05, 0.3) * (1 - seg(f.t, 1.2, 1.5));
  if (f.t < 1.3) setEars(f, 12.0, 12.0);
  else setEars(f, 110.0, 110.0, 'WIGGLE', 10.0, 3.0);
  blinkAt(f, 1.85);
  if (f.crossed(0.35)) f.chirp = 'WHOOSH';
}

function actDashDraw(ctx, f, face, layer) {
  if (layer !== 'BACK') return;
  let v = (dashX(f.t) - dashX(f.t - 0.02)) / 0.02;
  if (f.t >= 0.8 && f.t < 0.82) v = 900.0;
  if (Math.abs(v) < 150.0) return;
  const len = Math.min(46.0, Math.abs(v) * 0.05);
  const off = [-10.0, 0.0, 10.0];
  const lengths = [0.7, 1.0, 0.55];
  ctx.save();
  ctx.strokeStyle = css(lighten(face.ink, 0.4), 0.75);
  ctx.lineWidth = 1.6;
  ctx.lineCap = 'round';
  for (let e = 0; e < 2; e++) {
    const edge = face.cx[e] - face.w[e] * 0.5 - 4.0; // it always runs to the right
    for (let i = 0; i < 3; i++) {
      const y = face.cy[e] + off[i];
      ctx.beginPath();
      ctx.moveTo(edge, y);
      ctx.lineTo(edge - len * lengths[i], y);
      ctx.stroke();
    }
  }
  ctx.restore();
}

// Exclaim: the eyes join into a "!".
function actExclaimPose(f) {
  const inK = outBack(seg(f.t, 0.0, 0.32));
  const outK = inOut(seg(f.t, f.duration - 0.4, f.duration));
  const k = inK * (1 - outK);
  const bar = {
    x: -24, y: -9, w: 11, h: 34, nTop: 3.5, nBot: 3.5,
    lidT: 0, lidTAng: 0, lidTBend: 0, lidB: 0, lidBAng: 0, lidBBend: 0,
    pupil: 0, pupilW: 1, px: 0, py: 0,
  };
  const dot = dotEye(-24, 21, 11);
  mixEye(f.pose.eye[0], bar, k);
  mixEye(f.pose.eye[1], dot, k);
  f.pose.mouth.w *= 1 - clamp01(k);
  const shake = bump(f.t, 0.32, 0.95);
  f.dx[0] = f.dx[1] = Math.sin(f.t * 44.0) * 1.6 * shake;
  tint(f, INK.AMBER, k);
  setEars(f, 92.0, 92.0, 'TREMBLE', 5.0 * shake, 12.0);
  if (f.crossed(0.2)) f.chirp = 'SURPRISE';
}

// Thinking: the eyes become "...".
function thinkPulse(t, i) {
  const p = fractf((t - 0.35) * 0.95 - i * 0.17);
  return p < 0.5 ? Math.sin(p * 2.0 * Math.PI) : 0.0;
}

function actThinkingPose(f) {
  const k = envelope(f, 0.35, 0.4);
  for (let e = 0; e < 2; e++) {
    const pulse = thinkPulse(f.t, e === 0 ? 0 : 2) * k;
    mixEye(f.pose.eye[e], dotEye(0, 0, 10 * (1 + 0.3 * pulse)), k);
    f.dy[e] = -5.0 * pulse;
  }
  setEars(f, 106.0, 60.0, 'TWITCH', 10.0, 0.9);
  if (f.crossed(0.1)) f.chirp = 'QUESTION';
}

function actThinkingDraw(ctx, f, face, layer) {
  if (layer !== 'FRONT') return;
  const k = envelope(f, 0.35, 0.4);
  const pulse = thinkPulse(f.t, 1) * k;
  const r = 5.0 * k * (1 + 0.3 * pulse);
  const y = 32.0 - 5.0 * pulse;
  ctx.save();
  const glow = ctx.createRadialGradient(64, y, 0, 64, y, r + 2);
  glow.addColorStop(0, css(face.ink, 0.18));
  glow.addColorStop(1, css(face.ink, 0));
  ctx.fillStyle = glow;
  ctx.beginPath();
  ctx.arc(64, y, r + 2, 0, TAU);
  ctx.fill();
  const body = ctx.createLinearGradient(0, y - r, 0, y + r);
  body.addColorStop(0, css(lighten(face.ink, 0.34)));
  body.addColorStop(1, css(face.ink));
  ctx.fillStyle = body;
  ctx.beginPath();
  ctx.arc(64, y, r, 0, TAU);
  ctx.fill();
  ctx.restore();
}

// Read: follows the lines of text that appear as it reads.
const READ_T0 = 0.45;
const READ_LINE = 1.2;
const READ_SWEEP = 0.95;

function actReadPose(f) {
  const k = envelope(f, 0.35, 0.4);
  let line = Math.floor((f.t - READ_T0) / READ_LINE);
  if (line < 0) line = 0;
  if (line > 2) line = 2;
  const u = seg(f.t, READ_T0 + line * READ_LINE, READ_T0 + line * READ_LINE + READ_SWEEP);
  f.gazeX = lerpf(-0.8, 0.8, u) * k;
  f.gazeY = (-0.45 - 0.17 * line) * k;
  for (let e = 0; e < 2; e++) f.pose.eye[e].y -= 9.0 * k;
  setEars(f, 118.0, 118.0);
}

function actReadDraw(ctx, f, face, layer) {
  if (layer !== 'BACK') return;
  const k = envelope(f, 0.35, 0.4);
  if (k < 0.5) return;
  ctx.save();
  ctx.strokeStyle = css(INK.ICE, 0.9);
  ctx.lineWidth = 1.7;
  ctx.lineCap = 'round';
  for (let row = 0; row < 3; row++) {
    const u = seg(f.t, READ_T0 + row * READ_LINE, READ_T0 + row * READ_LINE + READ_SWEEP);
    const y = 60.0 + row * 7.0;
    const half = 52; // the stage is 128 units wide
    const left = 64 - half;
    const right = 64 + half;
    const limit = left + (right - left) * u;
    let x = left;
    for (let n = 0; x < right - 2.0; n++) {
      const len = 5.0 + hash01(row * 31 + n) * 15.0;
      const end = Math.min(x + len, right);
      if (x < limit) {
        ctx.beginPath();
        ctx.moveTo(x, y);
        ctx.lineTo(Math.min(end, limit), y);
        ctx.stroke();
      }
      x = end + 4.5;
    }
  }
  ctx.restore();
}

// Sneeze.
function actSneezePose(f) {
  const t = f.t;
  const level = (inOut(seg(t, 0.2, 0.45)) + inOut(seg(t, 0.7, 0.95)) + inOut(seg(t, 1.2, 1.45))) / 3;
  const m = { w: 0, curve: 0, open: 0, y: 22, tilt: 0 };
  if (t < 1.6) {
    for (let e = 0; e < 2; e++) {
      f.pose.eye[e].lidT += 0.45 * level;
      f.pose.eye[e].lidB += 0.10 * level;
    }
    f.dy[0] = f.dy[1] = -7.0 * level;
    f.dx[0] = f.dx[1] = Math.sin(t * 55.0) * 1.2 * level;
    m.w = 12.0 * level;
    m.open = 0.7;
    setEars(f, lerpf(80.0, 12.0, level), lerpf(80.0, 12.0, level));
  } else if (t < 2.1) {
    for (let e = 0; e < 2; e++) {
      f.kind[e] = 'CHEVRON';
      f.pose.eye[e].w = 30.0;
      f.pose.eye[e].h = 22.0;
    }
    const slam = lerpf(-7.0, 9.0, easeOut(seg(t, 1.6, 1.68)));
    f.dy[0] = f.dy[1] = slam * (1 - inOut(seg(t, 1.75, 2.1)));
    f.dx[0] = f.dx[1] = Math.sin(t * 70.0) * 2.0 * (1 - seg(t, 1.6, 2.0));
    m.w = 18.0;
    m.open = 1.0;
    setEars(f, 140.0, 140.0);
  } else {
    const dazed = 1 - seg(t, 2.3, 3.0);
    for (let e = 0; e < 2; e++) f.pose.eye[e].lidT += 0.3 * dazed;
    m.w = 18.0 * (1 - seg(t, 2.1, 2.4));
    m.open = 1 - seg(t, 2.1, 2.4);
    blinkAt(f, 2.65);
    blinkAt(f, 3.0);
    setEars(f, 80.0, 80.0);
  }
  blinkBoth(f, bump(t, 2.0, 2.25)); // hides the change of eye
  f.pose.mouth = m;
  tint(f, INK.ROSE, level * (1 - seg(t, 1.6, 2.4)));
  if (f.crossed(1.6)) f.chirp = 'SNEEZE';
}

function actSneezeDraw(ctx, f, face, layer) {
  if (layer !== 'FRONT') return;
  const u = f.t - 1.62;
  const life = 0.5;
  if (u < 0.0 || u > life) return;
  ctx.save();
  for (let i = 0; i < 14; i++) {
    const left = (i & 1) !== 0;
    const spread = (hash01(i * 7) - 0.5) * 1.3;
    const a = (left ? Math.PI : 0) + spread;
    const speed = 70.0 + hash01(i * 13) * 70.0;
    const d = speed * u * (1 - 0.6 * u / life);
    const co = Math.cos(a);
    const si = Math.sin(a);
    ctx.fillStyle = css(INK.SKY, 1 - u / life);
    ctx.beginPath();
    ctx.arc(64 + co * (10 + d), 56 + si * d * 0.6, 1.6 * (1 - u / life) + 0.6, 0, TAU);
    ctx.fill();
  }
  ctx.restore();
}

// Glitch: the face breaks.
function actGlitchPose(f) {
  const g = envelope(f, 0.15, 0.3);
  const fi = Math.floor(f.t * 20.0);
  f.dx[0] = f.dx[1] = (hash01(fi * 3 + 1) - 0.5) * 7.0 * g;
  if (hash01(fi * 5 + 2) < 0.15 * g) blinkBoth(f, 1.0);
  // the colors break too
  const pick = hash01(fi * 41 + 3);
  if (pick < 0.22 * g) f.ink = 0xff30c0;
  else if (pick < 0.40 * g) f.ink = 0x40ff60;
  setEars(f, f.ears.left, f.ears.right, 'TREMBLE', 8.0 * g, 14.0);
  if (f.crossed(0.15) || f.crossed(0.8)) f.chirp = 'BLIP';
}

// Scanner: the beam goes over the face.
function scanX(t) {
  if (t < 1.2) return lerpf(-8.0, 136.0, inOut(seg(t, 0.2, 1.2)));
  return lerpf(136.0, -8.0, inOut(seg(t, 1.2, 2.2)));
}

function actScannerPose(f) {
  const k = envelope(f, 0.2, 0.25);
  f.gazeX = clampf((scanX(f.t) - 64.0) / 64.0, -1.0, 1.0) * k;
  for (let e = 0; e < 2; e++) f.pose.eye[e].lidT += 0.16 * k;
  setEars(f, 120.0, 120.0);
  if (f.crossed(0.2) || f.crossed(1.2)) f.chirp = 'BLIP';
}

function actScannerDraw(ctx, f, face, layer) {
  if (layer !== 'POST') return;
  const x = scanX(f.t);
  const dir = f.t < 1.2 ? 1 : -1;
  const beam = 0x40ff90;
  ctx.save();
  for (let i = 12; i >= 1; i--) {
    const gx = x - dir * (i * 4 + 2);
    ctx.fillStyle = css(beam, 0.34 * (1 - i / 13));
    ctx.fillRect(dir > 0 ? gx - 3 : gx, -40, 4, 128);
  }
  ctx.fillStyle = css(beam, 0.55);
  ctx.fillRect(x - 3, -40, 6, 128);
  ctx.fillStyle = css(INK.WHITE, 0.9);
  ctx.fillRect(x - 1, -40, 2, 128);
  ctx.restore();
}

// PowerOn: the old TV tube.
function actPowerOnPose(f) {
  const up = seg(f.t, 0.45, 1.3);
  setEars(f, lerpf(0.0, f.ears.left, up), lerpf(0.0, f.ears.right, up));
  blinkAt(f, 1.35);
  if (f.crossed(0.12)) f.chirp = 'POWER_ON';
}

function actPowerOnDraw(ctx, f, face, layer) {
  if (layer !== 'POST') return;
  const phase = seg(f.t, 0.12, 1.0);
  if (phase >= 1.0) return;
  if (phase < 0.35) {
    const w = lerpf(3.0, 120.0, easeOut(phase / 0.35));
    ctx.save();
    ctx.fillStyle = css(INK.CYAN, 0.35);
    ctx.fillRect(120 - w, 30, w * 2, 6);
    ctx.fillStyle = css(INK.WHITE);
    ctx.fillRect(120 - w, 32, w * 2, 3);
    ctx.restore();
    return;
  }
  const s = lerpf(0.04, 1.0, outBack((phase - 0.35) / 0.65));
  ctx.save();
  ctx.globalAlpha = 0.25;
  ctx.strokeStyle = css(INK.CYAN);
  ctx.lineWidth = 1;
  ctx.strokeRect(64 - 64 * s, 32 - 64 * s, 128 * s, 128 * s);
  ctx.restore();
}

// The acts ported here: the same names, the same durations and the same base faces
// as the table of sparky-amoled/src/face/Acts.cpp.
export const ACTS = [
  { name: 'Yes', duration: 1.9, base: EX_NONE, pose: actYesPose, draw: null },
  { name: 'No', duration: 1.9, base: EX_NONE, pose: actNoPose, draw: null },
  { name: 'EyeRoll', duration: 2.2, base: EX.UNIMPRESSED, pose: actEyeRollPose, draw: null },
  { name: 'Peek', duration: 4.6, base: EX.NORMAL, pose: actPeekPose, draw: null },
  { name: 'Dash', duration: 2.2, base: EX.NORMAL, pose: actDashPose, draw: actDashDraw },
  { name: 'Exclaim', duration: 2.0, base: EX.NORMAL, pose: actExclaimPose, draw: null },
  { name: 'Thinking', duration: 3.4, base: EX.NORMAL, pose: actThinkingPose, draw: actThinkingDraw },
  { name: 'Read', duration: 4.4, base: EX.FOCUSED, pose: actReadPose, draw: actReadDraw },
  { name: 'Sneeze', duration: 3.4, base: EX.NORMAL, pose: actSneezePose, draw: actSneezeDraw },
  { name: 'Glitch', duration: 1.8, base: EX_NONE, pose: actGlitchPose, draw: null },
  { name: 'Scanner', duration: 2.4, base: EX_NONE, pose: actScannerPose, draw: actScannerDraw },
  { name: 'PowerOn', duration: 1.8, base: EX.NORMAL, pose: actPowerOnPose, draw: actPowerOnDraw },
];

export function findAct(name) {
  const key = String(name || '').toLowerCase();
  return ACTS.findIndex((act) => act.name.toLowerCase() === key);
}

// ---- the engine (FaceEngine.cpp) ---------------------------------------------------

const cloneEye = (eye) => ({ ...eye });
const cloneMouth = (mouth) => ({ ...mouth });

function clonePose(pose) {
  return {
    eye: [cloneEye(pose.eye[0]), cloneEye(pose.eye[1])],
    mouth: cloneMouth(pose.mouth),
  };
}

export class FaceEngine {
  constructor(exprs, seed = 0x51ed270b) {
    this.exprs = exprs;
    this.rng = new Rng(seed);
    this.gx = new Spring(0);
    this.gy = new Spring(0);
    this.nowMs = 0;
    this.lastMs = 0;
    this.time = 0;
    this.started = false;

    this.cur = EX.NORMAL;
    this.next = EX.NORMAL;
    this.target = EX.NORMAL;
    this.moving = false;
    this.p = 0;
    this.blend = 1;
    this.hopMs = 350;
    this.hopEase = EASE.IN_OUT;
    this.path = [];
    this.pathLen = 0;
    this.pathPos = 0;
    this.urgent = false;
    this.fromKind = ['SHAPE', 'SHAPE'];
    this.baseKind = ['SHAPE', 'SHAPE'];
    this.baseClose = [0, 0];

    this.base = clonePose(this.def(EX.NORMAL).pose);
    this.from = clonePose(this.def(EX.NORMAL).pose);
    this.ink = this.def(EX.NORMAL).ink;
    this.fromInk = this.ink;

    this.ears = { ...this.def(EX.NORMAL).ears };
    this.decor = new Array(18).fill(0);

    this.gazeTx = 0;
    this.gazeTy = 0;
    this.gazeManual = false;
    this.autoGaze = true;
    this.autoBlink = true;
    this.gazeHoldUntil = 0;
    this.gazeNextMs = 0;
    this.blinkNextMs = 0;
    this.blinkAgain = false;

    this.blinkT = [-1, -1];
    this.blinkNow = [0, 0];
    this.flinchUntil = [0, 0];

    this.curtain = 0;
    this.curtainTarget = false;

    this.act = null;
    this.pendingAct = -1;
    this.afterShow = EX_NONE;
    this.actStartMs = 0;
    this.actDur = 0;
    this.actPrevT = -1;
    this.actFrame = null;

    this.eyeX = [0, 0];
    this.eyeY = [0, 0];
    this.eye = [null, null];
    this.mouth = { w: 0, curve: 0, open: 0, y: 0, tilt: 0 };
    this.mouthX = 64;
    this.mouthY = 52;

    this.begin(seed, EX.NORMAL);
  }

  // The definition of an expression, with the pose in the shape of the firmware.
  def(index) {
    const raw = this.exprs[index];
    return {
      ...raw,
      pose: { eye: raw.eyes, mouth: raw.mouth },
      kind: raw.eyes.map((eye) => eye.kind || 'SHAPE'),
    };
  }

  begin(seed, startExpr) {
    this.rng.seed(seed);
    this.started = false;
    this.time = 0;
    this.gx = new Spring(0);
    this.gy = new Spring(0);
    this.gazeTx = 0;
    this.gazeTy = 0;
    this.gazeManual = false;
    this.blinkT = [-1, -1];
    this.blinkNow = [0, 0];
    this.blinkAgain = false;
    this.curtain = 0;
    this.curtainTarget = false;
    this.flinchUntil = [0, 0];
    this.pendingAct = -1;
    this.act = null;
    this.settle(startExpr < this.exprs.length ? startExpr : EX.NORMAL);
    const d = this.def(this.cur);
    for (let i = 0; i < 18; i++) this.decor[i] = d.decor & (1 << i) ? 1 : 0;
    this.compose();
  }

  // Stand exactly on a node, nothing in motion.
  settle(expr) {
    const d = this.def(expr);
    this.cur = this.next = this.target = expr;
    this.moving = false;
    this.p = 0;
    this.blend = 1;
    this.pathLen = 0;
    this.pathPos = 0;
    this.base = clonePose(d.pose);
    this.from = clonePose(d.pose);
    for (let e = 0; e < 2; e++) {
      this.baseKind[e] = this.fromKind[e] = d.kind[e];
      this.baseClose[e] = 0;
    }
    this.ears = { ...d.ears };
    this.ink = this.fromInk = d.ink;
  }

  snapTo(expr) {
    if (expr >= this.exprs.length) return;
    this.act = null;
    this.pendingAct = -1;
    this.settle(expr);
    const d = this.def(expr);
    for (let i = 0; i < 18; i++) this.decor[i] = d.decor & (1 << i) ? 1 : 0;
  }

  goTo(expr, urgent = false) {
    if (expr >= this.exprs.length) return;
    this.pendingAct = -1;
    this.route(expr, urgent);
  }

  route(expr, urgent) {
    const enRoute = this.moving || this.pathPos < this.pathLen;
    if (enRoute && expr === this.target && urgent === this.urgent) return;
    this.urgent = urgent;
    this.target = expr;

    if (!this.moving) {
      if (expr === this.cur) {
        this.pathLen = 0;
        this.pathPos = 0;
        return;
      }
      this.path = GRAPH.path(this.cur, expr);
      this.pathLen = this.path.length;
      this.pathPos = 0;
      this.nextHop();
      return;
    }

    // Already in the middle of a hop: leave from whichever node is closer and
    // start from the pose that is on screen right now, so nothing jumps.
    const origin = this.p >= 0.5 ? this.next : this.cur;
    this.cur = origin;
    this.path = GRAPH.path(origin, expr);
    this.pathLen = this.path.length;
    this.pathPos = 0;
    if (this.pathLen === 0) this.startHop(origin, 220, EASE.IN_OUT);
    else this.nextHop();
  }

  nextHop() {
    if (this.pathPos >= this.pathLen) return;
    const node = this.path[this.pathPos++];
    const edge = GRAPH.find(this.cur, node);
    let ms = edge ? edge[2] : 350;
    const easing = edge ? (EASE_BY_NAME[edge[3]] ?? EASE.IN_OUT) : EASE.IN_OUT;
    // Nodes in the middle of the route are only passed through.
    if (this.pathPos < this.pathLen) ms *= 0.6;
    if (this.urgent) ms *= 0.5;
    this.startHop(node, ms, easing);
  }

  startHop(node, ms, easing) {
    // The pose on screen becomes the origin of the morph.
    this.from = clonePose(this.base);
    for (let e = 0; e < 2; e++) {
      this.from.eye[e].h = lerpf(this.base.eye[e].h, 2.0, this.baseClose[e]);
      this.fromKind[e] = this.baseKind[e];
    }
    this.fromInk = this.ink;
    this.next = node;
    this.p = 0;
    this.hopMs = ms < 60 ? 60 : ms;
    this.hopEase = easing;
    this.moving = true;
  }

  // ---- shows -----------------------------------------------------------------------

  playAct(actIndex, thenExpr = EX_NONE) {
    if (actIndex < 0 || actIndex >= ACTS.length) return false;
    if (this.showing()) return false;
    const a = ACTS[actIndex];
    // An act without base face plays over the face the robot is heading to.
    const base = a.base < this.exprs.length ? a.base : this.target;
    this.pendingAct = actIndex;
    this.afterShow = thenExpr < this.exprs.length ? thenExpr : base;
    if (!this.moving && this.pathPos >= this.pathLen && this.cur === base) this.startPending();
    else this.route(base, false);
    return true;
  }

  // The route ended on the face where the show starts.
  startPending() {
    if (this.pendingAct >= 0) {
      this.act = ACTS[this.pendingAct];
      this.actDur = this.act.duration;
      this.pendingAct = -1;
      this.actStartMs = this.nowMs;
      this.actPrevT = -1;
      this.actFrame = {
        t: 0,
        tPrev: -1,
        duration: this.actDur,
        pose: null,
        kind: ['SHAPE', 'SHAPE'],
        eyeOn: [true, true],
        dx: [0, 0],
        dy: [0, 0],
        gazeX: 0,
        gazeY: 0,
        blink: [0, 0],
        halo: false,
        ink: this.ink,
        ears: { ...this.ears },
        chirp: 'NONE',
        crossed(at) {
          return this.tPrev < at && this.t >= at;
        },
      };
      this.gazeManual = false;
    }
  }

  stopShow() {
    this.pendingAct = -1;
    if (this.act) {
      this.act = null;
      this.settle(this.cur);
    }
  }

  showing() {
    return this.act !== null;
  }

  blink() {
    if (this.blinkT[0] < 0) this.blinkT[0] = 0;
    if (this.blinkT[1] < 0) this.blinkT[1] = 0;
  }

  wink(leftEye) {
    const e = leftEye ? 0 : 1;
    if (this.blinkT[e] < 0) this.blinkT[e] = 0;
  }

  lookAt(x, y, holdMs) {
    this.gazeTx = clampf(x, -1, 1);
    this.gazeTy = clampf(y, -1, 1);
    this.gazeManual = true;
    this.gazeHoldUntil = this.nowMs + holdMs;
  }

  // ---- the loop ---------------------------------------------------------------------

  update(dtMs) {
    this.nowMs += dtMs;
    if (!this.started) {
      this.started = true;
      this.lastMs = this.nowMs;
      this.blinkNextMs = this.nowMs + 1800;
      this.gazeNextMs = this.nowMs + 1200;
    }
    let dms = dtMs;
    if (dms > 100) dms = 100;
    const dt = dms * 0.001;
    this.time += dt;

    if (this.act) {
      const t = (this.nowMs - this.actStartMs) * 0.001;
      if (t < this.actDur) {
        this.actFrame.t = t;
        this.updateAct(dt);
        return;
      }
      // Act finished on its base face, carry on.
      this.act = null;
      this.settle(this.cur);
      this.blinkNextMs = this.nowMs + 1500;
      this.gazeNextMs = this.nowMs + 600;
      this.route(this.afterShow === EX_NONE ? this.cur : this.afterShow, false);
    }

    if (this.moving) {
      this.p += dms / this.hopMs;
      if (this.p >= 1.0) {
        // Reached a node.
        const len = this.pathLen;
        const pos = this.pathPos;
        const tgt = this.target;
        this.settle(this.next);
        this.pathLen = len;
        this.pathPos = pos;
        this.target = tgt;
        if (this.pathPos < this.pathLen) {
          this.nextHop();
        } else {
          this.target = this.cur;
          if (this.pendingAct >= 0) {
            this.startPending();
            if (this.act) {
              this.updateAct(dt);
              return;
            }
          }
        }
      }
    }

    this.updateBase();
    this.updateDecor(dt);
    this.updateGaze(dt);
    this.updateBlink(dt);
    this.compose();
  }

  // One frame of the running act.
  updateAct(dt) {
    const f = this.actFrame;
    const d = this.def(this.cur);
    f.tPrev = this.actPrevT;
    f.duration = this.actDur;
    f.pose = clonePose(d.pose);
    for (let e = 0; e < 2; e++) {
      f.kind[e] = d.kind[e];
      f.eyeOn[e] = true;
      f.dx[e] = 0;
      f.dy[e] = 0;
      f.blink[e] = 0;
    }
    f.gazeX = 0;
    f.gazeY = 0;
    f.halo = false;
    f.ears = { ...d.ears };
    f.chirp = 'NONE';
    f.ink = d.ink;

    this.act.pose(f);
    this.actPrevT = f.t;

    this.base = f.pose;
    for (let e = 0; e < 2; e++) {
      this.baseKind[e] = f.kind[e];
      this.baseClose[e] = 0;
    }
    this.ears = f.ears;
    this.ink = f.ink;

    this.gx.update(clampf(f.gazeX, -1, 1), 38, dt);
    this.gy.update(clampf(f.gazeY, -1, 1), 38, dt);

    this.updateCurtain(dt);
    for (let e = 0; e < 2; e++) {
      this.blinkT[e] = -1;
      this.blinkNow[e] = clamp01(f.blink[e]);
      if (this.curtain > this.blinkNow[e]) this.blinkNow[e] = this.curtain;
    }
    this.updateDecor(dt);
    this.compose();
  }

  updateBase() {
    if (!this.moving) return; // settle() left the exact pose of the node
    const to = this.def(this.next);
    const t = ease(this.hopEase, this.p); // may overshoot a little (squash & stretch)
    this.blend = clamp01(t);
    this.ink = mixRgb(this.fromInk, to.ink, this.blend);

    for (let e = 0; e < 2; e++) {
      if (this.fromKind[e] === to.kind[e]) {
        this.base.eye[e] = lerpEye(this.from.eye[e], to.pose.eye[e], t);
        this.baseKind[e] = to.kind[e];
        this.baseClose[e] = 0;
        continue;
      }
      // Different kinds of eye cannot be morphed: squash the old one to a
      // line, swap, and open the new one.
      const place = lerpEye(this.from.eye[e], to.pose.eye[e], ease(EASE.IN_OUT, this.p));
      if (this.p < 0.5) {
        this.base.eye[e] = cloneEye(this.from.eye[e]);
        this.baseKind[e] = this.fromKind[e];
        this.baseClose[e] = ease(EASE.IN_OUT, this.p * 2);
      } else {
        this.base.eye[e] = cloneEye(to.pose.eye[e]);
        this.baseKind[e] = to.kind[e];
        this.baseClose[e] = 1 - ease(EASE.OUT, (this.p - 0.5) * 2);
      }
      this.base.eye[e].x = place.x;
      this.base.eye[e].y = place.y;
      this.base.eye[e].w = place.w;
    }
    this.base.mouth = lerpMouth(this.from.mouth, to.pose.mouth, this.blend);

    const a = this.def(this.cur).ears;
    const b = to.ears;
    this.ears.left = lerpf(a.left, b.left, this.blend);
    this.ears.right = lerpf(a.right, b.right, this.blend);
    if (this.blend < 0.5) {
      this.ears.gesture = a.gesture;
      this.ears.hz = a.hz;
      this.ears.amp = a.amp * (1 - this.blend * 2);
    } else {
      this.ears.gesture = b.gesture;
      this.ears.hz = b.hz;
      this.ears.amp = b.amp * (this.blend - 0.5) * 2;
    }
  }

  updateDecor(dt) {
    const flags = this.def(this.moving && this.p >= 0.4 ? this.next : this.cur).decor;
    const step = dt / 0.22;
    for (let i = 0; i < 18; i++) {
      const goal = flags & (1 << i) ? 1 : 0;
      if (this.decor[i] < goal) this.decor[i] = Math.min(goal, this.decor[i] + step);
      else if (this.decor[i] > goal) this.decor[i] = Math.max(goal, this.decor[i] - step);
    }
  }

  updateGaze(dt) {
    let range = this.def(this.cur).gazeRange;
    if (this.moving) range = lerpf(range, this.def(this.next).gazeRange, this.blend);

    if (this.gazeManual) {
      if (this.nowMs - this.gazeHoldUntil >= 0) {
        this.gazeManual = false;
        this.gazeNextMs = this.nowMs;
      }
    } else if (this.autoGaze) {
      if (this.nowMs - this.gazeNextMs >= 0) {
        const ox = this.gazeTx;
        const oy = this.gazeTy;
        if (this.rng.chance(0.35)) {
          this.gazeTx = 0;
          this.gazeTy = 0;
        } else {
          this.gazeTx = this.rng.range(-0.95, 0.95);
          this.gazeTy = this.rng.range(-0.75, 0.75);
        }
        this.gazeNextMs = this.nowMs + this.rng.rangeInt(900, 4200);
        const dx = this.gazeTx - ox;
        const dy = this.gazeTy - oy;
        // People blink when they move the eyes far.
        if (this.autoBlink && range > 0.3 && dx * dx + dy * dy > 0.8 && this.rng.chance(0.6)) this.blink();
      }
    } else {
      this.gazeTx = 0;
      this.gazeTy = 0;
    }

    const k = this.gazeManual ? 1.0 : range;
    this.gx.update(this.gazeTx * k, 24, dt);
    this.gy.update(this.gazeTy * k, 24, dt);
  }

  updateCurtain(dt) {
    const step = dt / 0.12;
    if (this.curtainTarget) this.curtain = Math.min(1, this.curtain + step);
    else this.curtain = Math.max(0, this.curtain - step);
  }

  updateBlink(dt) {
    const close = 0.075;
    const hold = 0.035;
    const open = 0.130;
    const total = close + hold + open;
    let idle = true;
    let finished = false;
    for (let e = 0; e < 2; e++) {
      let b = 0;
      if (this.blinkT[e] >= 0) {
        idle = false;
        this.blinkT[e] += dt;
        const t = this.blinkT[e];
        if (t < close) b = ease(EASE.IN_OUT, t / close);
        else if (t < close + hold) b = 1;
        else if (t < total) b = 1 - ease(EASE.OUT, (t - close - hold) / open);
        else {
          this.blinkT[e] = -1;
          finished = true;
        }
      }
      this.blinkNow[e] = b;
    }

    if (finished && this.blinkAgain) {
      this.blinkAgain = false;
      this.blink();
    }

    let rate = this.def(this.cur).blinkRate;
    if (this.moving) rate = lerpf(rate, this.def(this.next).blinkRate, this.blend);
    if (this.autoBlink && rate > 0.05 && idle && this.nowMs - this.blinkNextMs >= 0) {
      this.blink();
      this.blinkAgain = this.rng.chance(0.15);
      this.blinkNextMs = this.nowMs + Math.floor(this.rng.range(2200, 6000) / rate);
    }

    this.updateCurtain(dt);
    for (let e = 0; e < 2; e++) {
      if (this.flinchUntil[e] - this.nowMs > 0) this.blinkNow[e] = Math.max(this.blinkNow[e], 0.93);
      if (this.curtain > this.blinkNow[e]) this.blinkNow[e] = this.curtain;
    }
  }

  // The life motion of the expression (FaceEngine::wobble).
  wobble(w) {
    const l = { dx: 0, dy: 0, sw: 1, sh: 1, lid: 0 };
    const kind = w[0];
    const amp = w[1];
    const hz = w[2];
    const ph = this.time * hz;
    switch (kind) {
      case 'BREATHE': {
        const s = Math.sin(TAU * ph);
        l.sh = 1 + amp * s;
        l.dy = -amp * s * 8;
        break;
      }
      case 'BOUNCE': {
        const s = Math.abs(Math.sin(Math.PI * ph));
        l.dy = -amp * s;
        l.sh = 0.96 + 0.08 * s;
        l.sw = 1.03 - 0.05 * s;
        break;
      }
      case 'SHAKE':
        l.dx = amp * Math.sin(TAU * ph);
        break;
      case 'TREMBLE':
        l.dx = amp * Math.sin(TAU * ph) * 0.8;
        l.dy = amp * Math.sin(TAU * ph * 1.37 + 1.3) * 0.6;
        break;
      case 'SWAY':
        l.dx = amp * Math.sin(TAU * ph);
        break;
      case 'PULSE': {
        const s = Math.sin(TAU * ph);
        const beat = s > 0 ? s * s : 0;
        l.sw = l.sh = 1 + amp * beat;
        break;
      }
      case 'NOD': {
        const f = fractf(ph);
        const sink = f < 0.78 ? smoothstepf(0, 0.78, f) : 1 - smoothstepf(0.78, 0.86, f);
        l.dy = amp * sink;
        l.lid = 0.2 * sink;
        break;
      }
      default:
        break;
    }
    return l;
  }

  // Stack the life layers on the base pose and leave the frame ready to draw.
  compose() {
    let l = { dx: 0, dy: 0, sw: 1, sh: 1, lid: 0 };
    if (!this.act) {
      // (an act moves the face by itself)
      l = this.wobble(this.def(this.cur).wobble);
      if (this.moving) {
        const b = this.wobble(this.def(this.next).wobble);
        l.dx = lerpf(l.dx, b.dx, this.blend);
        l.dy = lerpf(l.dy, b.dy, this.blend);
        l.sw = lerpf(l.sw, b.sw, this.blend);
        l.sh = lerpf(l.sh, b.sh, this.blend);
        l.lid = lerpf(l.lid, b.lid, this.blend);
      }
    }

    const gx = this.gx.pos;
    const gy = this.gy.pos;
    for (let e = 0; e < 2; e++) {
      const p = cloneEye(this.base.eye[e]);
      const side = e === 0 ? -1 : 1;
      const close = this.baseClose[e] > this.blinkNow[e] ? this.baseClose[e] : this.blinkNow[e];

      // The eye on the side we look at is seen smaller (fake perspective).
      const par = 1 - 0.13 * gx * side;
      const h0 = p.h * l.sh * par * (1 - 0.16 * Math.abs(gy));
      p.w = p.w * l.sw * (1 + 0.10 * close);
      p.h = lerpf(h0, 2.0, close);
      p.lidT = p.lidT + l.lid;

      // The pupil rests where the face says (measured towards the nose) and
      // moves with the gaze; the renderer wants it in screen terms.
      p.px = clampf(-side * p.px + gx * 0.9, -1, 1);
      p.py = clampf(p.py - gy * 0.9, -1, 1);
      p.pupil = p.pupil * (1 - close);

      const ax = e === 0 ? 40 - p.x : 88 + p.x;
      this.eyeX[e] = ax + gx * 12 + l.dx;
      // Lids meet below the middle of the eye.
      this.eyeY[e] = 32 + p.y - gy * 7 + l.dy + close * h0 * 0.10;
      if (this.act) {
        this.eyeX[e] += this.actFrame.dx[e];
        this.eyeY[e] += this.actFrame.dy[e];
      }
      this.eye[e] = p;
    }

    this.mouth = { ...this.base.mouth };
    this.mouth.w *= 1 - this.curtain;
    this.mouthX = 64 + gx * 12 * 0.5 + l.dx * 0.7;
    this.mouthY = 32 + this.mouth.y - gy * 7 * 0.4 + l.dy * 0.5;
    if (this.act) {
      this.mouthX += (this.actFrame.dx[0] + this.actFrame.dx[1]) * 0.35;
      this.mouthY += (this.actFrame.dy[0] + this.actFrame.dy[1]) * 0.35;
    }
  }

  // The frame that is on the glass right now (FaceEngine::snapshot).
  snapshot() {
    const eyes = [];
    for (let e = 0; e < 2; e++) {
      eyes.push({
        ...this.eye[e],
        x: this.eyeX[e],
        y: this.eyeY[e],
        kind: this.baseKind[e],
        blink: this.blinkNow[e],
      });
    }
    return {
      eyes,
      mouth: { ...this.mouth },
      mouthX: this.mouthX,
      mouthY: this.mouthY,
      ink: this.ink,
      gazeX: this.gx.pos,
      gazeY: this.gy.pos,
      decor: this.decor.slice(),
      time: this.time,
      current: this.cur,
      next: this.next,
      moving: this.moving,
      blend: this.blend,
      actActive: this.showing(),
      actName: this.act ? this.act.name : '',
    };
  }

  // The frame of the face, for the acts that draw something (FaceFrame).
  faceFrame() {
    const snap = this.snapshot();
    return {
      cx: snap.eyes.map((eye) => eye.x),
      cy: snap.eyes.map((eye) => eye.y),
      w: snap.eyes.map((eye) => eye.w),
      h: snap.eyes.map((eye) => eye.h),
      gazeX: snap.gazeX,
      gazeY: snap.gazeY,
      mouthX: snap.mouthX,
      mouthY: snap.mouthY,
      mouthW: snap.mouth.w,
      time: snap.time,
      ink: snap.ink,
    };
  }
}

export { EX, EX_NAMES, EASE, ease, clampf, clamp01, lerpf, mixRgb, css, lighten, darken, INK };

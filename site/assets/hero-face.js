// Sparky-ESP32 — the real face of the robot on the homepage.
//
// The renderer is the same port the web UI of the robot uses
// (site/assets/face/face.js, a copy of sparky-amoled/src/web/assets/face/face.js),
// the catalogue of the expressions is the same file the device serves on
// GET /api/face/exprs (site/assets/face/exprs.js) and the engine is a port of
// sparky-amoled/src/face/FaceEngine.cpp: the same graph of the expressions, the
// same timings, the same blinks, the same gaze, the same life motion and a set of
// the acts of sparky-amoled/src/face/ActsMotion.cpp.
//
// So the eyes and the shapes on the homepage are the eyes and the shapes of the
// robot, and they move the way they move on the glass of the ESP32.

import { drawFrame, faceTransform, INK } from './face/face.js';
import { FaceEngine, findAct, ACTS } from './face/engine.js';
import { EXPRS } from './face/exprs.js';

const LOGICAL_WIDTH = 368;
const LOGICAL_HEIGHT = 448;
const AMBIENT_INK = '#35e0ff';

// The show of the homepage: the expressions and the acts of the firmware, one after
// the other. Every step goes through the graph of the expressions, so the face
// arrives the way it arrives on the robot.
const SHOW = [
  { expr: 'Curious', hold: 4.2 },
  { act: 'Thinking' },
  { expr: 'Happy', hold: 3.6 },
  { act: 'Yes' },
  { expr: 'Excited', hold: 3.2 },
  { act: 'EyeRoll' },
  { expr: 'Normal', hold: 3.8 },
  { act: 'No' },
  { expr: 'Listening', hold: 3.4 },
  { act: 'Peek' },
  { expr: 'Love', hold: 3.4 },
  { act: 'Exclaim' },
  { expr: 'Sleepy', hold: 4.0 },
  { act: 'Sneeze' },
  { expr: 'Normal', hold: 3.6 },
  { act: 'Scanner' },
  { expr: 'Wink', hold: 3.0 },
  { act: 'Dash' },
  { expr: 'Normal', hold: 4.4 },
];

const indexOfExpression = (name) =>
  EXPRS.findIndex((expr) => expr.name.toLowerCase() === String(name).toLowerCase());

export class HeroFace {
  constructor(canvas, options = {}) {
    this.canvas = canvas;
    this.context = canvas.getContext('2d');
    this.scale = options.scale ?? 0.9;
    this.ink = options.ink ?? AMBIENT_INK;
    this.seed = options.seed ?? 0x51ed270b;

    this.engine = new FaceEngine(EXPRS, this.seed);
    this.running = false;
    this.lastFrame = performance.now();
    this.clock = 0;
    this.beatIndex = 0;
    this.beatUntil = 2.5;

    this.reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)');
    this.handleVisibility = () => {
      if (document.hidden) this.stop();
      else if (!this.reducedMotion.matches) this.start();
    };
    this.handleResize = () => {
      this.resize();
      if (this.running) this._render();
    };
    this.handleMotionPreference = () => {
      if (this.reducedMotion.matches) {
        this.stop();
        this._renderStatic();
      } else {
        this.start();
      }
    };
    this.handleIntersection = (entries) => {
      const visible = entries.some((entry) => entry.isIntersecting);
      if (!visible && this.running) this.stop();
      else if (visible && !this.running && !this.reducedMotion.matches) this.start();
    };
  }

  resize() {
    const density = Math.max(1, window.devicePixelRatio || 1);
    const cssWidth = Math.round(LOGICAL_WIDTH * this.scale);
    const cssHeight = Math.round(LOGICAL_HEIGHT * this.scale);

    this.canvas.width = Math.round(cssWidth * density);
    this.canvas.height = Math.round(cssHeight * density);
    this.canvas.style.aspectRatio = `${LOGICAL_WIDTH} / ${LOGICAL_HEIGHT}`;
    this.density = density;
  }

  start() {
    // Without motion the face is still the face of the robot, but it does not move.
    if (this.reducedMotion.matches) {
      this._renderStatic();
      return;
    }
    if (this.running) return;
    this.running = true;
    this.lastFrame = performance.now();
    this.resize();

    document.addEventListener('visibilitychange', this.handleVisibility);
    window.addEventListener('resize', this.handleResize, { passive: true });
    this.reducedMotion.addEventListener('change', this.handleMotionPreference);

    if ('IntersectionObserver' in window) {
      if (!this.observer) {
        this.observer = new IntersectionObserver(this.handleIntersection, { threshold: 0.05 });
      }
      this.observer.observe(this.canvas);
    }

    this._loop();
  }

  stop() {
    this.running = false;
    document.removeEventListener('visibilitychange', this.handleVisibility);
    window.removeEventListener('resize', this.handleResize);
    this.reducedMotion.removeEventListener('change', this.handleMotionPreference);
    if (this.observer) this.observer.disconnect();
  }

  _loop() {
    if (!this.running || document.hidden) return;

    const now = performance.now();
    const delta = Math.min(0.05, (now - this.lastFrame) / 1000);
    this.lastFrame = now;
    this.clock += delta;

    this.engine.update(Math.round(delta * 1000));
    this._schedule(delta);

    this._render();
    requestAnimationFrame(() => this._loop());
  }

  // The show: the next step starts when the face is at rest.
  _schedule(delta) {
    const engine = this.engine;
    const busy = engine.moving || engine.showing() || engine.pathPos < engine.pathLen;
    if (busy) return;
    if (this.clock < this.beatUntil) return;

    const step = SHOW[this.beatIndex % SHOW.length];
    this.beatIndex += 1;

    if (step.expr) {
      const index = indexOfExpression(step.expr);
      if (index >= 0) engine.goTo(index);
      this.beatUntil = this.clock + (step.hold || 3.5);
    } else if (step.act) {
      const index = findAct(step.act);
      if (index >= 0) engine.playAct(index);
      const duration = index >= 0 ? ACTS[index].duration : 3;
      this.beatUntil = this.clock + duration + 1.4;
    }
  }

  _renderStatic() {
    // Without motion the face is still the face of the robot: the engine is settled
    // on the first expression and the frame is drawn once.
    if (!this.density) this.resize();
    this._render();
  }

  _render() {
    const context = this.context;
    const scale = this.density * this.scale;

    context.setTransform(1, 0, 0, 1, 0, 0);
    context.clearRect(0, 0, this.canvas.width, this.canvas.height);

    context.setTransform(scale, 0, 0, scale, 0, 0);
    context.fillStyle = '#000';
    context.fillRect(0, 0, LOGICAL_WIDTH, LOGICAL_HEIGHT);
    this._drawScreenGrid(context);
    this._drawAmbientGlow(context);

    const snapshot = this.engine.snapshot();
    const frame = this.engine.faceFrame();

    this._drawActLayer(context, 'BACK', frame, scale);
    drawFrame(context, snapshot, { scale });
    this._drawActLayer(context, 'FRONT', frame, scale);
    this._drawActLayer(context, 'POST', frame, scale);

    const name = snapshot.actActive ? snapshot.actName : EXPRS[snapshot.current].name;
    this.canvas.dataset.expression = name;
    this.canvas.dataset.act = snapshot.actActive ? snapshot.actName : '';
    if (this.canvas.hasAttribute('aria-label')) {
      this.canvas.setAttribute('aria-label', `Animated Sparky robot face: ${name}`);
    }
  }

  _drawActLayer(context, layer, frame, scale) {
    const engine = this.engine;
    if (!engine.act || !engine.act.draw || !engine.actFrame) return;
    context.save();
    faceTransform(context, scale);
    engine.act.draw(context, engine.actFrame, frame, layer);
    context.restore();
  }

  _drawScreenGrid(context) {
    context.save();
    context.strokeStyle = 'rgba(53,224,255,0.025)';
    context.lineWidth = 1;
    for (let x = 0; x <= LOGICAL_WIDTH; x += 46) {
      context.beginPath();
      context.moveTo(x, 0);
      context.lineTo(x, LOGICAL_HEIGHT);
      context.stroke();
    }
    for (let y = 0; y <= LOGICAL_HEIGHT; y += 56) {
      context.beginPath();
      context.moveTo(0, y);
      context.lineTo(LOGICAL_WIDTH, y);
      context.stroke();
    }
    context.restore();
  }

  _drawAmbientGlow(context) {
    const glow = context.createRadialGradient(184, 190, 10, 184, 190, 178);
    glow.addColorStop(0, 'rgba(53,224,255,0.09)');
    glow.addColorStop(0.55, 'rgba(53,224,255,0.025)');
    glow.addColorStop(1, 'rgba(0,0,0,0)');
    context.fillStyle = glow;
    context.fillRect(0, 0, LOGICAL_WIDTH, LOGICAL_HEIGHT);
  }
}

export { INK };

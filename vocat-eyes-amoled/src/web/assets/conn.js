// Centralizes device connectivity and periodic polling.
//
// Connection:
//   connect()     -> HTTP GET /api/info succeeds (the browser is reachable from the robot).
//   disconnect()  -> forgets everything, clears state, stops all polls.
//
// Polling groups are started/stopped independently. Each group has a clear name so it
// shows up in devtools / console when something goes wrong.
//
//   const g = new PollGroup();
//   g.start(idleMs, idleFn, onceMs, onceFn);   // runs once immediately, then every `onceMs`
//   g.stop();                                  // stops everything
//
// There is also a convenience: a single "info pill" that refreshes the top bar without
// anything else running. It lives here because both the top bar and the Brain tab use it.
//
//   const infoPoll = new PollGroup('hdr');
//
// All state lives on App.conn so the rest of the page reads it as a single source of truth.
//
export class PollGroup {
  constructor(name) {
    this.name = name || 'unknown';
    this._onceT = null;
    this._idleT = null;
    this._running = false;
  }

  get running() { return this._running; }

  start(idleMs, idleFn, onceMs, onceFn) {
    if (this._running) this.stop();
    this._idleMs = idleMs;
    this._idleFn = idleFn;
    this._onceMs = onceMs;
    this._onceFn = onceFn;
    this._running = true;
    // Both loops run now, each on its own timer: the fast "idle" loop (idleFn, e.g.
    // the live face) and the slower "once" loop (onceFn, e.g. the graph). Starting
    // only one of them was the bug that left the live view frozen.
    this._runIdle();
    this._runOnce();
  }

  _runOnce() {
    if (!this._running) return;
    if (this._onceFn) {
      try { Promise.resolve(this._onceFn()).catch((e) => console.warn(`[${this.name}] once:`, e)); } catch (e) {}
    }
    clearTimeout(this._onceT);
    if (this._onceMs > 0) this._onceT = setTimeout(() => this._runOnce(), this._onceMs);
  }

  startIdle(idleMs, idleFn) {
    if (!this._running) this.start(idleMs, idleFn, 0, null);
    else {
      this._idleMs = idleMs;
      this._idleFn = idleFn;
      clearTimeout(this._idleT);
      this._idleT = setTimeout(() => this._runIdle(), this._idleMs);
    }
  }

  _runIdle() {
    if (!this._running) return;
    if (this._idleFn) {
      try { Promise.resolve(this._idleFn()).catch((e) => console.warn(`[${this.name}] idle:`, e)); } catch (e) {}
    }
    if (this._idleMs > 0) this._idleT = setTimeout(() => this._runIdle(), this._idleMs);
  }

  stop() {
    this._running = false;
    clearTimeout(this._onceT);
    clearTimeout(this._idleT);
    this._onceT = this._idleT = null;
    this._onceFn = this._idleFn = null;
  }
}

// ---- the global conn manager -------------------------------------------------------

export const AppConn = {
  connected: false,
  info: null,
  player: null,
  groups: {},           // name -> PollGroup
  hdr: null,            // dedicated header poller

  async connect() {
    try {
      const d = await window.App.get('/api/info');
      this.connected = true;
      this.info = d;
      App.state.linked = true;
      App.buildRail();
      // No periodic timers — each tab starts its own polls when needed.
      window.App.refreshHdrOne();
      window.App.refreshPlayerOne();
      return true;
    } catch (e) {
      this.connected = false;
      App.state.linked = false;
      return false;
    }
  },

  disconnect() {
    this.connected = false;
    this.info = null;
    this.player = null;
    App.state.linked = false;
    App.state.tab = null;
    // stop all known poll groups
    for (const k of Object.keys(this.groups)) {
      try { this.groups[k].stop(); } catch (e) {}
    }
    this.groups = {};
    // stop the top-bar ones too
    window.App.stopTimers();
    window.App.setLinked(false);
  },

  register(name, group) { this.groups[name] = group; },
  unregister(name) { if (this.groups[name]) { try { this.groups[name].stop(); } catch(e){} delete this.groups[name]; } },

  // One-shot fetch of the header; the caller decides when to call.
  async fetchHdr() {
    try {
      const d = await window.App.get('/api/info');
      this.info = d;
      return d;
    } catch (e) {
      this.info = null;
      return null;
    }
  },

  async fetchPlayer() {
    try {
      const d = await window.App.get('/api/music/status');
      this.player = d;
      return d;
    } catch (e) {
      this.player = null;
      return null;
    }
  },
};

// Make AppConn reachable from any module as a global singleton.
window.AppConn = AppConn;
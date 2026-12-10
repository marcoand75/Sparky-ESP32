// The Brain: the face of the robot, and everything that makes it.
//
// The face is not a drawing that resembles the robot: it is the frame the robot is
// drawing on its glass right now (/api/face/live), rendered by a faithful port of the
// firmware (face/face.js). The eyes, the mouth and the decorations are the same
// numbers; what the browser does not have is the 30 fps of the glass, so the live
// frame is asked when the user explicitly enables it (the user decides when to poll,
// not the page). The ambient motion (the floating hearts, the tears) is carried on
// with the device's own clock between one fetch and the next.
//
// Default state: NO continuous polling. The live view only starts when the user
// clicks the toggle, and stops when they click it again. The gallery and the graph
// load once and stay static (no requests).

import App, { icon, esc, inkCss } from '../app.js';
import { PollGroup, AppConn } from '../conn.js';
import { FaceSim, drawFrame } from '../face/face.js';

const TILE_W = 104;

export default App.register({
  id: 'brain',
  label: 'Brain',
  icon: 'brain',
  group: 'Robot',
  hint: 'Il viso del robot: espressioni, emozioni, atti e rete',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('brain')}</span><h2>Il viso</h2>
          <span class="h-actions">
            <button class="sm" id="brLiveBtn" title="Avvia / ferma il rendering dal vivo (viso + accessori vettoriali)">▶ vivo</button>
            <button class="sm" id="brGlassBtn" title="Mostra il vetro vero: il fotogramma reale con gli accessori degli atti (tazza, glifi, ...)">▣ vetro</button>
          </span>
        </div>
        <div class="panel-b">
          <div class="face-wrap">
            <div class="face-card" style="width:230px">
              <canvas id="brFace" width="368" height="448"></canvas>
            </div>
            <div style="flex:1 1 220px;min-width:200px">
              <div class="rows">
                <div class="row"><span class="r-label">Espressione</span><span class="r-value" id="brExpr" style="color:var(--accent)">—</span></div>
                <div class="row"><span class="r-label">Attività</span><span class="r-value" id="brActivity">—</span></div>
                <div class="row"><span class="r-label">Motivo</span><span class="r-value small" id="brReason">—</span></div>
                <div class="row"><span class="r-label">Atto in scena</span><span class="r-value" id="brAct">—</span></div>
                <div class="row"><span class="r-label">Stato</span><span class="r-value small" id="brFlags">—</span></div>
              </div>
              <p class="small muted" style="margin-top:10px"><b>vivo</b> = il viso vettoriale (occhi, bocca, decorazioni e accessori degli atti). <b>vetro</b> = il fotogramma reale del display.</p>
            </div>
          </div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('play')}</span><h2>Atti</h2></div>
        <div class="panel-b">
          <div class="chips" id="brActs"></div>
          <p class="small muted" style="margin-top:10px">Un atto è una sequenza di espressioni e movimenti: clicca e il robot lo esegue subito (interrompendo quello che stava facendo).</p>
        </div>
      </section>

      <section class="panel span-2">
        <div class="panel-h"><span class="h-icon">${icon('stats')}</span><h2>Le espressioni</h2>
          <span class="h-actions"><span class="small muted" id="brCount"></span></span>
        </div>
        <div class="panel-b">
          <div class="gallery" id="brGallery"></div>
          <p class="small muted" style="margin-top:10px">Clicca una faccia: la chiedi al robot. Ogni miniatura è disegnata con gli stessi numeri dell'espressione (occhi, palpebre, pupilla, bocca, colore, decorazioni).</p>
        </div>
      </section>

      <section class="panel span-2">
        <div class="panel-h"><span class="h-icon">${icon('api')}</span><h2>La rete delle espressioni</h2></div>
        <div class="panel-b">
          <div style="position:relative;height:420px"><canvas id="brGraph"></canvas></div>
          <p class="small muted" style="margin-top:8px">Le sfere sono le espressioni, le linee i passaggi naturali: quella accesa è l'espressione del robot adesso. Clicca una sfera per chiederla.</p>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const face = $id('brFace');
    const gcanvas = $id('brGraph');
    const gallery = $id('brGallery');

    let exprs = null;       // the catalogue from the device
    let live = null;        // the last frame of the glass
    let liveAt = 0;         // when it arrived
    let state = null;       // /api/face/state
    let graph = null;       // the edges
    let nodes = [];         // the layout of the graph
    let raf = 0;
    let lastGraph = 0;

    // The gallery thumbnails are not static images: each one is a FaceSim advanced in
    // the browser (like the live face), so the tiles blink, breathe and float. A single
    // rAF loop redraws them at ~15 fps, at half speed, only while the tab is open and
    // only the tiles actually visible in the (scrollable) gallery.
    const tileSims = [];        // { sim, ctx, canvas }
    const visibleTiles = new Set();
    let galleryRaf = 0;
    let galleryLast = 0;
    let galleryIO = null;
    const GALLERY_DT = 1 / 15;  // seconds between redraws

    // ---- the live face ----
    const faceCtx = face.getContext('2d');

    // Draws one frame from the latest live snapshot. `now` is the rAF timestamp when
    // the live loop is running (so the ambient motion advances), or 0/omitted for a
    // single static redraw (e.g. the one-shot on mount, before the user enables live).
    const renderFace = (now) => {
      if (!live) return;
      const dt = now ? (now - liveAt) / 1000 : 0;
      const t = (live.time || 0) + dt;
      const tAct = (live.actTime || 0) + dt;
      faceCtx.setTransform(1, 0, 0, 1, 0, 0);
      faceCtx.clearRect(0, 0, face.width, face.height);
      faceCtx.fillStyle = '#000';
      faceCtx.fillRect(0, 0, face.width, face.height);
      drawFrame(faceCtx, Object.assign({}, live, { time: t, actTime: tAct }), { scale: face.width / 368 });
    };

    // The live loop: redraw the face every animation frame while live is on.
    const drawLive = (now) => {
      App._brRaf = requestAnimationFrame(drawLive);
      renderFace(now);
    };

    const pollLive = async () => {
      try {
        const d = await App.get('/api/face/live');
        if (d && d.ok) {
          live = d;
          liveAt = performance.now();
          paintLiveRows();
        }
      } catch (e) { /* the robot is not there: the face stays as it was */ }
    };

    let lastLiveExpr = '';
    const paintLiveRows = () => {
      if (!live) return;
      if (live.expr !== lastLiveExpr) {
        lastLiveExpr = live.expr;
        $id('brExpr').textContent = live.expr || '—';
        markActive(live.expr);
      }
      const act = (live.act && live.act !== '-') ? live.act : null;
      $id('brAct').textContent = act || '—';
      markAct(act);
      if (graph && nowGraphReady()) drawGraph();
    };

    // ---- the real glass (framebuffer) ----
    // The vector face above is the composition of eyes, mouth and decorations, but the
    // acts draw their own props (the cup of Drink, the glyphs of Matrix, headphones, ...)
    // straight on the glass. Those are not in /api/face/live, so "vetro" polls the actual
    // framebuffer (/api/screen.vlq, a small BMP) and shows exactly what the robot shows.
    const tmpGlass = document.createElement('canvas');
    let glassRunning = false;
    let glassTimer = 0;
    let glassBusy = false;
    let glassTick = 0;

    const glassFrame = () =>
      fetch('/api/screen.vlq?step=3&t=' + Date.now(), { cache: 'no-store' })
        .then((r) => { if (!r.ok) throw new Error('http ' + r.status); return r.arrayBuffer(); })
        .then((buf) => {
          const b = new Uint8Array(buf);
          const dv = new DataView(buf);
          const off = dv.getUint32(10, true);
          const w = dv.getInt32(18, true);
          const h = dv.getInt32(22, true);
          const pitch = (w * 3 + 3) & ~3;
          tmpGlass.width = w;
          tmpGlass.height = h;
          const tctx = tmpGlass.getContext('2d');
          const img = tctx.createImageData(w, h);
          const d = img.data;
          for (let y = 0; y < h; y++) {
            const s0 = off + (h - 1 - y) * pitch;
            for (let x = 0; x < w; x++) {
              const s = s0 + x * 3;
              const o = (y * w + x) * 4;
              d[o] = b[s + 2]; d[o + 1] = b[s + 1]; d[o + 2] = b[s]; d[o + 3] = 255;
            }
          }
          tctx.putImageData(img, 0, 0);
          faceCtx.setTransform(1, 0, 0, 1, 0, 0);
          faceCtx.imageSmoothingEnabled = false;
          faceCtx.clearRect(0, 0, face.width, face.height);
          faceCtx.fillStyle = '#000';
          faceCtx.fillRect(0, 0, face.width, face.height);
          faceCtx.drawImage(tmpGlass, 0, 0, face.width, face.height);
        });

    const glassLoop = () => {
      if (!glassRunning || glassBusy) return;
      glassBusy = true;
      glassFrame()
        .then(() => { if (++glassTick % 4 === 0) return pollLive(); })  // info rows ~1.5 s
        .catch(() => { /* the robot is not there */ })
        .then(() => {
          glassBusy = false;
          if (glassRunning) glassTimer = setTimeout(glassLoop, 150);
        });
    };

    // ---- the state (activity, reason, flags) ----
    const pollState = async () => {
      try {
        const s = await App.get('/api/face/state');
        state = s;
        $id('brActivity').textContent = s.activity || '—';
        $id('brReason').textContent = s.reason || '';
        const flags = [];
        if (s.night) flags.push('notte');
        if (s.voiceBusy) flags.push('sta parlando');
        if (!s.autonomous) flags.push('manuale');
        $id('brFlags').textContent = flags.length ? flags.join(', ') : 'normale';
      } catch (e) { /* nothing */ }
    };

    // ---- the catalogue and the gallery ----
    const paintTile = (t) => {
      const c = t.canvas;
      t.ctx.fillStyle = '#000';
      t.ctx.fillRect(0, 0, c.width, c.height);
      drawFrame(t.ctx, t.sim.frame(), { scale: c.width / 368 });
    };

    // One loop for every thumbnail: advances each FaceSim at half speed (so the motion
    // is graceful and the whole expression is visible) and redraws at ~15 fps. Tiles
    // scrolled out of the gallery are skipped (IntersectionObserver below).
    const galleryLoop = (now) => {
      galleryRaf = requestAnimationFrame(galleryLoop);
      if (now - galleryLast < GALLERY_DT * 1000) return;
      const dt = Math.min(0.12, (now - galleryLast) / 1000 || GALLERY_DT);
      galleryLast = now;
      for (const t of tileSims) {
        if (galleryIO && !visibleTiles.has(t)) continue;
        t.sim.update(dt * 0.5);
        paintTile(t);
      }
    };

    const startGalleryAnim = () => {
      if (galleryRaf || !tileSims.length) return;
      if (window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches) return;
      // assume all visible until the observer says otherwise (avoids a blank first frame)
      if ('IntersectionObserver' in window) {
        galleryIO = new IntersectionObserver((entries) => {
          for (const e of entries) {
            const t = e.target.__tile;
            if (!t) continue;
            if (e.isIntersecting) visibleTiles.add(t); else visibleTiles.delete(t);
          }
        }, { root: gallery, rootMargin: '60px' });
        for (const t of tileSims) { visibleTiles.add(t); galleryIO.observe(t.canvas); }
      } else {
        for (const t of tileSims) visibleTiles.add(t);
      }
      galleryLast = performance.now();
      galleryRaf = requestAnimationFrame(galleryLoop);
    };

    const stopGalleryAnim = () => {
      if (galleryRaf) cancelAnimationFrame(galleryRaf);
      galleryRaf = 0;
      if (galleryIO) { galleryIO.disconnect(); galleryIO = null; }
      visibleTiles.clear();
    };

    const buildGallery = () => {
      gallery.innerHTML = '';
      tileSims.length = 0;
      visibleTiles.clear();
      exprs.forEach((d, idx) => {
        const tile = document.createElement('div');
        tile.className = 'tile';
        tile.dataset.name = d.name;
        const w = TILE_W;
        const h = Math.round((w * 448) / 368);
        const dpr = Math.min(2, window.devicePixelRatio || 1);
        const c = document.createElement('canvas');
        c.width = Math.round(w * dpr);
        c.height = Math.round(h * dpr);
        c.style.width = w + 'px';
        c.style.height = h + 'px';
        tile.appendChild(c);
        const label = document.createElement('span');
        label.textContent = d.name;
        tile.appendChild(label);
        tile.addEventListener('click', () => ask(d.name));
        gallery.appendChild(tile);

        // the thumbnail: the expression as the robot lives it, at its own phase
        const sim = new FaceSim(d);
        sim.t = idx * 0.37;
        sim.gx.pos = sim.gy.pos = 0;
        sim.gx.vel = sim.gy.vel = 0;
        sim.blink = 0;
        const ctx = c.getContext('2d');
        const t = { sim, ctx, canvas: c };
        c.__tile = t;   // the IntersectionObserver maps the canvas back to its tile
        tileSims.push(t);
        paintTile(t);
      });
      $id('brCount').textContent = exprs.length + ' espressioni';
      markActive((live && live.expr) || '');
      startGalleryAnim();
    };

    const markActive = (name) => {
      for (const el of gallery.children) el.classList.toggle('active', el.dataset.name === name);
    };

    const ask = async (name) => {
      try {
        await App.get('/api/face/expr?name=' + encodeURIComponent(name));
        App.toast(name, '', 900);
      } catch (e) { App.toast('errore: ' + e.message, 'err'); }
    };

    // ---- the acts ----
    const buildActs = async () => {
      const box = $id('brActs');
      box.innerHTML = '';
      let list = [];
      try {
        const d = await App.get('/api/face/acts');
        list = d.acts || [];
      } catch (e) {
        box.innerHTML = '<p class="muted">errore: ' + esc(e.message) + '</p>';
        return;
      }
      for (const it of list) {
        const b = document.createElement('button');
        b.className = 'chip';
        b.dataset.act = it.name;
        b.textContent = it.name;
        b.addEventListener('click', async () => {
          try {
            await App.get('/api/face/act?name=' + encodeURIComponent(it.name));
            App.toast(it.name, '', 900);
          } catch (e) { App.toast('errore: ' + e.message, 'err'); }
        });
        box.appendChild(b);
      }
      markAct((live && live.act) || null);
    };

    const markAct = (name) => {
      for (const el of $id('brActs').children) el.classList.toggle('active', el.dataset.act === name);
    };

    // ---- the graph ----
    const nowGraphReady = () => nodes.length > 0;

    const layout = () => {
      const W = 1000, H = 560;   // the layout is computed in a fixed space, then scaled
      const n = exprs.length;
      const px = new Float64Array(n), py = new Float64Array(n);
      const vx = new Float64Array(n), vy = new Float64Array(n);
      for (let i = 0; i < n; i++) {
        const a = (i / n) * Math.PI * 2;
        px[i] = W / 2 + Math.cos(a) * 320 + (i % 3) * 8;
        py[i] = H / 2 + Math.sin(a) * 200 + (i % 5) * 6;
      }
      const edges = (graph && graph.edges) || [];
      const k = 1;
      for (let it = 0; it < 320; it++) {
        // repulsion
        for (let i = 0; i < n; i++) {
          for (let j = i + 1; j < n; j++) {
            let dx = px[i] - px[j], dy = py[i] - py[j];
            let d2 = dx * dx + dy * dy;
            if (d2 < 1) { dx = 0.5; dy = 0.5; d2 = 0.5; }
            const d = Math.sqrt(d2);
            const f = 5200 / d2;
            const fx = (dx / d) * f, fy = (dy / d) * f;
            vx[i] += fx; vy[i] += fy;
            vx[j] -= fx; vy[j] -= fy;
          }
        }
        // attraction
        for (const e of edges) {
          const dx = px[e.b] - px[e.a], dy = py[e.b] - py[e.a];
          const d = Math.sqrt(dx * dx + dy * dy) || 1;
          const f = (d - 120) * 0.012;
          const fx = (dx / d) * f, fy = (dy / d) * f;
          vx[e.a] += fx; vy[e.a] += fy;
          vx[e.b] -= fx; vy[e.b] -= fy;
        }
        // centering and integration
        for (let i = 0; i < n; i++) {
          vx[i] += (W / 2 - px[i]) * 0.0016;
          vy[i] += (H / 2 - py[i]) * 0.0016;
          vx[i] *= 0.82; vy[i] *= 0.82;
          px[i] += vx[i] * k; py[i] += vy[i] * k;
          px[i] = Math.max(40, Math.min(W - 40, px[i]));
          py[i] = Math.max(30, Math.min(H - 30, py[i]));
        }
      }
      nodes = exprs.map((d, i) => ({ x: px[i], y: py[i], w: W, h: H, def: d }));
    };

    const drawGraph = () => {
      const dpr = Math.min(2, window.devicePixelRatio || 1);
      const box = gcanvas.parentElement;
      const cw = box.clientWidth || 600;
      const ch = box.clientHeight || 420;
      if (gcanvas.width !== Math.round(cw * dpr) || gcanvas.height !== Math.round(ch * dpr)) {
        gcanvas.width = Math.round(cw * dpr);
        gcanvas.height = Math.round(ch * dpr);
      }
      const g = gcanvas.getContext('2d');
      g.setTransform(dpr, 0, 0, dpr, 0, 0);
      const sx = cw / 1000, sy = ch / 560;
      g.clearRect(0, 0, cw, ch);

      const cur = (live && live.expr) || (state && state.expr) || '';
      const ink = live ? live.ink : 0x35e0ff;

      // the edges
      g.lineWidth = 1;
      g.strokeStyle = 'rgba(120,150,190,0.22)';
      g.beginPath();
      for (const e of ((graph && graph.edges) || [])) {
        const a = nodes[e.a], b = nodes[e.b];
        if (!a || !b) continue;
        g.moveTo(a.x * sx, a.y * sy);
        g.lineTo(b.x * sx, b.y * sy);
      }
      g.stroke();

      // the nodes
      for (const n of nodes) {
        const x = n.x * sx, y = n.y * sy;
        const on = n.def.name === cur;
        g.beginPath();
        g.arc(x, y, on ? 8 : 4.6, 0, Math.PI * 2);
        if (on) {
          g.fillStyle = inkCss(n.def.ink);
          g.shadowColor = inkCss(n.def.ink);
          g.shadowBlur = 14;
          g.fill();
          g.shadowBlur = 0;
          g.strokeStyle = 'rgba(255,255,255,0.85)';
          g.lineWidth = 1.5;
          g.stroke();
          g.fillStyle = '#e9eef8';
          g.font = '12px system-ui, sans-serif';
          g.textAlign = 'center';
          g.fillText(n.def.name, x, y - 15);
        } else {
          g.fillStyle = 'rgba(150,175,205,0.55)';
          g.fill();
        }
      }
    };

    const onGraphClick = (ev) => {
      if (!nodes.length) return;
      const r = gcanvas.getBoundingClientRect();
      const x = ev.clientX - r.left, y = ev.clientY - r.top;
      const sx = r.width / 1000, sy = r.height / 560;
      let best = null, bd = 16;
      for (const n of nodes) {
        const d = Math.hypot(n.x * sx - x, n.y * sy - y);
        if (d < bd) { bd = d; best = n; }
      }
      if (best) ask(best.def.name);
    };

    // ---- the boot ----
    // The expression catalogue is static firmware data (~23 KB). Cache it per firmware
    // version, so opening the Brain tab again does not re-download it from the device.
    const EXPRS_CACHE = 'sparky:face:exprs';
    try {
      const info = await App.get('/api/info').catch(() => ({}));
      const fw = (info && info.fw) || '';
      let cached = null;
      try { cached = JSON.parse(localStorage.getItem(EXPRS_CACHE) || 'null'); } catch (_) {}
      if (cached && cached.fw === fw && Array.isArray(cached.exprs) && cached.exprs.length) {
        exprs = cached.exprs;
      } else {
        const e = await App.get('/api/face/exprs');
        exprs = (e.exprs || []).map((d, i) => Object.assign({ i }, d));
        try { localStorage.setItem(EXPRS_CACHE, JSON.stringify({ fw, exprs })); } catch (_) {}
      }
    } catch (err) {
      gallery.innerHTML = '<p class="muted">errore: ' + esc(err.message) + '</p>';
      return;
    }
    try { graph = await App.get('/api/face/graph'); } catch (e) { graph = { edges: [] }; }

    buildGallery();
    layout();
    drawGraph();
    gcanvas.addEventListener('click', onGraphClick);
    gcanvas.style.cursor = 'pointer';
    window.addEventListener('resize', App._brResize = () => drawGraph());

    await buildActs();

    // ---- manual live feed: starts only when the user presses the button ----
    let liveRunning = false;
    const brGroup = new PollGroup('brain-live');
    AppConn.register('brain', brGroup);

    // One-shot: show the face the robot is drawing right now, without starting any
    // continuous polling. This is a single fetch, not background polling.
    await pollLive();
    renderFace(0);

    const btn = $id('brLiveBtn');
    const btnGlass = $id('brGlassBtn');
    // Two mutually exclusive live modes: 'face' (the vector composition) and 'glass'
    // (the real framebuffer, with the act props). 'off' stops everything.
    const setMode = (mode) => {
      liveRunning = mode === 'face';
      if (btn) {
        btn.textContent = mode === 'face' ? '⏸ vivo' : '▶ vivo';
        btn.title = mode === 'face' ? 'Ferma il viso vettoriale' : 'Avvia il viso vettoriale (con accessori)';
        btn.classList.toggle('on', mode === 'face');
      }
      if (btnGlass) {
        btnGlass.textContent = mode === 'glass' ? '▣ vetro ✓' : '▣ vetro';
        btnGlass.classList.toggle('on', mode === 'glass');
      }
      // stop everything, then start the chosen mode
      brGroup.stop();
      if (App._brRaf) { cancelAnimationFrame(App._brRaf); App._brRaf = null; }
      clearTimeout(glassTimer); glassTimer = 0; glassRunning = false; glassBusy = false;
      if (mode === 'face') {
        brGroup.start(200, pollLive, 0, null);
        App._brRaf = requestAnimationFrame(drawLive);
      } else if (mode === 'glass') {
        glassRunning = true;
        glassLoop();
      } else {
        // off: back to the one-shot vector face
        pollLive().then(() => renderFace(0));
      }
    };
    if (btn) btn.addEventListener('click', () => setMode(liveRunning ? 'off' : 'face'));
    if (btnGlass) btnGlass.addEventListener('click', () => setMode((btnGlass.classList.contains('on')) ? 'off' : 'glass'));

    App._brSetLive = setMode;
    App._brTheme = () => drawGraph();
    App._brGalleryStop = () => stopGalleryAnim();
  },

  unmount() {
    if (App._brSetLive) App._brSetLive('off');
    if (App._brGalleryStop) App._brGalleryStop();
    AppConn.unregister && AppConn.unregister('brain');
    delete App._brSetLive;
    delete App._brGalleryStop;
    if (App._brResize) window.removeEventListener('resize', App._brResize);
    App._brResize = null;
    App._brTheme = null;
    if (App._brRaf) cancelAnimationFrame(App._brRaf);
    App._brRaf = null;
  },

  theme() { if (App._brTheme) App._brTheme(); },
});
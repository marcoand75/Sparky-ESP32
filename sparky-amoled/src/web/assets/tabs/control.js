// The remote control of the robot, as a tab of the dashboard.
//
// A live (~1 fps) preview of the glass (the same /api/screen.vlq the old /control page
// used), the three on-glass touch keys, the two physical side buttons (BOOT and PWR,
// short or long) and a tap on the preview that reaches the device as a real touch.
//
// It starts DISCONNECTED on purpose: nothing is polled until Start, and Stop freezes
// the preview, so the device is not loaded while the tab is left open. The tab also
// stops the loop on unmount (leaving the tab), for the same reason.

import App, { icon, esc } from '../app.js';

export default App.register({
  id: 'control',
  hidden: true,  // shown inside the Streaming host
  label: 'Controllo',
  icon: 'control',
  group: 'Robot',
  hint: 'Il controllo remoto del robot: anteprima del vetro, tasti e tocchi',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('control')}</span><h2>Controllo remoto</h2>
          <span class="h-actions">
            <span class="pill" id="ctlLink">disconnesso</span>
            <button class="sm" id="ctlStart" title="Avvia l'anteprima dal vivo (circa 1 fps)">▶ Start</button>
            <button class="sm" id="ctlStop" title="Ferma l'anteprima" disabled>⏸ Stop</button>
          </span>
        </div>
        <div class="panel-b">
          <div class="face-wrap">
            <div class="face-card" style="width:276px">
              <canvas id="ctlScreen" width="368" height="448"></canvas>
            </div>
            <div style="flex:1 1 220px;min-width:200px">
              <div class="rows">
                <div class="row"><span class="r-label">Qualità</span>
                  <select id="ctlQ" title="Risoluzione dell'anteprima">
                    <option value="6">minima &middot; 61 px</option>
                    <option value="4" selected>bassa &middot; 92 px</option>
                    <option value="3">media &middot; 122 px</option>
                    <option value="2">alta &middot; 184 px</option>
                  </select>
                </div>
                <div class="row"><span class="r-label">Fotogramma</span><span class="r-value" id="ctlFrame">—</span></div>
                <div class="row"><span class="r-label">Refresh</span><span class="r-value" id="ctlFps">—</span></div>
              </div>
              <p class="small muted" style="margin:10px 0 6px"><b>Tasti fisici</b> (BOOT / PWR, brevi o lunghi)</p>
              <div class="btns">
                <button class="sm ctl-key" data-side="boot" data-kind="short">BOOT</button>
                <button class="sm ctl-key" data-side="boot" data-kind="long">BOOT lungo</button>
                <button class="sm ctl-key" data-side="pwr" data-kind="short">PWR</button>
                <button class="sm ctl-key" data-side="pwr" data-kind="long">PWR lungo</button>
              </div>
              <p class="small muted" style="margin:10px 0 6px"><b>Tasti touch</b> (i tre tasti di vetro)</p>
              <div class="btns">
                <button class="ctl-key" data-key="left" title="precedente">&#9664;</button>
                <button class="ctl-key" data-key="ok" title="conferma">OK</button>
                <button class="ctl-key" data-key="right" title="successivo">&#9654;</button>
              </div>
              <p class="small muted" style="margin-top:10px">Il tap sull'anteprima diventa un tocco reale (face units). I tasti restano disattivati finché non premi <b>Start</b>.</p>
            </div>
          </div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('info')}</span><h2>Dispositivo</h2></div>
        <div class="panel-b">
          <div class="rows">
            <div class="row"><span class="r-label">Stato</span><span class="r-value" id="ctlState">—</span></div>
            <div class="row"><span class="r-label">Uptime</span><span class="r-value" id="ctlUp">—</span></div>
            <div class="row"><span class="r-label">Heap</span><span class="r-value" id="ctlHeap">—</span></div>
            <div class="row"><span class="r-label">Rete</span><span class="r-value" id="ctlNet">—</span></div>
            <div class="row"><span class="r-label">Ora</span><span class="r-value" id="ctlTime">—</span></div>
          </div>
          <p class="small muted" style="margin-top:10px">Le informazioni si aggiornano una volta ogni ~1 s mentre l'anteprima è attiva; a riposo non parte alcuna richiesta.</p>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const cv = $id('ctlScreen');
    if (!cv) return;
    const ctx = cv.getContext('2d');
    const tmp = document.createElement('canvas');
    const CW = 368, CH = 448, FUPX = 2.875, FUY = 129;

    const linkEl = $id('ctlLink');
    const fpsEl = $id('ctlFps');
    const frameEl = $id('ctlFrame');
    const bStart = $id('ctlStart');
    const bStop = $id('ctlStop');
    const qSel = $id('ctlQ');
    const keys = Array.from(root.querySelectorAll('.ctl-key'));

    let running = false;
    let timer = 0;
    let busy = false;
    let frames = 0;
    let fpsT0 = 0;
    let errs = 0;
    let tick = 0;

    const setLink = (cls, txt) => {
      linkEl.className = 'pill ' + (cls || '');
      linkEl.textContent = txt;
    };

    const setRunning = (on) => {
      running = on;
      bStart.disabled = on;
      bStop.disabled = !on;
      qSel.disabled = on;
      for (const b of keys) b.disabled = !on;
      if (!on) {
        clearTimeout(timer);
        timer = 0;
        setLink('', 'disconnesso');
        fpsEl.textContent = '—';
      }
    };

    const tap = (fx, fy) =>
      App.post('/api/input/tap?x=' + fx.toFixed(1) + '&y=' + fy.toFixed(1)).catch(() => {});

    const grabFrame = () => {
      const t0 = performance.now();
      return fetch('/api/screen.vlq?step=' + qSel.value + '&t=' + Date.now(), { cache: 'no-store' })
        .then((r) => {
          if (!r.ok) throw new Error('http ' + r.status);
          return r.arrayBuffer();
        })
        .then((buf) => {
          const b = new Uint8Array(buf);
          const dv = new DataView(buf);
          const off = dv.getUint32(10, true);
          const w = dv.getInt32(18, true);
          const h = dv.getInt32(22, true);
          const pitch = (w * 3 + 3) & ~3;
          tmp.width = w;
          tmp.height = h;
          const tctx = tmp.getContext('2d');
          const img = tctx.createImageData(w, h);
          const d = img.data;
          for (let y = 0; y < h; y++) {
            const s0 = off + (h - 1 - y) * pitch;
            for (let x = 0; x < w; x++) {
              const s = s0 + x * 3;
              const o = (y * w + x) * 4;
              d[o] = b[s + 2];
              d[o + 1] = b[s + 1];
              d[o + 2] = b[s];
              d[o + 3] = 255;
            }
          }
          tctx.putImageData(img, 0, 0);
          ctx.imageSmoothingEnabled = false;
          ctx.drawImage(tmp, 0, 0, CW, CH);
          frames++;
          errs = 0;
          frameEl.textContent = Math.round(performance.now() - t0) + ' ms · ' + w + '×' + h;
          if (running) {
            setLink('on', 'connesso');
            const now = performance.now();
            if (!fpsT0) fpsT0 = now;
            if (now - fpsT0 >= 2000) {
              fpsEl.textContent = (frames * 1000 / (now - fpsT0)).toFixed(1) + ' fps';
              frames = 0;
              fpsT0 = now;
            }
          }
        });
    };

    const infoOnce = () =>
      App.get('/api/info').then((d) => {
        if (!running || !d) return;
        $id('ctlState').textContent = 'attivo';
        const up = d.uptime || 0;
        $id('ctlUp').textContent = Math.floor(up / 60) + 'm ' + String(up % 60).padStart(2, '0') + 's';
        $id('ctlHeap').textContent =
          (d.heapKb !== undefined ? d.heapKb : '?') + ' KB · min ' + (d.heapMinKb !== undefined ? d.heapMinKb : '?');
        $id('ctlNet').textContent = (d.netOk ? '' : 'no ') + (d.ssid || '?') + ' ' + (d.rssi || 0) + ' dBm';
        $id('ctlTime').textContent = (d.rtcValid ? '' : '~') + (d.time || '--:--');
      }).catch(() => {});

    // One request at a time: the device serves a single socket, and two parallel polls
    // (frame + info) were enough to make one of them time out.
    const loop = () => {
      if (!running || busy) return;
      busy = true;
      grabFrame()
        .then(() => {
          tick++;
          if (tick % 6 === 0) return infoOnce();
        })
        .catch(() => {
          errs++;
          if (running) setLink('err', errs > 2 ? 'rete assente' : 'errore');
        })
        .then(() => {
          busy = false;
          if (running) timer = setTimeout(loop, errs > 2 ? 1500 : 150);
        });
    };

    bStart.addEventListener('click', () => {
      setRunning(true);
      App._ctlWant = true;
      frames = 0;
      fpsT0 = 0;
      errs = 0;
      busy = false;
      tick = 0;
      loop();
    });
    bStop.addEventListener('click', () => {
      App._ctlWant = false;
      setRunning(false);
    });

    cv.addEventListener('pointerdown', (e) => {
      if (!running) return;
      const r = cv.getBoundingClientRect();
      const px = (e.clientX - r.left) * (CW / r.width);
      const py = (e.clientY - r.top) * (CH / r.height);
      tap(px / FUPX, (py - FUY) / FUPX);
    });

    for (const b of keys) {
      if (b.dataset.key) {
        const k = b.dataset.key;
        const fx = k === 'left' ? 61 : (k === 'right' ? 307 : 184);
        b.addEventListener('click', () => {
          if (running) tap(fx / FUPX, (417 - FUY) / FUPX);
        });
      } else {
        b.addEventListener('click', () => {
          if (running) App.post('/api/input/button?btn=' + b.dataset.side + '&kind=' + b.dataset.kind).catch(() => {});
        });
      }
    }

    setRunning(false);

    // Leaving the tab freezes the preview (the timer is in this closure). The host
    // keeps the DOM: coming back to the tab must restore the preview.
    App._ctlStop = () => { App._ctlWant = running; setRunning(false); };
    App._ctlResume = () => {
      if (App._ctlWant) {
        setRunning(true);
        loop();
      }
    };
  },

  unmount() {
    if (App._ctlStop) App._ctlStop();
    App._ctlStop = null;
  },

  resume() {
    if (App._ctlResume) App._ctlResume();
  },
});
// The Game Boy page of the robot, as a tab of the dashboard.
//
// Three things: the library of the ROMs on the card, the buttons of the joypad (the
// same ones the glass uses) and the game running on the glass.
//
// Like the "Control" tab, it starts DISCONNECTED on purpose: the device serves one
// client at a time, so nothing is polled until Start, and Stop freezes everything.
// Leaving the tab stops the loop for the same reason.

import App, { icon, esc, bytes } from '../app.js';

// The preview loop lives in the closure of mount(): unmount() has to reach it, so the
// stop function is kept here (one tab at a time: a single global is enough).
let stopPreview = null;
// Whether the user had started the preview: coming back to the tab must restore it.
let wantRunning = false;
// The pane of the tab (the host keeps the same DOM when the sub-tab changes).
let paneRoot = null;

export default App.register({
  id: 'gbc',
  hidden: true,            // shown inside the Media host
  label: 'Game Boy',
  icon: 'game',
  group: 'Media',
  hint: 'Il Game Boy del robot: libreria, joypad e anteprima del gioco',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('game')}</span><h2>Game Boy</h2>
          <span class="h-actions">
            <span class="pill" id="gbcLink">disconnesso</span>
            <button class="sm" id="gbcStart" title="Avvia l'anteprima dal vivo">▶ Start</button>
            <button class="sm" id="gbcStop" title="Ferma l'anteprima" disabled>⏸ Stop</button>
          </span>
        </div>
        <div class="panel-b">
          <div class="face-wrap">
            <div class="face-card" style="width:276px">
              <canvas id="gbcScreen" width="368" height="448"></canvas>
            </div>
            <div style="flex:1 1 220px;min-width:210px">
              <div class="rows">
                <div class="row"><span class="r-label">Stato</span><span class="r-value" id="gbcState">—</span></div>
                <div class="row"><span class="r-label">Gioco</span><span class="r-value nowrap" id="gbcTitle">—</span></div>
                <div class="row"><span class="r-label">Qualità</span>
                  <select id="gbcQ" title="Risoluzione dell'anteprima">
                    <option value="6">minima &middot; 61 px</option>
                    <option value="4">bassa &middot; 92 px</option>
                    <option value="3" selected>media &middot; 122 px</option>
                    <option value="2">alta &middot; 184 px</option>
                  </select>
                </div>
                <div class="row"><span class="r-label">Fotogramma</span><span class="r-value" id="gbcFrame">—</span></div>
              </div>

              <p class="small muted" style="margin:10px 0 6px"><b>Joypad</b></p>
              <div class="gbc-pad">
                <button class="gbc-key gbc-up" data-cmd="up" title="su">&#9650;</button>
                <button class="gbc-key gbc-left" data-cmd="left" title="sinistra">&#9664;</button>
                <span class="gbc-mid"></span>
                <button class="gbc-key gbc-right" data-cmd="right" title="destra">&#9654;</button>
                <button class="gbc-key gbc-down" data-cmd="down" title="giù">&#9660;</button>
              </div>
              <div class="btns" style="margin-top:8px">
                <button class="gbc-key gbc-round" data-cmd="b" title="B (PWR)">B</button>
                <button class="gbc-key gbc-round" data-cmd="a" title="A (BOOT)">A</button>
                <button class="sm gbc-key" data-cmd="start" title="START">START</button>
                <button class="sm gbc-key" data-cmd="select" title="SELECT">SELECT</button>
              </div>

              <p class="small muted" style="margin:10px 0 6px"><b>Velocità</b></p>
              <div class="btns">
                <button class="sm gbc-key" data-speed="1">1&times;</button>
                <button class="sm gbc-key" data-speed="3">3&times;</button>
                <button class="sm gbc-key" data-speed="6">6&times;</button>
              </div>

              <p class="small muted" style="margin-top:10px">BOOT = A, PWR = B (premere). Tenere premuto un tasto laterale per un secondo riporta alla schermata principale.</p>
            </div>
          </div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('folder')}</span><h2>Libreria</h2>
          <span class="h-actions">
            <button class="sm" id="gbcOpen" title="Apre la pagina Game Boy sul vetro">Apri sul vetro</button>
            <button class="sm" id="gbcRescan" title="Rilegge la scheda">↻ Ricarica</button>
            <button class="sm" id="gbcBack" title="Torna alla lista dei giochi">Biblioteca</button>
          </span>
        </div>
        <div class="panel-b">
          <div class="gbc-roms" id="gbcRoms"><p class="small muted">Premi Start per leggere la libreria.</p></div>
          <div class="rows">
            <div class="row"><span class="r-label">Audio</span><span class="r-value" id="gbcApu">—</span></div>
            <div class="row"><span class="r-label">Campioni</span><span class="r-value" id="gbcPeak">—</span></div>
          </div>
          <p class="small muted" id="gbcErr" style="margin-top:8px"></p>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const cv = $id('gbcScreen');
    if (!cv) return;
    const ctx = cv.getContext('2d');
    const tmp = document.createElement('canvas');
    const CW = 368, CH = 448;

    const linkEl = $id('gbcLink');
    const frameEl = $id('gbcFrame');
    const bStart = $id('gbcStart');
    const bStop = $id('gbcStop');
    const qSel = $id('gbcQ');
    const romsEl = $id('gbcRoms');
    const keys = Array.from(root.querySelectorAll('[data-cmd]'));
    const speeds = Array.from(root.querySelectorAll('[data-speed]'));

    let running = false;
    let timer = 0;
    let busy = false;
    let frames = 0;
    let fpsT0 = 0;
    let errs = 0;
    let tick = 0;
    let roms = [];
    let sel = -1;
    // The state of the page on the glass: "closed" means the Game Boy is not in front,
    // so the library cannot be read (the device only answers for the page that is open).
    let stateWord = '';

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
      for (const b of speeds) b.disabled = !on;
      if (!on) {
        clearTimeout(timer);
        timer = 0;
        setLink('', 'disconnesso');
        frameEl.textContent = '—';
      }
    };

    // The commands go to the device as they are: a key pressed in the browser must not
    // wait for the next picture. The queue keeps the order and never overlaps.
    const queue = [];
    const send = (cmd, arg, cb) => {
      queue.push({
        path: '/api/app/gbc?cmd=' + cmd + (arg === undefined ? '' : '&arg=' + encodeURIComponent(arg)),
        cb,
      });
    };
    const flush = async () => {
      while (queue.length) {
        const item = queue.shift();
        try {
          const r = await App.post(item.path);
          if (item.cb) item.cb(r || {});
        } catch (e) {
          if (item.cb) item.cb({ ok: false, error: e.message });
        }
      }
    };

    // The glass sleeps after a few minutes without a touch, and a few minutes later the
    // radio goes off: the robot disappears and the tab loses it. The firmware counts
    // the state read of this page as activity (the page polls it while the preview
    // runs), so a live session keeps the glass awake on its own: no extra request.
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
              frameEl.title = (frames * 1000 / (now - fpsT0)).toFixed(1) + ' fps';
              frames = 0;
              fpsT0 = now;
            }
          }
        });
    };

    const renderRoms = () => {
      if (!roms.length) {
        romsEl.innerHTML = stateWord === 'closed'
          ? '<p class="small muted">Il Game Boy non è sul vetro: apri la pagina per leggere la libreria.</p>'
          : '<p class="small muted">Nessuna ROM sulla scheda (.gb / .gbc).</p>';
        return;
      }
      romsEl.innerHTML = roms.map((r, i) =>
        '<button class="gbc-rom' + (i === sel ? ' sel' : '') + '" data-rom="' + i + '" type="button">' +
        '<span class="nm">' + esc(r.name) + '</span>' +
        '<span class="sz">' + bytes(r.size) + '</span></button>').join('');
      for (const b of romsEl.querySelectorAll('[data-rom]')) {
        b.addEventListener('click', () => {
          const i = Number(b.dataset.rom);
          const name = roms[i] ? roms[i].name : '...';
          // The device answers with the result of the request: a ROM that cannot be
          // read (or a card that went away) must not look like a game that started.
          send('load', i, (r) => {
            if (r && r.ok === false) {
              App.toast('Il robot non ha caricato ' + name + ': ' + (r.error || 'errore'), 'err', 2600);
            } else {
              App.toast('Carico ' + name, '', 1400);
            }
          });
        });
      }
    };

    const readState = async () => {
      const d = await App.get('/api/app/gbc');
      if (!d) return;
      const st = d.state || '';
      if (st !== stateWord) {
        stateWord = st;
        renderRoms();   // the hint of the empty list depends on the state
      }
      $id('gbcState').textContent = st === 'browsing' ? 'libreria' : (st === 'playing' ? 'in gioco' : (st || '—'));
      $id('gbcTitle').textContent = d.gameTitle || '—';
      $id('gbcApu').textContent = d.apu ? 'APU attivo' : 'APU spento';
      $id('gbcPeak').textContent = (d.audioPeak || 0) + ' picco · ' + (d.audioNonZeroFrames || 0) + ' frame utili';
      $id('gbcErr').textContent = d.error || '';
      const list = Array.isArray(d.roms) ? d.roms : [];
      const changed = list.length !== roms.length ||
        list.some((r, i) => !roms[i] || roms[i].name !== r.name);
      if (changed) {
        roms = list;
        renderRoms();
      }
      if (typeof d.sel === 'number' && d.sel !== sel) {
        sel = d.sel;
        renderRoms();
      }
    };

    // One request at a time: the device serves a single socket, and two parallel polls
    // (frame + state) were enough to make one of them time out.
    const loop = () => {
      if (!running || busy) return;
      busy = true;
      flush()
        .then(() => grabFrame())
        .then(() => {
          tick++;
          if (tick % 4 === 0) return readState();
        })
        .catch(() => {
          errs++;
          if (running) setLink('err', errs > 2 ? 'rete assente' : 'errore');
        })
        .then(() => {
          busy = false;
          if (running) timer = setTimeout(loop, errs > 2 ? 1500 : 200);
        });
    };

    bStart.addEventListener('click', () => {
      setRunning(true);
      wantRunning = true;
      frames = 0;
      fpsT0 = 0;
      errs = 0;
      busy = false;
      tick = 0;
      loop();
    });
    bStop.addEventListener('click', () => {
      wantRunning = false;
      setRunning(false);
    });

    // A pressed button is a pulse on the device: the browser sends a click, not a held
    // finger, so the key is repeated while the mouse is down.
    for (const b of keys) {
      const cmd = b.dataset.cmd;
      let hold = 0;
      const stop = () => {
        clearInterval(hold);
        hold = 0;
        b.classList.remove('on');
      };
      b.addEventListener('pointerdown', (e) => {
        e.preventDefault();
        if (!running) return;
        b.classList.add('on');
        send(cmd);
        hold = setInterval(() => send(cmd), 200);
      });
      b.addEventListener('pointerup', stop);
      b.addEventListener('pointerleave', stop);
      b.addEventListener('pointercancel', stop);
    }

    for (const b of speeds) {
      b.addEventListener('click', () => {
        if (!running) return;
        send('speed', b.dataset.speed);
        for (const o of speeds) o.classList.toggle('on', o === b);
      });
    }

    $id('gbcRescan').addEventListener('click', () => {
      // "rescan" reads the card again. The name of the view is "library": on the device
      // "back" belongs to the shell (it closes the app), so the page has its own name
      // for "go back to the list of the games".
      send('rescan');
      App.toast('Rileggo la libreria', '', 1200);
    });
    $id('gbcBack').addEventListener('click', () => {
      send('library');
      App.toast('Torno alla libreria', '', 1200);
    });
    $id('gbcOpen').addEventListener('click', () => {
      App.post('/api/app/gbc?cmd=open').then(() => App.toast('Game Boy aperto sul vetro', 'ok', 1400))
        .catch((e) => App.toast('errore: ' + e.message, 'err'));
    });

    setRunning(false);

    stopPreview = () => {
      setRunning(false);
      busy = false;
    };
    paneRoot = root;
  },

  unmount() {
    // Leaving the tab freezes the preview: the device serves one client at a time and
    // the page must not keep the socket busy.
    if (stopPreview) stopPreview();
  },

  resume() {
    // The tab comes back (the user changed sub-tab): the preview continues if it was
    // running. The DOM of the pane is the same, so mount() is not called again.
    if (wantRunning && paneRoot) {
      const bStart = paneRoot.querySelector('#gbcStart');
      if (bStart) bStart.click();
    }
  },
});

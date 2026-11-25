// The MP3 player: the transport first (what is playing, the position, the volume),
// then the library as a track list. The volume lives on the device, so the glass and
// the page always agree; the status is refreshed while the page is visible.

import App, { icon, esc } from '../app.js';

const STYLE = `
<style>
  .mp3-track { display:flex; align-items:center; gap:10px; padding:8px 10px; border-radius:8px; }
  .mp3-track + .mp3-track { border-top:1px solid var(--line); }
  .mp3-track .idx { width:22px; text-align:right; font-size:11px; opacity:.55; }
  .mp3-track .note { opacity:.7; }
  .mp3-track .nm { flex:1; min-width:0; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
  .mp3-track .sz { font-size:11px; opacity:.55; }
  .mp3-track.playing { background: color-mix(in srgb, var(--accent) 14%, transparent); }
  .mp3-track.playing .nm { font-weight:600; }
  .eq { display:inline-flex; align-items:flex-end; gap:2px; height:12px; width:16px; }
  .eq i { width:3px; background:var(--accent); border-radius:1px; animation:eq .9s infinite ease-in-out; }
  .eq i:nth-child(1){ height:6px; animation-delay:-.2s }
  .eq i:nth-child(2){ height:12px; animation-delay:-.5s }
  .eq i:nth-child(3){ height:8px; animation-delay:-.1s }
  @keyframes eq { 0%,100%{ transform:scaleY(.4) } 50%{ transform:scaleY(1) } }
  .mp3-bar { height:6px; background:var(--line); border-radius:4px; overflow:hidden; margin-top:6px; }
  .mp3-bar i { display:block; height:100%; background:var(--accent); width:0%; }
  .mp3-now { display:flex; align-items:center; gap:10px; }
  .mp3-now .disc { width:34px; height:34px; border-radius:50%; border:1px solid var(--line); display:grid; place-items:center; }
  .mp3-now .disc.spin { animation:spin 4s linear infinite; }
  @keyframes spin { to { transform:rotate(360deg) } }
</style>`;

export default App.register({
  id: 'mp3',
  hidden: true,  // shown inside the Media host
  label: 'MP3',
  icon: 'mp3',
  group: 'Media',
  hint: 'La musica della scheda SD, suonata dal robot',

  render() {
    return `${STYLE}
    <div class="grid" style="gap:12px">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('mp3')}</span><h2>Riproduzione</h2>
          <span class="h-actions"><span class="pill" id="mp3State"><span class="dot"></span>—</span></span>
        </div>
        <div class="panel-b">
          <div class="mp3-now">
            <span class="disc" id="mp3Disc">${icon('mp3')}</span>
            <div style="flex:1;min-width:0">
              <div class="r-label" style="margin:0">In riproduzione</div>
              <div id="mp3Now" style="font-weight:600;overflow:hidden;text-overflow:ellipsis;white-space:nowrap">Nessun brano</div>
              <div class="mp3-bar"><i id="mp3Bar"></i></div>
              <div class="small muted" style="margin-top:2px"><span id="mp3Pos">0:00</span> / <span id="mp3Dur">0:00</span></div>
            </div>
          </div>
          <div class="row stack" style="margin-top:12px">
            <span class="r-label">Volume <b class="faint" id="mp3VolVal">60%</b></span>
            <input id="mp3Vol" type="range" min="0" max="100" step="5" value="60">
          </div>
          <div class="btns" style="margin-top:10px">
            <button class="danger" id="btnStop">Stop</button>
            <button id="btnRefresh">Aggiorna</button>
          </div>
          <div class="msg" id="mp3Msg"></div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('music')}</span><h2>Libreria</h2>
          <span class="h-actions">
            <input id="mp3Path" type="text" value="/sparky/music" style="width:130px;padding:4px 8px" aria-label="Cartella">
            <button class="sm" id="btnLoad">Carica</button>
          </span>
        </div>
        <div class="panel-b">
          <div class="list" id="mp3List"><p class="muted">carico...</p></div>
          <p class="small muted" style="margin:10px 0 0">La musica è suonata dal robot (decodifica on-device, 16 kHz mono) e si sente davvero.</p>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const list = $id('mp3List');
    let files = [];
    let base = '/sparky/music';
    let timer = 0;
    let dragging = false;

    const fmt = (s) => {
      s = Math.max(0, Math.floor(s || 0));
      return Math.floor(s / 60) + ':' + String(s % 60).padStart(2, '0');
    };

    const refreshStatus = async () => {
      let d = null;
      try { d = await App.get('/api/music/status'); } catch (e) { return; }
      if (!d) return;
      const playing = !!d.playing;
      const name = d.music || '';
      const title = d.title || name || 'Nessun brano';
      $id('mp3Now').textContent = playing || d.paused ? title : 'Nessun brano';
      $id('mp3Pos').textContent = fmt(d.pos);
      $id('mp3Dur').textContent = fmt(d.dur);
      $id('mp3Bar').style.width = (d.dur ? Math.min(100, (d.pos / d.dur) * 100) : 0) + '%';
      const st = $id('mp3State');
      if (st) st.innerHTML = '<span class="dot"></span>' + (playing ? 'in riproduzione' : (d.paused ? 'in pausa' : 'fermo'));
      $id('mp3Disc').classList.toggle('spin', playing);
      if (!dragging && d.volume !== undefined && d.volume !== null) {
        $id('mp3Vol').value = String(d.volume);
        $id('mp3VolVal').textContent = d.volume + '%';
      }
      // The row of the track that is playing.
      list.querySelectorAll('.mp3-track').forEach((row) => {
        const on = playing && row.dataset.file === name;
        row.classList.toggle('playing', on);
        const eq = row.querySelector('.eq');
        if (eq) eq.style.display = on ? 'inline-flex' : 'none';
      });
    };

    const load = async () => {
      list.innerHTML = '<p class="muted">carico...</p>';
      let p = $id('mp3Path').value || '/sparky/music';
      let d = null;
      try {
        const r = await App.get('/api/music/list?path=' + encodeURIComponent(p));
        d = Array.isArray(r) ? r : null;
      } catch (e) { /* nothing */ }
      if (!d || !d.length) {
        list.innerHTML = '<p class="muted">nessun brano in questa cartella.</p>';
        files = [];
        return;
      }
      base = p.replace(/\/$/, '');
      files = d;
      $id('mp3Path').value = p;
      list.innerHTML = '';
      d.forEach((t, i) => {
        const row = document.createElement('div');
        row.className = 'item mp3-track';
        row.dataset.file = t.name;
        const mb = (t.size || 0) / (1024 * 1024);
        row.innerHTML = `<span class="idx">${String(i + 1).padStart(2, '0')}</span>
          <span class="note">${icon('music')}</span>
          <span class="nm">${esc(t.name)}</span>
          <span class="eq" style="display:none"><i></i><i></i><i></i></span>
          <span class="sz">${mb >= 1 ? mb.toFixed(1) + ' MB' : Math.max(1, Math.round((t.size || 0) / 1024)) + ' KB'}</span>
          <span class="btns"><button class="sm" data-play="${esc(t.name)}">${icon('play')} Play</button></span>`;
        row.querySelector('[data-play]').addEventListener('click', () => playSong(base + '/' + t.name));
        list.appendChild(row);
      });
      await refreshStatus();
    };

    const playSong = async (p) => {
      try {
        const v = Number($id('mp3Vol').value) || 60;
        await App.post('/api/music/play', { path: p, volume: v });
        $id('mp3Now').textContent = p.split('/').pop();
        App.flash();
        await refreshStatus();
      } catch (e) { App.toast('errore: ' + e.message, 'err'); }
    };

    $id('mp3Vol').addEventListener('pointerdown', () => { dragging = true; });
    $id('mp3Vol').addEventListener('pointerup', () => { dragging = false; });
    $id('mp3Vol').addEventListener('input', (e) => {
      $id('mp3VolVal').textContent = e.target.value + '%';
      App.levelInput('mp3Volume', e.target.value);
    });

    $id('btnLoad').addEventListener('click', () => load());
    $id('btnRefresh').addEventListener('click', async () => {
      try { await App.refreshPlayerOne(); } catch (e) { /* nothing */ }
      await refreshStatus();
    });
    $id('btnStop').addEventListener('click', async () => {
      try {
        await App.post('/api/music/stop');
        await refreshStatus();
        App.toast('Fermato', '', 1000);
      } catch (e) { App.toast('errore: ' + e.message, 'err'); }
    });

    await load();
    if (timer) clearInterval(timer);
    timer = setInterval(refreshStatus, 4000);  // the transport, while the page is open
  },
});
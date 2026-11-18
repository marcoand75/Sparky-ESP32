// The MP3 player: the library on the SD card, the transport and the volume that
// lives on the device (so the glass and the page always agree).

import App, { icon, esc } from '../app.js';

export default App.register({
  id: 'mp3',
  label: 'MP3',
  icon: 'mp3',
  group: 'Media',
  hint: 'La musica della scheda SD, suonata dal robot',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('mp3')}</span><h2>Libreria</h2>
          <span class="h-actions">
            <input id="mp3Path" type="text" value="/sparky/music" style="width:130px;padding:4px 8px" aria-label="Cartella">
            <button class="sm" id="btnLoad">Carica</button>
          </span>
        </div>
        <div class="panel-b">
          <div class="list" id="mp3List"><p class="muted">carico...</p></div>
          <p class="small muted" style="margin:12px 0 0">La musica è suonata dal robot (decodifica on-device, 16 kHz mono) e si sente davvero.</p>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('volume')}</span><h2>Riproduzione</h2></div>
        <div class="panel-b">
          <div class="row">
            <span class="r-label">In riproduzione</span>
            <span class="r-value" id="mp3BarNow">Nessun brano</span>
          </div>
          <div class="row stack">
            <span class="r-label">Volume <b class="faint" id="mp3VolVal">60%</b></span>
            <input id="mp3Vol" type="range" min="0" max="100" step="5" value="60">
          </div>
          <div class="btns" style="margin-top:12px">
            <button class="danger" id="btnStop">Stop</button>
            <button id="btnRefresh">Aggiorna</button>
          </div>
          <div class="msg" id="mp3Msg"></div>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const list = $id('mp3List');

    const load = async () => {
      list.innerHTML = '<p class="muted">carico...</p>';
      // The firmware stores tracks in /sparky/music by default. Let the user pick another
      // folder through the input box, but start from the one the device actually uses.
      let p = $id('mp3Path').value || '/sparky/music';
      let d = null;
      try {
        const r = await App.get('/api/music/list?path=' + encodeURIComponent(p));
        d = Array.isArray(r) ? r : null;
      } catch (e) { /* nothing */ }
      if (!d || !d.length) {
        list.innerHTML = '<p class="muted">nessun brano in questa cartella.</p>';
        return;
      }
      $id('mp3Path').value = p;
      list.innerHTML = '';
      for (const t of d) {
        const row = document.createElement('div');
        row.className = 'item';
        const nm = document.createElement('span');
        nm.className = 'nm';
        nm.textContent = t.name;
        const btns = document.createElement('span');
        btns.className = 'btns';
        const play = document.createElement('button');
        play.className = 'sm';
        play.textContent = 'Play';
        play.addEventListener('click', () => playSong(p.replace(/\/$/, '') + '/' + t.name));
        btns.appendChild(play);
        row.append(nm, btns);
        list.appendChild(row);
      }
    };

    const playSong = async (p) => {
      try {
        const v = Number($id('mp3Vol').value) || 60;
        await App.post('/api/music/play', { path: p, volume: v });
        $id('mp3BarNow').textContent = p.split('/').pop();
        App.flash();
      } catch (e) { App.toast('errore: ' + e.message, 'err'); }
    };

    $id('mp3Vol').addEventListener('input', (e) => {
      $id('mp3VolVal').textContent = e.target.value + '%';
      App.levelInput('mp3Volume', e.target.value);
    });

    $id('btnLoad').addEventListener('click', () => load());
    $id('btnRefresh').addEventListener('click', async () => {
      try { await App.refreshPlayerOne(); } catch (e) { /* nothing */ }
    });
    $id('btnStop').addEventListener('click', async () => {
      try {
        await App.post('/api/music/stop');
        $id('mp3BarNow').textContent = 'Nessun brano';
        App.toast('Fermato', '', 1000);
      } catch (e) { App.toast('errore: ' + e.message, 'err'); }
    });

    await load();
  },
});
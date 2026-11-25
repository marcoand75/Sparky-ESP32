// The audio clips: upload a sound, play it on the robot, delete it. The upload goes
// to the device as a multipart form and is converted there (WAV, MP3 or raw PCM).

import App, { icon, esc, bytes } from '../app.js';

export default App.register({
  id: 'tools',
  hidden: true,  // shown inside the Media host
  label: 'Audio',
  icon: 'tools',
  group: 'Media',
  hint: 'Le clip audio del robot: carica, ascolta, cancella',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('upload')}</span><h2>Carica una clip</h2></div>
        <div class="panel-b">
          <div class="rows">
            <div class="row stack">
              <span class="r-label">File <small>WAV 16-bit PCM, MP3, oppure raw s16le 16 kHz mono</small></span>
              <input id="file" type="file" accept="audio/*,.wav,.mp3,.pcm">
            </div>
            <div class="row stack">
              <span class="r-label">Nome <small>una parola, senza estensione</small></span>
              <input id="name" type="text" placeholder="clip" maxlength="24">
            </div>
            <div class="row stack">
              <span class="r-label">Volume di ascolto <b id="playVolVal" class="faint">60%</b></span>
              <input id="playVol" type="range" min="0" max="100" step="5" value="60">
            </div>
          </div>
          <div class="btns" style="margin-top:12px">
            <button class="primary" id="btnUpload">Carica e ascolta</button>
          </div>
          <div id="upProg" hidden style="margin-top:12px">
            <div class="progress"><i id="upBar"></i></div>
            <div class="msg" id="upPct">0%</div>
          </div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('mp3')}</span><h2>Le clip sul device</h2><span class="h-actions"><button class="sm" id="btnReload">Aggiorna</button></span></div>
        <div class="panel-b">
          <div class="list" id="list"><p class="muted">carico...</p></div>
          <div style="margin-top:14px">
            <p class="small muted" style="margin:0 0 4px">Dalla rete (multipart, funziona con curl):</p>
            <pre>curl -F "file=@clip.wav" "http://DEVICE/api/audio?name=clip"

curl -X POST -d '{"name":"clip","volume":60}' \\
     "http://DEVICE/api/audio/play"</pre>
          </div>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const list = $id('list');
    const prog = $id('upProg');
    const bar = $id('upBar');
    const pct = $id('upPct');

    const load = async () => {
      list.innerHTML = '<p class="muted">carico...</p>';
      try {
        const d = await App.get('/api/audio/list');
        if (!Array.isArray(d) || !d.length) {
          list.innerHTML = '<p class="muted">Nessuna clip caricata.</p>';
          return;
        }
        list.innerHTML = '';
        for (const n of d) {
          const row = document.createElement('div');
          row.className = 'item';
          const nm = document.createElement('span');
          nm.className = 'nm';
          nm.textContent = n;
          const btns = document.createElement('span');
          btns.className = 'btns';
          // NB: this button is NOT called `play`, otherwise it shadows the async
          // play(name) function below and the click throws "play is not a function".
          const playBtn = document.createElement('button');
          playBtn.className = 'sm';
          playBtn.textContent = 'Play';
          playBtn.addEventListener('click', () => play(n));
          const del = document.createElement('button');
          del.className = 'sm danger';
          del.textContent = 'Elimina';
          del.addEventListener('click', () => remove(n));
          btns.append(playBtn, del);
          row.append(nm, btns);
          list.appendChild(row);
        }
      } catch (e) {
        list.innerHTML = `<p class="muted">errore: ${esc(e.message)}</p>`;
      }
    };

    const play = async (name) => {
      const v = Number($id('playVol').value) || 60;
      try {
        await App.post('/api/audio/play', { name, volume: v });
        App.flash();
      } catch (e) { App.toast('errore: ' + e.message, 'err'); }
    };

    const remove = async (name) => {
      const base = name.replace(/\.[^.]+$/, '');
      if (!confirm('Eliminare ' + name + '?')) return;
      try {
        await App.post('/api/audio/delete', { name: base });
        load();
      } catch (e) { App.toast('errore: ' + e.message, 'err'); }
    };

    $id('playVol').addEventListener('input', (e) => {
      $id('playVolVal').textContent = e.target.value + '%';
    });

    $id('btnReload').addEventListener('click', load);

    $id('btnUpload').addEventListener('click', async () => {
      const f = $id('file').files[0];
      if (!f) { App.toast('Scegli un file', 'err'); return; }
      const name = $id('name').value.trim();
      const url = '/api/audio' + (name ? ('?name=' + encodeURIComponent(name)) : '');

      prog.hidden = false;
      bar.style.width = '0%';
      pct.textContent = '0%';

      const done = (msg, kind) => { pct.textContent = msg; App.toast(msg, kind); };

      await new Promise((resolve) => {
        const xhr = new XMLHttpRequest();
        xhr.open('POST', url);
        xhr.upload.onprogress = (e) => {
          if (!e.lengthComputable) return;
          const p = Math.round((e.loaded * 100) / e.total);
          bar.style.width = p + '%';
          pct.textContent = p + '%';
        };
        xhr.onload = async () => {
          let d = null;
          try { d = JSON.parse(xhr.responseText); } catch (e) { d = null; }
          if (!d || !d.ok) {
            done('errore: ' + ((d && d.error) || '?'), 'err');
            resolve();
            return;
          }
          pct.textContent = 'conversione...';
          const iv = setInterval(async () => {
            try {
              const s = await App.get('/api/audio/status');
              if (s.state === 1) {
                bar.style.width = (s.pct || 0) + '%';
                pct.textContent = 'conversione ' + (s.pct || 0) + '%';
              } else {
                clearInterval(iv);
                bar.style.width = '100%';
                done('fatto', 'ok');
                if (name) play(name);
                load();
                setTimeout(() => { prog.hidden = true; }, 1400);
                resolve();
              }
            } catch (e) { clearInterval(iv); resolve(); }
          }, 400);
          setTimeout(() => { clearInterval(iv); resolve(); }, 25000);
        };
        xhr.onerror = () => { done('errore di rete', 'err'); resolve(); };
        const fd = new FormData();
        fd.append('file', f);
        xhr.send(fd);
      });
    });

    await load();
  },
});
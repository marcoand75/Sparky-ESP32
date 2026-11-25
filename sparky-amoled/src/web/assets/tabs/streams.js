// The saved streams: the list of the cameras the glass can show, and the form to add
// one. Play starts the stream on the glass, not here: the robot shows it.

import App, { icon, esc } from '../app.js';

export default App.register({
  id: 'streams',
  hidden: true,  // shown inside the Streaming host
  label: 'Stream',
  icon: 'streams',
  group: 'Media',
  hint: 'Le telecamere che il vetro può mostrare',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('streams')}</span><h2>Stream salvati</h2>
          <span class="h-actions"><span class="small muted" id="streamCount"></span></span>
        </div>
        <div class="panel-b">
          <div class="list" id="streamList"></div>
          <p class="small muted" style="margin-top:12px">Play avvia lo stream <b>sul vetro del robot</b> (pagina Camera): qui aggiungi, modifichi e cancelli; sul dispositivo trovi solo l'elenco da far partire.</p>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('plus')}</span><h2 id="streamFormTitle">Nuovo stream</h2>
          <span class="h-actions"><button class="sm ghost" id="btnStreamReset">Pulisci</button></span>
        </div>
        <div class="panel-b">
          <div class="rows">
            <div class="row stack">
              <span class="r-label">Nome</span>
              <input id="stName" type="text" placeholder="Camera">
            </div>
            <div class="row stack">
              <span class="r-label">URL <small>per esempio http://192.168.100.68:8080/stream.mjpg</small></span>
              <input id="stUrl" type="text" placeholder="http://...">
            </div>
            <div class="row stack">
              <span class="r-label">Utente <small>opzionale</small></span>
              <input id="stUser" type="text" placeholder="utente" autocomplete="off">
            </div>
            <div class="row stack">
              <span class="r-label">Password <small>opzionale</small></span>
              <input id="stPass" type="password" placeholder="password" autocomplete="off">
            </div>
            <div class="row">
              <span class="r-label">Mantieni la password esistente</span>
              <label class="switch"><input id="stKeepPass" type="checkbox"><i></i></label>
            </div>
          </div>
          <div class="btns" style="margin-top:12px">
            <button class="primary" id="btnStreamSave">Salva</button>
          </div>
          <div class="msg" id="streamMsg"></div>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const list = $id('streamList');
    const msg = $id('streamMsg');
    let edit = -1;
    let rows = [];

    const say = (text, kind) => {
      msg.className = 'msg' + (kind ? ' ' + kind : '');
      msg.textContent = text || '';
    };

    const load = async () => {
      list.innerHTML = '<p class="muted">carico...</p>';
      try {
        const d = await App.get('/api/streams');
        rows = d.streams || [];
      } catch (e) {
        list.innerHTML = `<p class="muted">errore di rete</p>`;
        return;
      }
      $id('streamCount').textContent = rows.length + ' salvati';
      list.innerHTML = '';
      if (!rows.length) { list.innerHTML = '<p class="muted">nessuno stream: aggiungine uno qui sotto</p>'; return; }
      rows.forEach((x, i) => {
        const row = document.createElement('div');
        row.className = 'item';
        const label = document.createElement('span');
        label.className = 'nm';
        const host = (x.url || '').replace(/^https?:\/\//, '').split('/')[0];
        label.innerHTML = `<b>${esc(x.name || 'camera')}</b> <span class="meta">${esc(host)}</span>`;
        const btns = document.createElement('span');
        btns.className = 'btns';
        const btnPlay = document.createElement('button');
        btnPlay.className = 'sm';
        btnPlay.textContent = 'Play';
        btnPlay.addEventListener('click', () => play(i));
        const ed = document.createElement('button');
        ed.className = 'sm';
        ed.textContent = 'Modifica';
        ed.addEventListener('click', () => editRow(i));
        const del = document.createElement('button');
        del.className = 'sm danger';
        del.textContent = 'Elimina';
        del.addEventListener('click', () => remove(i));
        btns.append(btnPlay, ed, del);
        row.append(label, btns);
        list.appendChild(row);
      });
    };

    const editRow = (i) => {
      const x = rows[i];
      if (!x) return;
      edit = i;
      $id('stName').value = x.name || '';
      $id('stUrl').value = x.url || '';
      $id('stUser').value = x.user || '';
      $id('stPass').value = '';
      $id('stKeepPass').checked = !!x.hasPassword;
      $id('streamFormTitle').textContent = 'Modifica stream';
    };

    const reset = () => {
      edit = -1;
      $id('stName').value = '';
      $id('stUrl').value = '';
      $id('stUser').value = '';
      $id('stPass').value = '';
      $id('stKeepPass').checked = false;
      $id('streamFormTitle').textContent = 'Nuovo stream';
    };

    const save = async () => {
      const name = $id('stName').value.trim();
      const url = $id('stUrl').value.trim();
      if (!url) { say('serve un URL', 'err'); return; }
      say('salvo...');
      try {
        const r = await App.post('/api/streams/save', {
          index: edit,
          name: name || 'camera',
          url,
          user: $id('stUser').value.trim(),
          pass: $id('stPass').value,
          keepPassword: $id('stKeepPass').checked,
        });
        if (!r.ok) { say('errore: ' + (r.error || '?'), 'err'); return; }
        say('salvato', 'ok');
        reset();
        load();
      } catch (e) { say('errore di rete', 'err'); }
    };

    const remove = async (i) => {
      if (!confirm('Eliminare questo stream?')) return;
      try {
        const r = await App.post('/api/streams/delete', { index: i });
        if (r.ok) { if (edit === i) reset(); load(); }
      } catch (e) { /* nothing */ }
    };

    const play = async (i) => {
      try {
        await App.post('/api/stream/play?i=' + i);
        App.toast('Stream avviato sul vetro', 'ok');
      } catch (e) { App.toast('errore: ' + e.message, 'err'); }
    };

    $id('btnStreamReset').addEventListener('click', reset);
    $id('btnStreamSave').addEventListener('click', save);

    await load();
  },
});
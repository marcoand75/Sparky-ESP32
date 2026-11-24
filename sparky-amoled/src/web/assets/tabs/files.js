// The SD card: browse it, upload a file, make a folder, move and rename things.
// The paths are relative to the root of the card.

import App, { icon, esc, bytes } from '../app.js';

export default App.register({
  id: 'files',
  label: 'File',
  icon: 'files',
  group: 'Sistema',
  hint: 'La scheda SD: sfoglia, carica, sposta, rinomina',

  render() {
    return `
    <section class="panel">
      <div class="panel-h">
        <span class="h-icon">${icon('folder')}</span><h2>Scheda SD</h2>
        <span class="h-actions">
          <button class="sm" id="btnUp">Su</button>
          <button class="sm" id="btnRoot">Radice</button>
          <button class="sm" id="btnMkdir">Nuova cartella</button>
        </span>
      </div>
      <div class="panel-b">
        <div class="row">
          <span class="r-label mono" id="fsPathLbl">/</span>
          <span class="r-value small muted">scheda montata in /sdcard</span>
        </div>
        <div class="list" id="fsList" style="margin-top:8px"></div>
        <div class="btns" style="margin-top:14px">
          <label class="btn-like">
            <input id="fsFile" type="file" hidden>
            <button class="primary" id="btnUpload">Carica qui</button>
          </label>
        </div>
        <div class="msg" id="fsMsg"></div>
      </div>
    </section>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const list = $id('fsList');
    const msg = $id('fsMsg');
    let path = App.state.fsPath || '/sparky';

    const say = (text, kind) => {
      msg.className = 'msg' + (kind ? ' ' + kind : '');
      msg.textContent = text || '';
    };

    const load = async (p) => {
      if (p) path = p;
      App.state.fsPath = path;
      $id('fsPathLbl').textContent = path;
      list.innerHTML = '<p class="muted">carico...</p>';
      say('');
      try {
        const d = await App.get('/api/fs/list?path=' + encodeURIComponent(path));
        if (!Array.isArray(d)) {
          list.innerHTML = `<p class="muted">${esc((d && d.error) || 'errore')}</p>`;
          return;
        }
        if (!d.length) {
          list.innerHTML = '<p class="muted">Cartella vuota.</p>';
          return;
        }
        list.innerHTML = '';
        for (const e of d) {
          const p2 = path + (path === '/' ? '' : '/') + e.name;
          const row = document.createElement('div');
          row.className = 'item';
          row.setAttribute('draggable', 'true');

          // the name: a folder is opened, a file is downloaded
          const nm = document.createElement('span');
          nm.className = 'nm';
          if (e.dir) {
            const a = document.createElement('a');
            a.href = '#' + p2;
            a.textContent = '📁 ' + e.name;
            a.addEventListener('click', (ev) => { ev.preventDefault(); load(p2); });
            nm.appendChild(a);
          } else {
            const a = document.createElement('a');
            a.href = '/api/fs/download?path=' + encodeURIComponent(p2);
            a.textContent = '📄 ' + e.name;
            nm.appendChild(a);
          }
          row.appendChild(nm);

          const meta = document.createElement('span');
          meta.className = 'meta';
          meta.textContent = e.dir ? 'cartella' : bytes(e.size);
          row.appendChild(meta);
          row.appendChild(buttons(p2, e));

          // drag a file onto a folder to move it there
          if (e.dir) {
            row.addEventListener('dragover', (ev) => ev.preventDefault());
            row.addEventListener('drop', async (ev) => {
              ev.preventDefault();
              const src = ev.dataTransfer.getData('text/plain');
              if (!src || src === p2) return;
              await move(src, p2 + '/' + src.split('/').pop());
            });
          }
          row.addEventListener('dragstart', (ev) => ev.dataTransfer.setData('text/plain', p2));
          list.appendChild(row);
        }
      } catch (e) {
        list.innerHTML = `<p class="muted">errore: ${esc(e.message)}</p>`;
      }
    };

    const buttons = (p, e) => {
      const btns = document.createElement('span');
      btns.className = 'btns';
      const mv = document.createElement('button');
      mv.className = 'sm';
      mv.textContent = 'Sposta';
      mv.addEventListener('click', () => moveTo(p));
      const rn = document.createElement('button');
      rn.className = 'sm';
      rn.textContent = 'Rinomina';
      rn.addEventListener('click', () => rename(p));
      const del = document.createElement('button');
      del.className = 'sm danger';
      del.textContent = 'Elimina';
      del.addEventListener('click', () => remove(p));
      btns.append(mv, rn, del);
      return btns;
    };

    const move = async (src, dest) => {
      try {
        const r = await App.post('/api/fs/rename', { path: src, newPath: dest });
        if (!r || !r.ok) { say('spostamento non riuscito', 'err'); return; }
        say('spostato', 'ok');
        load();
      } catch (e) { say('errore: ' + e.message, 'err'); }
    };

    const moveTo = async (p) => {
      const name = p.split('/').pop();
      const dest = prompt('Sposta "' + name + '" nella cartella (es. /music):', App.state.fsPath || '/');
      if (!dest) return;
      const np = dest.replace(/\/$/, '') + '/' + name;
      await move(p, np);
    };

    const rename = async (p) => {
      const np = prompt('Rinomina / sposta (percorso completo):', p);
      if (!np || np === p) return;
      await move(p, np);
    };

    const remove = async (p) => {
      if (!confirm('Eliminare ' + p + '?')) return;
      try {
        await App.post('/api/fs/delete', { path: p });
        load();
      } catch (e) { say('errore: ' + e.message, 'err'); }
    };

    $id('btnUp').addEventListener('click', () => {
      if (path === '/') return;
      const parts = path.split('/');
      parts.pop();
      load(parts.join('/') || '/');
    });
    $id('btnRoot').addEventListener('click', () => load('/'));
    $id('btnMkdir').addEventListener('click', async () => {
      const n = prompt('Nome della cartella');
      if (!n) return;
      const p = (App.state.fsPath === '/' ? '' : App.state.fsPath) + '/' + n;
      try {
        await App.post('/api/fs/mkdir', { path: p });
        load();
      } catch (e) { say('errore: ' + e.message, 'err'); }
    });
    $id('btnUpload').addEventListener('click', () => $id('fsFile').click());
    $id('fsFile').addEventListener('change', async (ev) => {
      const f = ev.target.files[0];
      if (!f) return;
      say('carico ' + f.name + '...');
      const fd = new FormData();
      fd.append('file', f);
      try {
        const r = await fetch('/api/fs/upload?path=' + encodeURIComponent(App.state.fsPath || '/'), {
          method: 'POST',
          body: fd,
        });
        const d = await r.json();
        if (!d.ok) { say('errore: ' + (d.error || '?'), 'err'); return; }
        say('caricato', 'ok');
        App.flash();
        load();
      } catch (e) { say('errore: ' + e.message, 'err'); }
      ev.target.value = '';
    });

    await load();
  },
});
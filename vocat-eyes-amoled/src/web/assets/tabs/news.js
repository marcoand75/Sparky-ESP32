// The news: the RSS/Atom sources saved on the device, one per line as "Name | URL".
// They are the same the glass shows on its News page.

import App, { icon } from '../app.js';

export default App.register({
  id: 'news',
  label: 'News',
  icon: 'news',
  group: 'Media',
  hint: 'Le sorgenti dei titoli, una per riga',

  render() {
    return `
    <section class="panel">
      <div class="panel-h"><span class="h-icon">${icon('news')}</span><h2>Sorgenti</h2>
        <span class="h-actions">
          <button class="sm" id="btnReload">Ricarica</button>
          <button class="sm primary" id="btnSave">Salva</button>
          <button class="sm" id="btnPreview">Anteprima</button>
        </span>
      </div>
      <div class="panel-b">
        <p class="small muted" style="margin-top:0">Una per riga, formato <code>Nome | URL</code> (RSS o Atom). Le stesse che il robot mostra sul vetro.</p>
        <textarea id="newsText" spellcheck="false" rows="8"></textarea>
        <div class="msg" id="newsMsg"></div>
        <pre id="newsPreview" class="muted" style="white-space:pre-wrap;margin:10px 0 0;max-height:320px;overflow:auto"></pre>
      </div>
    </section>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const ta = $id('newsText');
    const msg = $id('newsMsg');
    const out = $id('newsPreview');

    const say = (text, kind) => {
      msg.className = 'msg' + (kind ? ' ' + kind : '');
      msg.textContent = text || '';
    };

    const load = async () => {
      try {
        const d = await App.get('/api/news/sources');
        ta.value = (d.feeds || []).map((f) => (f.name || '') + ' | ' + (f.url || '')).join('\n');
        say('');
      } catch (e) { say('errore: ' + e.message, 'err'); }
    };

    const save = async () => {
      const feeds = ta.value.split('\n').map((s) => s.trim()).filter(Boolean).map((l) => {
        const i = l.indexOf('|');
        return i < 0 ? { name: l, url: '' } : { name: l.slice(0, i).trim(), url: l.slice(i + 1).trim() };
      }).filter((f) => f.url);
      say('salvo...');
      try {
        const d = await App.post('/api/news/sources', { feeds });
        say(d.ok ? ('salvato: ' + feeds.length + ' sorgenti') : ('errore: ' + (d.error || '?')), d.ok ? 'ok' : 'err');
        if (d.ok) { App.flash(); preview(); }
      } catch (e) { say('errore di rete', 'err'); }
    };

    const preview = async () => {
      out.textContent = 'carico...';
      let d = null;
      try {
        d = await App.get('/api/news');
        if (d.loading) {
          await new Promise((r) => setTimeout(r, 2500));
          d = await App.get('/api/news');
        }
      } catch (e) { out.textContent = 'errore di rete'; return; }
      if (d.loading) { out.textContent = 'ancora in caricamento...'; return; }
      const items = d.items || [];
      out.textContent = (d.error ? ('errore: ' + d.error + '\n') : '')
        + (items.length ? items.map((x, i) => (i + 1) + '. [' + x.s + '] ' + x.t).join('\n') : 'nessun titolo');
    };

    $id('btnReload').addEventListener('click', load);
    $id('btnSave').addEventListener('click', save);
    $id('btnPreview').addEventListener('click', preview);

    await load();
  },
});
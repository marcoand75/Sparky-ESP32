// The assistants: the built-in Google Gemini (only the API key, typed by hand) and
// the custom profiles (a unified URL for chat, TTS, STT and the voice chat).

import App, { icon, esc } from '../app.js';

export default App.register({
  id: 'assistant',
  label: 'Assistente',
  icon: 'assistant',
  group: 'Robot',
  hint: 'Chi risponde: Gemini o un profilo con un solo URL',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('assistant')}</span><h2>Google Gemini</h2>
          <span class="h-actions"><span class="pill" id="asGemStatus">—</span></span>
        </div>
        <div class="panel-b">
          <p class="small muted" style="margin-top:0">Integrato nel firmware: basta la chiave API, il resto lo fa il robot. È l'assistente di default quando è l'unico con la chiave.</p>
          <div class="rows">
            <div class="row stack">
              <span class="r-label">Chiave API <small>lasciare vuoto per non cambiarla</small></span>
              <input id="asGemKey" type="password" placeholder="AIza..." autocomplete="off">
            </div>
          </div>
          <div class="btns" style="margin-top:12px">
            <button class="primary" id="btnGemSave">Salva chiave</button>
            <button id="btnGemVerify">Verifica</button>
            <button id="btnGemStart">Avvia</button>
            <button id="btnGemStop">Ferma</button>
          </div>
          <div class="msg" id="asGemMsg"></div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('settings')}</span><h2>Profili</h2>
          <span class="h-actions"><span class="pill" id="asActive">—</span><button class="sm" id="btnNewProfile">Nuovo</button></span>
        </div>
        <div class="panel-b">
          <div class="list" id="asProfiles"><p class="muted">carico...</p></div>
          <p class="small muted" style="margin:12px 0 0">Un solo URL per profilo: il firmware usa <code>/v1/chat/completions</code> per la chat, <code>/generate</code> per la voce, <code>/transcribe</code> per lo STT e <code>/v1/voice/chat</code> per la chat vocale.</p>
        </div>
      </section>

      <section class="panel span-2" id="asForm">
        <div class="panel-h"><span class="h-icon">${icon('tools')}</span><h2 id="asFormTitle">Profilo</h2>
          <span class="h-actions"><button class="sm" id="btnProfileClear">Pulisci</button></span>
        </div>
        <div class="panel-b">
          <div class="grid">
            <div class="row stack">
              <span class="r-label">Nome</span>
              <input id="asName" type="text" maxlength="24" placeholder="Casa">
            </div>
            <div class="row stack">
              <span class="r-label">URL del server</span>
              <input id="asChatUrl" type="text" placeholder="http://192.168.100.68:17500">
            </div>
            <div class="row stack">
              <span class="r-label">Chiave API <small>opzionale</small></span>
              <input id="asChatKey" type="password" autocomplete="off">
            </div>
            <div class="row stack">
              <span class="r-label">Modello LLM</span>
              <select id="asModel"></select>
            </div>
            <div class="row stack">
              <span class="r-label">Modello STT</span>
              <select id="asSttModel"></select>
            </div>
            <div class="row stack">
              <span class="r-label">Voce TTS</span>
              <select id="asTtsModel"></select>
            </div>
          </div>
          <div class="btns" style="margin-top:12px">
            <button class="primary" id="btnProfileSave">Salva profilo</button>
            <button id="btnProfileVerify">Verifica</button>
            <button id="btnLoadModels">Carica modelli</button>
            <button id="btnLoadVoices">Carica voci</button>
            <button id="btnLoadStt">Carica STT</button>
          </div>
          <div class="msg" id="asMsg"></div>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const msg = $id('asMsg');
    const gemMsg = $id('asGemMsg');
    let data = null;
    let editId = null;

    const say = (el, text, kind) => {
      if (!el) return;
      el.className = 'msg' + (kind ? ' ' + kind : '');
      el.textContent = text || '';
    };

    const load = async () => {
      try {
        data = await App.get('/api/assistant');
      } catch (e) {
        say(msg, 'errore: ' + e.message, 'err');
        return;
      }
      const st = $id('asGemStatus');
      if (st) {
        const txt = data.geminiConnected ? 'connesso' : (data.geminiActive ? 'attivo' : 'inattivo');
        st.textContent = txt;
        st.className = 'pill ' + (data.geminiConnected ? 'on' : (data.geminiActive ? '' : 'off'));
      }
      const box = $id('asProfiles');
      if (!box) return;
      box.innerHTML = '';
      const all = [{ id: 'gemini', name: 'Google Gemini', active: !data.activeId || data.activeId === 'gemini', builtin: true }]
        // The profiles in NVS carry no "active": the active one is the one whose id
        // matches activeId. Without this line no profile ever showed "in uso".
        .concat((data.profiles || []).map((p) => ({ ...p, active: p.id === data.activeId })));
      const ap = $id('asActive');
      if (ap) {
        const act = all.find((p) => p.active);
        // Two nodes: the label is translated by the dictionary, the name is data.
        ap.innerHTML = '<span>in uso:</span> <b></b>';
        ap.querySelector('b').textContent = act ? act.name : 'nessuno';
        ap.className = 'pill' + (act ? '' : ' off');
        ap.title = 'Profilo che il robot usa per la chat vocale e il testo';
      }
      for (const p of all) {
        const row = document.createElement('div');
        row.className = 'item';
        const nm = document.createElement('span');
        nm.className = 'nm';
        nm.textContent = p.name;
        if (p.active) nm.style.color = 'var(--teal)';
        const btns = document.createElement('span');
        btns.className = 'btns';
        if (p.active) {
          // Its own span so the dictionary translates the words, not the name.
          const bd = document.createElement('span');
          bd.className = 'pill';
          bd.style.marginLeft = '6px';
          bd.textContent = 'IN USO';
          nm.appendChild(bd);
        }
        if (!p.builtin) {
          const ed = document.createElement('button');
          ed.className = 'sm';
          ed.textContent = 'Modifica';
          ed.addEventListener('click', () => edit(p));
          const del = document.createElement('button');
          del.className = 'sm danger';
          del.textContent = 'Elimina';
          del.addEventListener('click', () => del2(p.id));
          btns.append(ed, del);
        }
        if (!p.active) {
          // NOT "use": that name is taken below by the click handler itself.
          const useBtn = document.createElement('button');
          useBtn.className = 'sm';
          useBtn.textContent = 'Usa';
          useBtn.addEventListener('click', () => use(p.id));
          btns.appendChild(useBtn);
        }
        row.append(nm, btns);
        box.appendChild(row);
      }
    };

    const setSel = (id, values) => {
      const s = $id(id);
      if (!s) return;
      const cur = s.dataset.cur || '';
      s.innerHTML = '';
      if (!values.length) {
        const o = document.createElement('option');
        o.value = '';
        o.textContent = '(nessuno)';
        s.appendChild(o);
        return;
      }
      for (const v of values) {
        const o = document.createElement('option');
        o.value = v;
        o.textContent = v;
        if (v === cur) o.selected = true;
        s.appendChild(o);
      }
      s.dataset.cur = cur;
    };

    const form = () => ({
      id: editId || ('p' + Date.now()),
      name: $id('asName').value,
      chatUrl: $id('asChatUrl').value,
      chatKey: $id('asChatKey').value,
      model: $id('asModel').value,
      sttUrl: '',
      sttModel: $id('asSttModel').value,
      ttsUrl: '',
      ttsModel: $id('asTtsModel').value,
    });

    const clearForm = () => {
      editId = null;
      $id('asName').value = '';
      $id('asChatUrl').value = '';
      $id('asChatKey').value = '';
      setSel('asSttModel', []);
      setSel('asTtsModel', []);
      setSel('asModel', []);
      say($id('asFormTitle'), 'Nuovo profilo');
    };

    const edit = (p) => {
      editId = p.id;
      $id('asName').value = p.name || '';
      $id('asChatUrl').value = p.chatUrl || '';
      $id('asChatKey').value = p.chatKey || '';
      setSel('asSttModel', p.sttModel ? [p.sttModel] : []);
      setSel('asTtsModel', p.ttsModel ? [p.ttsModel] : []);
      setSel('asModel', p.model ? [p.model] : []);
      $id('asFormTitle').textContent = 'Modifica ' + (p.name || '');
      $id('asForm').scrollIntoView({ behavior: 'smooth', block: 'nearest' });
    };

    const del2 = async (id) => {
      if (!confirm('Eliminare questo profilo?')) return;
      const list = ((data && data.profiles) || []).filter((x) => x.id !== id);
      await App.post('/api/assistant', { profiles: list });
      load();
    };

    const use = async (id) => {
      try {
        await App.post('/api/assistant', { activeId: id });
        const p = ((data && data.profiles) || []).find((x) => x.id === id);
        App.toast('in uso: ' + (p ? p.name : id), 'ok');
      } catch (e) {
        App.toast('errore: ' + e.message, 'err');
      }
      load();
    };

    const vb = async (base, what) => {
      base = (base || '').trim();
      if (!base) { App.toast('URL del server mancante', 'err'); return null; }
      try {
        return await App.post('/api/assistant/voicebox', { base, what });
      } catch (e) {
        App.toast('errore: ' + e.message, 'err');
        return null;
      }
    };

    // ---- the Gemini card ----
    $id('btnGemSave').addEventListener('click', async () => {
      const k = $id('asGemKey').value;
      if (!k) { say(gemMsg, 'scrivi la chiave', 'err'); return; }
      try {
        await App.post('/api/assistant', { geminiKey: k });
        $id('asGemKey').value = '';
        say(gemMsg, 'chiave salvata', 'ok');
        App.flash();
        load();
      } catch (e) { say(gemMsg, 'errore: ' + e.message, 'err'); }
    });

    $id('btnGemVerify').addEventListener('click', async () => {
      const k = $id('asGemKey').value;
      say(gemMsg, 'verifico...');
      try {
        const r = await App.post('/api/assistant/verify', {
          url: 'https://generativelanguage.googleapis.com/v1beta',
          key: k || (data && data.geminiKey) || '',
        });
        say(gemMsg, 'Gemini: ' + (r.ok ? 'OK' : 'FAIL') + ' (HTTP ' + r.code + ')', r.ok ? 'ok' : 'err');
      } catch (e) { say(gemMsg, 'errore: ' + e.message, 'err'); }
    });

    $id('btnGemStart').addEventListener('click', async () => {
      try { await App.post('/api/assistant/start'); App.flash(); load(); } catch (e) { say(gemMsg, e.message, 'err'); }
    });
    $id('btnGemStop').addEventListener('click', async () => {
      try { await App.post('/api/assistant/stop'); App.flash(); load(); } catch (e) { say(gemMsg, e.message, 'err'); }
    });

    // ---- the profiles ----
    $id('btnNewProfile').addEventListener('click', clearForm);
    $id('btnProfileClear').addEventListener('click', clearForm);

    $id('btnProfileSave').addEventListener('click', async () => {
      const p = form();
      const list = ((data && data.profiles) || []).slice();
      const i = list.findIndex((x) => x.id === p.id);
      if (i >= 0) list[i] = p;
      else list.push(p);
      try {
        await App.post('/api/assistant', { profiles: list });
        clearForm();
        say(msg, 'profilo salvato', 'ok');
        App.flash();
        load();
      } catch (e) { say(msg, 'errore: ' + e.message, 'err'); }
    });

    $id('btnProfileVerify').addEventListener('click', async () => {
      const p = form();
      say(msg, 'verifico...');
      try {
        const r = await App.post('/api/assistant/verify', { url: p.chatUrl, key: p.chatKey });
        say(msg, 'Chat: ' + (r.ok ? 'OK' : 'FAIL') + ' (HTTP ' + r.code + ')', r.ok ? 'ok' : 'err');
      } catch (e) { say(msg, 'errore: ' + e.message, 'err'); }
    });

    $id('btnLoadModels').addEventListener('click', async () => {
      const url = $id('asChatUrl').value;
      const key = $id('asChatKey').value;
      if (!url) { App.toast('Prima scrivi l\'URL del server', 'err'); return; }
      try {
        const r = await App.post('/api/assistant/models', { url, key });
        const list = Array.isArray(r) ? r : [];
        setSel('asModel', list);
        if (!list.length) App.toast('Nessun modello restituito', 'err');
      } catch (e) { App.toast('errore: ' + e.message, 'err'); }
    });

    $id('btnLoadVoices').addEventListener('click', async () => {
      const r = await vb($id('asChatUrl').value, 'profiles');
      let list = (r && Array.isArray(r)) ? r : [];
      if (!list.length) list = ['default', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '10'].map((v) => ({ id: v, name: v }));
      setSel('asTtsModel', list.map((v) => v.id || v.name));
    });

    $id('btnLoadStt').addEventListener('click', async () => {
      const r = await vb($id('asChatUrl').value, 'models');
      const arr = (r && Array.isArray(r.data)) ? r.data : ((Array.isArray(r)) ? r : []);
      setSel('asSttModel', arr.map((m) => String(m.id || m.name || '')).filter(Boolean));
    });

    await load();
  },
});
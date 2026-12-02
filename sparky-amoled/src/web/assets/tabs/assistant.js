// The assistants: the built-in Google Gemini (only the API key, typed by hand) and
// the custom profiles (a unified URL for chat, TTS, STT and the voice chat).

import App, { icon, esc } from '../app.js';

export default App.register({
  id: 'assistant',
  hidden: true,  // shown inside the Chat host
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
          <div class="subnav" role="tablist" style="margin-bottom:10px">
            <button class="subtab" id="asModeGemini" role="tab">Gemini</button>
            <button class="subtab" id="asModeAlts" role="tab">Profili alternativi</button>
          </div>
          <div class="list" id="asProfiles"><p class="muted">carico...</p></div>
          <p class="small muted" style="margin:12px 0 0">Un solo URL per profilo: il firmware usa <code>/v1/chat/completions</code> per la chat, <code>/generate</code> per la voce, <code>/transcribe</code> per lo STT e <code>/v1/voice/chat</code> per la chat vocale.</p>
          <p class="small muted">In modalità <b>Gemini</b> i profili alternativi non sono in uso. In modalità <b>Profili alternativi</b> il robot prova gli abilitati in ordine di priorità.</p>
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

      <section class="panel span-2" id="asDiscovery">
        <div class="panel-h"><span class="h-icon">${icon('conn')}</span><h2>Auto discovery (mDNS)</h2>
          <span class="h-actions"><span class="pill" id="asDiscoveryState">—</span><button class="sm" id="btnDiscoveryScan">Cerca ora</button></span>
        </div>
        <div class="panel-b">
          <div class="rows">
            <div class="row">
              <span class="r-label">Scoperta automatica <small>i server trovati sulla rete subentrano quando i profili salvati non rispondono</small></span>
              <label class="switch"><input id="asDiscovery" type="checkbox"><i></i></label>
            </div>
          </div>
          <div class="list" id="asDiscovered"><p class="muted">nessuna ricerca fatta</p></div>
          <p class="small muted" style="margin:12px 0 0">Il robot tiene la ricerca attiva (una query ogni 10 secondi) per i server che annunciano <code>_ailocalvoice._tcp</code> (AiLocalVoiceServer su PC o Android). Se un profilo salvato è attivo e risponde, resta quello: altrimenti subentra il server scoperto, per la chat, la voce, la trascrizione e la chat vocale.</p>
          <div class="msg" id="asDiscoveryMsg"></div>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const msg = $id('asMsg');
    const gemMsg = $id('asGemMsg');
    const discMsg = $id('asDiscoveryMsg');
    let data = null;
    let editId = null;

    const say = (el, text, kind) => {
      if (!el) return;
      el.className = 'msg' + (kind ? ' ' + kind : '');
      el.textContent = text || '';
    };

    // The servers found on the network: the name, the address and the platform.
    const renderDiscovered = (list) => {
      const box = $id('asDiscovered');
      if (!box) return;
      box.innerHTML = '';
      if (!list || !list.length) {
        const p = document.createElement('p');
        p.className = 'muted';
        p.textContent = 'nessun server trovato';
        box.appendChild(p);
        return;
      }
      for (const s of list) {
        const row = document.createElement('div');
        row.className = 'item';
        const nm = document.createElement('span');
        nm.className = 'nm';
        nm.textContent = s.name || s.host || s.ip || 'server';
        const sub = document.createElement('span');
        sub.className = 'small muted';
        sub.textContent = ` ${s.ip || ''}:${s.port || ''}`
          + (s.platform ? ` · ${s.platform}` : '')
          + (s.version ? ` ${s.version}` : '');
        nm.appendChild(sub);
        const btns = document.createElement('span');
        btns.className = 'btns';
        const use = document.createElement('button');
        use.className = 'sm';
        use.textContent = 'Usa';
        use.title = 'Crea un profilo con questo indirizzo';
        use.addEventListener('click', () => useDiscovered(s));
        btns.appendChild(use);
        row.append(nm, btns);
        box.appendChild(row);
      }
    };

    // A discovered server becomes a normal profile: the URL is the one the server
    // published, so the robot talks to it exactly as it talks to a saved profile.
    // The same base is used for the chat, the voice and the transcription: the
    // firmware picks the endpoint (/v1/chat/completions, /generate, /transcribe).
    const useDiscovered = async (s) => {
      const list = ((data && data.profiles) || []).slice();
      list.push({
        id: 'disco-' + Date.now(),
        name: s.name || 'Auto discovery',
        chatUrl: s.api || '',
        chatKey: '',
        model: '',
        sttUrl: s.api || '',
        sttModel: '',
        ttsUrl: s.api || '',
        ttsModel: '',
        enabled: true,
        prio: list.length,
      });
      try {
        await App.post('/api/assistant', { profiles: list });
        App.toast('profilo creato: ' + (s.name || s.ip), 'ok');
        load();
      } catch (e) { App.toast('errore: ' + e.message, 'err'); }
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
      // Custom profiles carry enabled (active) and prio (order). The first available in
      // prio order is used; Gemini is the alternative (the builtin row).
      const profs = (data.profiles || []).map((p, i) => ({
        ...p,
        prio: p.prio !== undefined ? p.prio : i,
        enabled: p.enabled !== false,
      }));
      const all = [{ id: 'gemini', name: 'Google Gemini', active: !data.activeId || data.activeId === 'gemini', builtin: true }]
        .concat(profs);
      const gmode = !data.activeId || data.activeId === 'gemini';
      const ap = $id('asActive');
      if (ap) {
        const nOn = profs.filter((p) => p.enabled).length;
        if (gmode) {
          ap.innerHTML = '<span>in uso:</span> <b>Gemini</b>';
          ap.className = 'pill';
        } else {
          ap.innerHTML = '<span>attivi:</span> <b></b>';
          ap.querySelector('b').textContent = nOn ? String(nOn) : 'nessuno';
          ap.className = 'pill' + (nOn ? '' : ' off');
        }
        ap.title = gmode ? 'Modalità Gemini: i profili alternativi non sono in uso'
                         : 'Profili alternativi attivi, in ordine di priorità';
      }
      const mg = $id('asModeGemini'), ma = $id('asModeAlts');
      if (mg) mg.classList.toggle('active', gmode);
      if (ma) ma.classList.toggle('active', !gmode);
      // The auto discovery: the switch and the servers found on the network.
      const dsw = $id('asDiscovery');
      if (dsw) dsw.checked = !!data.discovery;
      const dst = $id('asDiscoveryState');
      const dn = (data.discovered || []).length;
      if (dst) {
        dst.textContent = data.discovery ? (dn ? dn + ' server(i)' : 'attiva, nessun server') : 'disattivata';
        dst.className = 'pill' + (data.discovery ? (dn ? ' on' : '') : ' off');
      }
      renderDiscovered(data.discovered || []);
      const persist = async (list) => {
        try { await App.post('/api/assistant', { profiles: list }); } catch (e) { App.toast('errore: ' + e.message, 'err'); }
        load();
      };
      const move = (list, p, dir) => {
        const i = list.indexOf(p), j = i + dir;
        if (i < 0 || j < 0 || j >= list.length) return;
        [list[i], list[j]] = [list[j], list[i]];
        list.forEach((x, k) => { x.prio = k; });  // keep prio = position
        persist(list.map((x) => ({ ...x })));
      };
      for (const p of all) {
        const row = document.createElement('div');
        row.className = 'item';
        const nm = document.createElement('span');
        nm.className = 'nm';
        nm.textContent = p.name;
        const btns = document.createElement('span');
        btns.className = 'btns';
        if (p.builtin) {
          if (p.active) {
            const bd = document.createElement('span');
            bd.className = 'pill';
            bd.style.marginLeft = '6px';
            bd.textContent = 'IN USO';
            nm.appendChild(bd);
          }
          if (!p.active) {
            const useBtn = document.createElement('button');
            useBtn.className = 'sm';
            useBtn.textContent = 'Usa';
            useBtn.addEventListener('click', () => use(p.id));
            btns.appendChild(useBtn);
          }
        } else {
          if (!p.enabled) nm.style.opacity = '.55';
          const en = document.createElement('label');
          en.className = 'chk';
          en.style.marginRight = '6px';
          const cb = document.createElement('input');
          cb.type = 'checkbox';
          cb.checked = p.enabled;
          // The alternatives stay editable in Gemini mode (so you can set them up for
          // later); they are simply not used while Gemini is the active mode.
          cb.addEventListener('change', () => { p.enabled = cb.checked; persist(profs.map((x) => ({ ...x }))); });
          en.append(cb, document.createTextNode('Attivo'));
          btns.appendChild(en);
          const up = document.createElement('button');
          up.className = 'sm'; up.textContent = '↑'; up.title = 'Aumenta priorità';
          up.addEventListener('click', () => move(profs, p, -1));
          const dn = document.createElement('button');
          dn.className = 'sm'; dn.textContent = '↓'; dn.title = 'Riduci priorità';
          dn.addEventListener('click', () => move(profs, p, +1));
          const ed = document.createElement('button');
          ed.className = 'sm'; ed.textContent = 'Modifica';
          ed.addEventListener('click', () => edit(p));
          const del = document.createElement('button');
          del.className = 'sm danger'; del.textContent = 'Elimina';
          del.addEventListener('click', () => del2(p.id));
          btns.append(up, dn, ed, del);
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

    const form = () => {
      const id = editId || ('p' + Date.now());
      const ex = ((data && data.profiles) || []).find((x) => x.id === id);
      return {
        id,
        name: $id('asName').value,
        chatUrl: $id('asChatUrl').value,
        chatKey: $id('asChatKey').value,
        model: $id('asModel').value,
        sttUrl: '',
        sttModel: $id('asSttModel').value,
        ttsUrl: '',
        ttsModel: $id('asTtsModel').value,
        enabled: ex ? ex.enabled !== false : true,
        prio: ex && ex.prio !== undefined ? ex.prio : 999,
      };
    };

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

    // The mode: Gemini (the alternatives are ignored) or the enabled alternatives by
    // priority. Switching to "alts" is how Gemini is turned off.
    const setMode = async (id) => {
      try { await App.post('/api/assistant', { activeId: id }); load(); }
      catch (e) { App.toast('errore: ' + e.message, 'err'); }
    };
    if ($id('asModeGemini')) $id('asModeGemini').addEventListener('click', () => setMode('gemini'));
    if ($id('asModeAlts')) $id('asModeAlts').addEventListener('click', () => setMode('alts'));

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

    // ---- the auto discovery ----
    // The scan runs in a task of the firmware (the mDNS query blocks): the page asks for
    // it and waits for the new scan.
    const scan = async () => {
      say(discMsg, 'cerco i server sulla rete...');
      let r = null;
      try {
        r = await App.post('/api/assistant/discover');
      } catch (e) { say(discMsg, 'errore: ' + e.message, 'err'); return; }
      if (!r || !r.asked) {
        say(discMsg, 'la ricerca non parte ancora: la scoperta si avvia con il Wi-Fi, riprova tra un momento', 'err');
        return;
      }
      const before = r.lastScanMs || 0;
      for (let i = 0; i < 30; i++) {
        await new Promise((res) => setTimeout(res, 600));
        let s = null;
        try { s = await App.get('/api/assistant/discover'); } catch (e) { break; }
        if (s && (s.lastScanMs || 0) !== before) {
          renderDiscovered(s.servers || []);
          say(discMsg, s.count ? s.count + ' server(i) trovati' : 'nessun server trovato',
              s.count ? 'ok' : 'err');
          load();
          return;
        }
      }
      say(discMsg, 'la ricerca non ha risposto', 'err');
    };

    $id('btnDiscoveryScan').addEventListener('click', scan);
    $id('asDiscovery').addEventListener('change', async (ev) => {
      const on = ev.target.checked;
      try {
        await App.post('/api/assistant', { discovery: on });
        say(discMsg, on ? 'scoperta automatica attivata' : 'scoperta automatica disattivata', 'ok');
        load();
        if (on) scan();
      } catch (e) {
        say(discMsg, 'errore: ' + e.message, 'err');
        ev.target.checked = !on;
      }
    });

    await load();
  },
});
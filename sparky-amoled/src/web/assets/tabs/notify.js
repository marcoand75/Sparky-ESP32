// The notifications and the proactive iterations: one place to test the balloon (text
// and voice), to ask the robot a yes/no question and see the answer, and to set how
// often the robot speaks on its own and in which tone. It is the same door the glass
// uses (/api/notify), so what you test here is what the robot really does.

import App, { icon, esc } from '../app.js';

export default App.register({
  id: 'notify',
  hidden: true,  // shown inside the Conversazione host (Chat / Assistente / Notifiche)
  label: 'Notifiche',
  icon: 'chat',
  group: 'Robot',
  hint: 'Fumetto, voce, domande sì/no e iterazioni proattive',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('chat')}</span><h2>Prova il fumetto</h2>
          <span class="h-actions"><span class="pill" id="ntState">—</span></span>
        </div>
        <div class="panel-b">
          <div class="rows">
            <div class="row stack">
              <span class="r-label">Testo</span>
              <textarea id="ntText" rows="2" placeholder="Ciao, sono Sparky!">Ciao, sono Sparky!</textarea>
            </div>
            <label class="chk"><input type="checkbox" id="ntTts" checked> Con voce (TTS)</label>
          </div>
          <div class="btns" style="margin-top:12px">
            <button class="primary" id="ntSay">Mostra fumetto</button>
            <button id="ntAsk">Chiedi sì/no</button>
            <button id="ntCancel">Ferma</button>
          </div>

          <div class="vballoon" id="ntBalloon" hidden>
            <div class="vb-head">
              <span class="vb-eq"><i></i><i></i><i></i></span>
              <span class="vb-name">Sparky</span>
              <span class="vb-state" id="ntVbState"></span>
            </div>
            <div class="vb-text" id="ntVbText"></div>
          </div>
          <div class="msg" id="ntMsg"></div>

          <div id="ntAnswerBox" hidden style="margin-top:12px">
            <div class="small muted" style="margin-bottom:6px">Rispondi alla domanda (come il tocco sul vetro):</div>
            <div class="btns">
              <button class="primary" id="ntYes">✓ Sì</button>
              <button class="danger" id="ntNo">✗ No</button>
            </div>
          </div>
          <p class="small muted" style="margin-top:10px">Il fumetto appare sul vetro del robot; qui lo vedi in anteprima. “Chiedi sì/no” resta in attesa finché non rispondi dal vetro o da qui.</p>
        </div>
      </section>

      <div class="grid" style="gap:12px; align-content:start">
        <section class="panel">
          <div class="panel-h"><span class="h-icon">${icon('assistant')}</span><h2>Iterazioni proattive</h2></div>
          <div class="panel-b">
            <div class="rows">
              <label>Frequenza
                <select id="ntProact">
                  <option value="0">Off</option>
                  <option value="1">Bassa (~15 min)</option>
                  <option value="2">Media (~8 min)</option>
                  <option value="3">Alta (~4 min)</option>
                </select>
              </label>
              <label>Persona
                <select id="ntPersona">
                  <option value="0">Sparky</option>
                  <option value="1">Formale</option>
                  <option value="2">Semplice</option>
                </select>
              </label>
              <label class="chk"><input type="checkbox" id="ntProactTts"> Leggi i messaggi ad alta voce</label>
            </div>
            <div class="btns" style="margin-top:12px"><button id="ntProactSave">Salva iterazioni</button></div>
            <p class="small muted" style="margin-top:10px">Il robot parla da solo solo quando il vetro è libero, lo schermo è acceso e non c'è musica o conversazione: non interrompe mai.</p>
            <p class="small muted">I messaggi di sistema (Wi-Fi, batteria, errori) e la loro voce si configurano in <b>Impostazioni → Notifiche</b>.</p>
          </div>
        </section>
      </div>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const msg = $id('ntMsg');
    const say = (t, k) => { if (msg) { msg.className = 'msg' + (k ? ' ' + k : ''); msg.textContent = t || ''; } };

    // The balloon mirror (re-queried each call: the DOM is rebuilt on navigation).
    const balloonEl = () => $id('ntBalloon');
    const vbType = (text) => {
      clearInterval(App._ntTypeT);
      const el = $id('ntVbText');
      if (!el) return;
      el.textContent = '';
      let i = 0;
      App._ntTypeT = setInterval(() => {
        i += 2; el.textContent = text.slice(0, i);
        if (i >= text.length) { clearInterval(App._ntTypeT); App._ntTypeT = null; }
      }, 16);
    };
    const vbShow = (text, playing) => {
      const b = balloonEl(); if (!b) return;
      clearTimeout(App._ntHideT);
      b.hidden = false; b.classList.remove('err'); b.classList.toggle('playing', !!playing);
      const st = $id('ntVbState'); if (st) st.textContent = playing ? 'in riproduzione' : '';
      vbType(text);
    };
    const vbHide = (delay = 0) => {
      clearTimeout(App._ntHideT);
      const go = () => { const b = balloonEl(); if (b) { b.hidden = true; b.classList.remove('playing', 'err'); } };
      if (delay > 0) App._ntHideT = setTimeout(go, delay); else go();
    };

    // Send a message through the notification system and follow it to the end.
    const send = async (interactive) => {
      const text = ($id('ntText').value || 'Ciao, sono Sparky!').trim();
      const tts = $id('ntTts').checked;
      vbShow(text, true);
      say('...');
      if ($id('ntAnswerBox')) $id('ntAnswerBox').hidden = true;
      try {
        const r = await App.post('/api/notify', { text, tts, interactive: !!interactive });
        if (!r || !r.ok) { say('errore: ' + ((r && r.error) || 'invio'), 'err'); vbHide(); return; }
        if (interactive) say('in attesa di risposta (vetro o qui sotto)...');
        // Follow the message: it ends when it is no longer on the glass, or an answer arrives.
        for (let i = 0; i < 160; i++) {
          await new Promise((res) => setTimeout(res, 500));
          let n = null;
          try { n = await App.get('/api/notify'); } catch (e) { return; }
          if (n && n.response) {
            say('risposta: ' + (n.response === 1 ? 'sì' : 'no'), 'ok');
            if ($id('ntAnswerBox')) $id('ntAnswerBox').hidden = true;
            vbHide(1200);
            return;
          }
          if (n && n.interactive && $id('ntAnswerBox')) $id('ntAnswerBox').hidden = false;
          if (!n || (!n.active && !n.interactive)) {
            if (interactive) { say('nessuna risposta'); if ($id('ntAnswerBox')) $id('ntAnswerBox').hidden = true; }
            vbHide(1200);
            return;
          }
        }
      } catch (e) { say('errore di rete', 'err'); vbHide(); }
    };

    $id('ntSay').addEventListener('click', () => send(false));
    $id('ntAsk').addEventListener('click', () => send(true));
    $id('ntCancel').addEventListener('click', async () => {
      try { await App.post('/api/notify/cancel'); say('fermato'); vbHide(); if ($id('ntAnswerBox')) $id('ntAnswerBox').hidden = true; } catch (e) {}
    });
    // Answer from the page (the same as the check / cross on the glass).
    const answer = async (yes) => {
      try { await App.post('/api/notify/respond', { answer: yes }); say('risposta inviata: ' + (yes ? 'sì' : 'no'), 'ok'); if ($id('ntAnswerBox')) $id('ntAnswerBox').hidden = true; } catch (e) { say('errore: ' + e.message, 'err'); }
    };
    if ($id('ntYes')) $id('ntYes').addEventListener('click', () => answer(true));
    if ($id('ntNo')) $id('ntNo').addEventListener('click', () => answer(false));

    // The status pill: what the glass is showing right now.
    const refresh = async () => {
      try {
        const n = await App.get('/api/notify');
        const st = $id('ntState');
        if (st) {
          st.textContent = n && n.active ? 'attivo' : (n && n.queued ? n.queued + ' in coda' : 'libero');
          st.className = 'pill ' + (n && n.active ? 'on' : '');
        }
      } catch (e) {}
    };

    // The settings (proactivity + system notifications).
    try {
      const s = await App.get('/api/settings');
      if ($id('ntProact')) $id('ntProact').value = s.proact ?? 0;
      if ($id('ntPersona')) $id('ntPersona').value = s.persona ?? 0;
      if ($id('ntProactTts')) $id('ntProactTts').checked = !!s.proactTts;
    } catch (e) {}

    $id('ntProactSave').addEventListener('click', async () => {
      try {
        await App.post('/api/settings', {
          proact: Number($id('ntProact').value),
          persona: Number($id('ntPersona').value),
          proactTts: !!$id('ntProactTts').checked,
        });
        App.toast('Iterazioni salvate', 'ok', 1200);
      } catch (e) { App.toast('errore: ' + e.message, 'err'); }
    });

    refresh();
    App._ntPoll = setInterval(refresh, 2000);
  },

  unmount() {
    clearInterval(App._ntPoll);
    clearInterval(App._ntTypeT);
    clearTimeout(App._ntHideT);
    App._ntPoll = App._ntTypeT = App._ntHideT = null;
  },
});
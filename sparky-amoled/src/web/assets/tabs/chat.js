// The chat with the assistant: the request goes to the robot, which answers with the
// active profile (a custom one or Gemini), and the transcript stays here. The speaker
// button reads the answer out loud with the voice of the robot, and the microphone
// records four seconds and writes what it heard.

import App, { icon, esc } from '../app.js';

export default App.register({
  id: 'chat',
  hidden: true,  // shown inside the Chat host
  label: 'Chat',
  icon: 'chat',
  group: 'Robot',
  hint: 'Scrivi all\'assistente: risponde il robot, e lo puoi ascoltare',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('chat')}</span><h2>Conversazione</h2>
          <span class="h-actions"><button class="sm" id="btnClear">Pulisci</button></span>
        </div>
        <div class="panel-b">
          <div class="row" style="padding-top:0"><span class="r-label">Profilo attivo</span><span class="r-value" id="chatProfile">—</span></div>
          <div class="chat" id="chatLog" style="margin-top:8px"></div>
          <div class="barRow" style="margin-top:10px">
            <textarea id="chatText" rows="2" placeholder="Scrivi un messaggio..." style="flex:1 1 100%"></textarea>
          </div>
          <div class="btns" style="margin-top:8px">
            <button class="primary" id="btnSend">Invia</button>
            <button id="btnMic">Registra 4 s</button>
          </div>
          <div class="msg" id="chatMsg"></div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('volume')}</span><h2>Voce</h2></div>
        <div class="panel-b">
          <p class="small muted" style="margin-top:0">Il robot parla davvero: il testo è generato e suonato dal profilo attivo (Voicebox).</p>
          <div class="rows">
            <div class="row stack">
              <span class="r-label">Test TTS</span>
              <input id="ttsText" type="text" placeholder="Ciao, sono il robot Sparky">
            </div>
          </div>
          <div class="btns" style="margin-top:10px">
            <button class="primary" id="btnSpeak">Ascolta</button>
            <button id="btnAsk">Chiedi sì/no</button>
          </div>
          <div class="vballoon" id="vBalloon" hidden>
            <div class="vb-head">
              <span class="vb-eq"><i></i><i></i><i></i></span>
              <span class="vb-name">Sparky</span>
              <span class="vb-state" id="vbState"></span>
            </div>
            <div class="vb-text" id="vbText"></div>
          </div>
          <div class="msg" id="ttsStatus"></div>
          <p class="small muted" style="margin-top:14px">La risposta arriva in 2-10 s (TLS e modello). Il microfono registra 4 s e le trascrive.</p>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const log = $id('chatLog');
    const msg = $id('chatMsg');
    const ttsStatus = $id('ttsStatus');

    // ---- the voice balloon (notification-style): text + a "playing" indicator ----
    // The audio is the robot's own voice (the device speaks); here we mirror the glass
    // balloon: the text types out and the little equalizer moves while it talks.
    // Re-queried on each call: the tab HTML is rebuilt on navigation, so a cached node
    // could be detached — that was why the balloon never appeared.
    const balloonEl = () => $id('vBalloon');
    const vbTextEl = () => $id('vbText');
    const vbStateEl = () => $id('vbState');

    const vbType = (text) => {
      clearInterval(App._vbTypeT);
      const el = vbTextEl();
      if (!el) return;
      el.textContent = '';
      let i = 0;
      App._vbTypeT = setInterval(() => {
        i += 2;
        el.textContent = text.slice(0, i);
        if (i >= text.length) { clearInterval(App._vbTypeT); App._vbTypeT = null; }
      }, 16);
    };
    const vbShow = (text, playing) => {
      const b = balloonEl();
      if (!b) return;
      clearTimeout(App._vbHideT);
      b.hidden = false;
      b.classList.remove('err');
      b.classList.toggle('playing', !!playing);
      const st = vbStateEl();
      if (st) st.textContent = playing ? 'in riproduzione' : '';
      vbType(text);
    };
    const vbError = (text) => {
      const b = balloonEl();
      if (!b) return;
      clearTimeout(App._vbHideT);
      clearInterval(App._vbTypeT);
      b.hidden = false;
      b.classList.remove('playing');
      b.classList.add('err');
      const tx = vbTextEl(); if (tx) tx.textContent = text;
      const st = vbStateEl(); if (st) st.textContent = 'errore';
    };
    const vbHide = (delay = 0) => {
      clearTimeout(App._vbHideT);
      const go = () => { const b = balloonEl(); if (b) { b.hidden = true; b.classList.remove('playing', 'err'); } };
      if (delay > 0) App._vbHideT = setTimeout(go, delay); else go();
    };

    if (!App.state.chatLog) App.state.chatLog = [];
    const render = () => {
      log.innerHTML = '';
      if (!App.state.chatLog.length) {
        log.innerHTML = '<div class="msg-row bot"><div class="bubble">Ciao! Scrivi qualcosa e premi Invia: risponde l\'assistente attivo. La chiamata parte dal robot, quindi il vetro non si ferma.</div></div>';
        return;
      }
      for (const m of App.state.chatLog) {
        const row = document.createElement('div');
        row.className = 'msg-row ' + (m.who === 'me' ? 'me' : 'bot');
        const b = document.createElement('div');
        b.className = 'bubble';
        b.textContent = m.text;
        if (m.say) {
          const s = document.createElement('button');
          s.className = 'say';
          s.title = 'Ascolta questa risposta';
          s.textContent = '🔊';
          s.addEventListener('click', () => ttsSay(m.text));
          b.appendChild(s);
        }
        row.appendChild(b);
        log.appendChild(row);
      }
      log.scrollTop = log.scrollHeight;
    };

    const add = (who, text, say) => {
      App.state.chatLog.push({ who, text, say: !!say });
      render();
    };

    // ---- the microphone and the speaker ----
    const waitVoice = async (label) => {
      for (let i = 0; i < 130; i++) {
        await new Promise((r) => setTimeout(r, 1000));
        let s = null;
        try { s = await App.get('/api/voice/status'); } catch (e) { return null; }
        if (!s.busy) {
          ttsStatus.textContent = s.ok ? label : ('errore: ' + (s.error || '?'));
          return s;
        }
        if (i % 6 === 0) ttsStatus.textContent = 'attendo il modello...';
      }
      ttsStatus.textContent = 'timeout';
      return null;
    };

    // The voice goes through the notification system (the same door as the glass
    // balloon): the robot shows the balloon with the text and speaks it. When the
    // message is an interactive yes/no question, it resolves with the answer.
    const waitNotify = async () => {
      for (let i = 0; i < 140; i++) {
        await new Promise((r) => setTimeout(r, 500));
        let n = null;
        try { n = await App.get('/api/notify'); } catch (e) { return null; }
        if (n && n.response) return n;                       // an interactive answer arrived
        if (!n || (!n.active && !n.interactive)) return n;   // the message is over
      }
      return null;
    };
    const notifySay = async (text, interactive) => {
      vbShow(text, true);
      ttsStatus.textContent = '...';
      try {
        const r = await App.post('/api/notify', { text, tts: true, interactive: !!interactive });
        if (!r || !r.ok) { const e = (r && r.error) || 'invio'; vbError('errore: ' + e); ttsStatus.textContent = 'errore: ' + e; return; }
        const n = await waitNotify();
        if (interactive) {
          if (n && n.response) ttsStatus.textContent = 'risposta: ' + (n.response === 1 ? 'sì' : 'no');
          else ttsStatus.textContent = 'nessuna risposta';
        }
        vbHide(1200);
      } catch (e) { vbError('errore di rete'); ttsStatus.textContent = 'errore di rete'; }
    };
    const ttsSay = (text) => notifySay(text, false);

    // ---- the chat ----
    const refresh = async () => {
      try {
        const s = await App.get('/api/chat/status');
        let name = s.assistant || '-';
        try {
          const p = await App.get('/api/chat/profile');
          if (p && p.name) name = p.name;
        } catch (e) { /* keep the id */ }
        $id('chatProfile').textContent = name;
      } catch (e) { /* the device is not there */ }
    };

    const send = async () => {
      const text = $id('chatText').value.trim();
      if (!text) return;
      add('me', text);
      $id('chatText').value = '';
      add('bot', '...');
      msg.textContent = '';
      try {
        const r = await App.get('/api/chat?text=' + encodeURIComponent(text));
        if (!r || !r.ok) {
          App.state.chatLog[App.state.chatLog.length - 1].text = 'errore: ' + ((r && r.error) || 'invio rifiutato');
          render();
          return;
        }
        for (let i = 0; i < 150; i++) {
          await new Promise((res) => setTimeout(res, 700));
          let s = null;
          try { s = await App.get('/api/chat/status'); } catch (e) { return; }
          if (!s.busy) {
            const last = App.state.chatLog[App.state.chatLog.length - 1];
            last.text = s.ok ? (s.reply || '(vuota)') : ('errore: ' + (s.error || '?'));
            last.say = !!(s.ok && s.reply);
            render();
            return;
          }
        }
        App.state.chatLog[App.state.chatLog.length - 1].text = 'timeout: nessuna risposta';
        render();
      } catch (e) {
        App.state.chatLog[App.state.chatLog.length - 1].text = 'errore di rete';
        render();
      }
    };

    $id('btnSend').addEventListener('click', send);
    $id('chatText').addEventListener('keydown', (e) => {
      if (e.key === 'Enter' && !e.shiftKey) { e.preventDefault(); send(); }
    });

    $id('btnMic').addEventListener('click', async () => {
      ttsStatus.textContent = 'registro 4 s...';
      try {
        const r = await App.get('/api/voice/stt');
        if (!r || !r.ok) { ttsStatus.textContent = 'errore: ' + ((r && r.error) || '?'); return; }
        for (let i = 0; i < 20; i++) {
          await new Promise((res) => setTimeout(res, 700));
          const s = await App.get('/api/voice/status');
          if (!s.busy) {
            if (s.ok && s.stt) {
              ttsStatus.textContent = 'trascrizione pronta';
              add('me', s.stt);
              $id('chatText').value = s.stt;
              $id('chatText').focus();
            } else {
              ttsStatus.textContent = 'errore: ' + (s.error || '?');
            }
            return;
          }
          ttsStatus.textContent = 'registrazione ' + (i + 1) + '/12...';
        }
        ttsStatus.textContent = 'timeout';
      } catch (e) { ttsStatus.textContent = 'errore di rete'; }
    });

    $id('btnClear').addEventListener('click', () => {
      App.state.chatLog = [];
      vbHide();
      render();
    });

    $id('btnSpeak').addEventListener('click', () => {
      const t = ($id('ttsText').value || 'Ciao, sono il robot Sparky').trim();
      notifySay(t, false);
    });

    $id('btnAsk').addEventListener('click', () => {
      const t = ($id('ttsText').value || 'Vuoi che continui?').trim();
      notifySay(t, true);  // interactive: the robot waits for the check / cross
    });

    render();
    refresh();
    App._chatTimer = setInterval(refresh, 5000);
  },

  unmount() {
    clearInterval(App._chatTimer);
    App._chatTimer = null;
    clearInterval(App._vbTypeT);
    clearTimeout(App._vbHideT);
    App._vbTypeT = App._vbHideT = null;
  },
});
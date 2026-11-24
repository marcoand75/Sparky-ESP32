// The chat with the assistant: the request goes to the robot, which answers with the
// active profile (a custom one or Gemini), and the transcript stays here. The speaker
// button reads the answer out loud with the voice of the robot, and the microphone
// records four seconds and writes what it heard.

import App, { icon, esc } from '../app.js';

export default App.register({
  id: 'chat',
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

    const ttsSay = async (text) => {
      ttsStatus.textContent = 'genero la voce...';
      try {
        const r = await App.get('/api/voice/tts?text=' + encodeURIComponent(text));
        if (!r || !r.ok) { ttsStatus.textContent = 'errore: ' + ((r && r.error) || '?'); return; }
        await waitVoice('in riproduzione');
      } catch (e) { ttsStatus.textContent = 'errore di rete'; }
    };

    // ---- the chat ----
    const refresh = async () => {
      try {
        const s = await App.get('/api/chat/status');
        $id('chatProfile').textContent = s.assistant || '-';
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
      render();
    });

    $id('btnSpeak').addEventListener('click', async () => {
      const t = ($id('ttsText').value || 'Ciao, sono il robot Sparky').trim();
      ttsStatus.textContent = '...';
      try {
        const r = await App.get('/api/voice/tts?text=' + encodeURIComponent(t));
        if (!r || !r.ok) { ttsStatus.textContent = 'errore: ' + ((r && r.error) || 'invio'); return; }
        await waitVoice('in riproduzione');
      } catch (e) { ttsStatus.textContent = 'errore di rete'; }
    });

    render();
    refresh();
    App._chatTimer = setInterval(refresh, 5000);
  },

  unmount() {
    clearInterval(App._chatTimer);
    App._chatTimer = null;
  },
});
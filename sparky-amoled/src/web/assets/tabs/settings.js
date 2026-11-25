// The settings: the voice, the reactions, the power saving and the status bar.
// One panel per subject, so the page reads as a form and not as a wall of switches.

import App, { $, esc, icon } from '../app.js';
import { setLang } from '../i18n.js';

const VOICES = ['Puck', 'Charon', 'Kore', 'Fenrir', 'Aoede', 'Leda', 'Orus', 'Zephyr'];
const TALK_END = [10, 20, 30, 60];
const PTT_MAX = [10, 20, 30, 60];

const IDLE_DIM = [[0, 'mai'], [1, '1 min'], [2, '2 min'], [3, '5 min'], [4, '10 min'], [5, '15 min']];
const IDLE_OFF = [[0, 'mai'], [1, '5 min'], [2, '10 min'], [3, '30 min'], [4, '60 min']];
const WIFI_OFF = [[0, 'mai'], [1, '1 min'], [2, '2 min'], [5, '5 min'], [10, '10 min'], [15, '15 min'], [30, '30 min']];

const sw = (id, label, hint) => `
  <div class="row">
    <span class="r-label">${label}${hint ? `<small>${hint}</small>` : ''}</span>
    <label class="switch"><input id="${id}" type="checkbox"><i></i></label>
  </div>`;

const sel = (id, options, value) => `
  <select id="${id}">
    ${options.map((o) => {
      const v = Array.isArray(o) ? o[0] : o;
      const t = Array.isArray(o) ? o[1] : o;
      return `<option value="${esc(v)}"${String(v) === String(value) ? ' selected' : ''}>${esc(t)}</option>`;
    }).join('')}
  </select>`;

const options = (list) => list.map((v) => [v, v]);

export default App.register({
  id: 'settings',
  label: 'Impostazioni',
  icon: 'settings',
  group: 'Dispositivo',
  hint: 'La voce, le reazioni, il risparmio e la barra di stato',

  render() {
    const t = (id, label) =>
      `<button class="subtab${id === 'ui' ? ' active' : ''}" role="tab" aria-selected="${id === 'ui' ? 'true' : 'false'}" data-sub="${id}">${label}</button>`;
    // Connectivity is a sub-tab here too, so every hardware setting lives together.
    const connTab = App.tabs.find((x) => x.id === 'conn');
    const connHtml = connTab && connTab.render ? connTab.render() : '';
    return `
    <div class="subnav" role="tablist">${t('ui', 'Interfaccia')}${t('voice', 'Voce')}${t('power', 'Risparmio')}${t('notif', 'Notifiche')}${t('conn', 'Connettività')}</div>

    <div class="settings-actions">
      <button class="primary" id="btnSave">Salva</button>
      <button id="btnReload">Ricarica dal device</button>
      <span class="msg" id="setMsg"></span>
    </div>

    <div class="subpane active" role="tabpanel" data-pane="ui">
      <div class="grid cols-2">
        <section class="panel">
          <div class="panel-h"><span class="h-icon">${icon('settings')}</span><h2>Interfaccia</h2></div>
          <div class="panel-b">
            <div class="rows">
              <div class="row stack">
                <span class="r-label">Lingua della pagina</span>
                <div id="wrap-webLang">${sel('webLang', [[0, 'Italiano'], [1, 'English']], 0)}</div>
              </div>
            </div>
          </div>
        </section>

        <section class="panel">
          <div class="panel-h"><span class="h-icon">${icon('info')}</span><h2>Barra di stato</h2></div>
          <div class="panel-b">
            <div class="rows">
              ${sw('statusBattery', 'Pila', 'Cella e percentuale')}
              ${sw('statusNet', 'Rete', 'Icona Wi-Fi')}
              ${sw('statusActivity', 'Attività', 'Impulsi Wi-Fi e chip')}
              ${sw('statusPower', 'Risparmio', 'Foglia in low power')}
              ${sw('micAlways', 'Microfono sempre in home')}
            </div>
          </div>
        </section>
      </div>
    </div>

    <div class="subpane" role="tabpanel" data-pane="voice">
      <div class="grid cols-2">
        <section class="panel">
          <div class="panel-h"><span class="h-icon">${icon('assistant')}</span><h2>Voce e reazioni</h2></div>
          <div class="panel-b">
            <div class="rows">
              <div class="row stack">
                <span class="r-label">Voce</span>
                <div id="wrap-voice">${sel('voice', options(VOICES), 'Charon')}</div>
              </div>
              <div class="row stack">
                <span class="r-label">Fine conversazione dopo</span>
                <div id="wrap-talkEnd">${sel('talkEnd', TALK_END.map((s, i) => [i, s + ' s']), 0)}</div>
              </div>
              <div class="row stack">
                <span class="r-label">Durata max registrazione PTT <small>Push-to-talk: quanto registra al massimo</small></span>
                <div id="wrap-pttMax">${sel('pttMax', PTT_MAX.map((s, i) => [i, s + ' s']), 0)}</div>
              </div>
              ${sw('wake', 'Wake word (Hi ESP)')}
              ${sw('sounds', 'Suoni del viso')}
              ${sw('auto', 'Autonomo', 'Da solo: esplora, guarda, si annoia')}
              ${sw('imu', 'Reagisce al movimento (IMU)')}
              ${sw('aud', 'Reagisce al suono')}
              ${sw('csvLog', 'Log CSV su SD (eventi)')}
            </div>
          </div>
        </section>
      </div>
    </div>

    <div class="subpane" role="tabpanel" data-pane="power">
      <div class="grid cols-2">
        <section class="panel">
          <div class="panel-h"><span class="h-icon">${icon('moon')}</span><h2>Risparmio</h2></div>
          <div class="panel-b">
            <div class="rows">
              <div class="row stack">
                <span class="r-label">Riposo <small>CPU 80 MHz, vetro più scuro</small></span>
                <div id="wrap-idleDim">${sel('idleDim', IDLE_DIM, 0)}</div>
              </div>
              <div class="row stack">
                <span class="r-label">Schermo spento dopo</span>
                <div id="wrap-idleOff">${sel('idleOff', IDLE_OFF, 0)}</div>
              </div>
              ${sw('eco', 'Modalità eco', '15 fps invece di 30')}
              ${sw('wifiSleep', 'Wi-Fi modem sleep', 'Meno consumo, più latenza')}
              <div class="row stack">
                <span class="r-label">Spegni Wi-Fi a schermo spento <small>per non consumare; la radio torna con lo schermo</small></span>
                <div id="wrap-wifiOff">${sel('wifiOff', WIFI_OFF, 0)}</div>
              </div>
            </div>
          </div>
        </section>
      </div>
    </div>

    <div class="subpane" role="tabpanel" data-pane="notif">
      <div class="grid cols-2">
        <section class="panel" id="asNotify">
          <div class="panel-h"><span class="h-icon">${icon('assistant')}</span><h2>Notifiche</h2></div>
          <div class="panel-b">
            <div class="rows">
              ${sw('notifySys', 'Messaggi di sistema', 'Wi-Fi, batteria, errori')}
              ${sw('notifyTts', 'Voce delle notifiche', 'TTS dal server, se attivo')}
            </div>
            <div class="btns" style="margin-top:10px">
              <label><input type="checkbox" class="chk" id="nmNet" value="1"> Rete</label>
              <label><input type="checkbox" class="chk" id="nmPower" value="2"> Batteria</label>
              <label><input type="checkbox" class="chk" id="nmError" value="4"> Errori</label>
              <label><input type="checkbox" class="chk" id="nmInfo" value="8"> Info</label>
              <button class="primary" id="btnNotifyTest">Invia prova</button>
            </div>
            <div class="msg" id="nmMsg"></div>
          </div>
        </section>
      </div>
    </div>

    <div class="subpane" role="tabpanel" data-pane="conn">${connHtml}</div>
    `;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const msg = $id('setMsg');

    // Sub-tabs: show one group of panels at a time. The panels stay in the DOM (only
    // hidden), so every handler below keeps finding its element by id.
    const activate = (sid) => {
      root.querySelectorAll('.subtab').forEach((b) => {
        const on = b.dataset.sub === sid;
        b.classList.toggle('active', on);
        b.setAttribute('aria-selected', on ? 'true' : 'false');
      });
      root.querySelectorAll('.subpane').forEach((p) => p.classList.toggle('active', p.dataset.pane === sid));
      // Connectivity is a full sub-tab module: mount it once, inside its pane.
      if (sid === 'conn') {
        const ct = App.tabs.find((x) => x.id === 'conn');
        const pane = root.querySelector('.subpane[data-pane="conn"]');
        if (ct && ct.mount && pane && !pane._mounted) {
          pane._mounted = true;
          try { ct.mount(pane); } catch (e) { console.error(e); }
        }
      }
    };
    root.querySelectorAll('.subtab').forEach((b) => b.addEventListener('click', () => activate(b.dataset.sub)));

    const fill = (d) => {
      if (!d) return;
      const set = (id, v) => { const e = $id(id); if (e && v !== undefined && v !== null) e.value = String(v); };
      const chk = (id, v) => { const e = $id(id); if (e) e.checked = !!v; };
      set('voice', d.voice);
      set('talkEnd', d.talkEnd);
      set('pttMax', d.pttMax);
      chk('wake', d.wakeWord);
      chk('sounds', d.sounds);
      chk('auto', d.autonomous);
      chk('imu', d.imuEnabled);
      chk('aud', d.audioEnabled);
      chk('csvLog', d.csvLog);
      set('idleDim', d.idleDim);
      set('idleOff', d.idleOff);
      set('wifiOff', d.wifiOff);
      chk('eco', d.eco);
      chk('wifiSleep', d.wifiSleep);
      chk('statusBattery', d.statusBattery);
      chk('statusNet', d.statusNet);
      chk('statusActivity', d.statusActivity);
      chk('statusPower', d.statusPower);
      chk('micAlways', d.micAlways);
      set('webLang', d.webLang);  // the page language (independent from the glass)
      chk('notifySys', d.notifySys);
      chk('notifyTts', d.notifyTts);
      const m = (d.notifyMask === undefined || d.notifyMask === null) ? 15 : d.notifyMask;
      if ($id('nmNet')) $id('nmNet').checked = !!(m & 1);
      if ($id('nmPower')) $id('nmPower').checked = !!(m & 2);
      if ($id('nmError')) $id('nmError').checked = !!(m & 4);
      if ($id('nmInfo')) $id('nmInfo').checked = !!(m & 8);
    };

    try {
      const d = await App.get('/api/settings');
      App.state.settings = d;
      fill(d);
    } catch (e) {
      msg.className = 'msg err';
      msg.textContent = 'errore: ' + e.message;
      return;
    }

    const collect = () => ({
      voice: $id('voice').value,
      wakeWord: $id('wake').checked,
      sounds: $id('sounds').checked,
      autonomous: $id('auto').checked,
      talkEnd: Number($id('talkEnd').value),
      pttMax: Number($id('pttMax').value),
      imuEnabled: $id('imu').checked,
      audioEnabled: $id('aud').checked,
      csvLog: $id('csvLog').checked,
      idleDim: Number($id('idleDim').value),
      idleOff: Number($id('idleOff').value),
      wifiOff: Number($id('wifiOff').value),
      eco: $id('eco').checked,
      wifiSleep: $id('wifiSleep').checked,
      statusBattery: $id('statusBattery').checked,
      statusNet: $id('statusNet').checked,
      statusActivity: $id('statusActivity').checked,
      statusPower: $id('statusPower').checked,
      micAlways: $id('micAlways').checked,
      webLang: Number($id('webLang').value),
      notifySys: $id('notifySys') ? $id('notifySys').checked : true,
      notifyTts: $id('notifyTts') ? $id('notifyTts').checked : false,
      notifyMask: ($id('nmNet') && $id('nmNet').checked ? 1 : 0) |
                  ($id('nmPower') && $id('nmPower').checked ? 2 : 0) |
                  ($id('nmError') && $id('nmError').checked ? 4 : 0) |
                  ($id('nmInfo') && $id('nmInfo').checked ? 8 : 0),
    });

    // A test message through the same door the system uses: it shows the balloon (and
    // the voice, if the option is on and the server answers).
    const nmMsg = $id('nmMsg');
    if ($id('btnNotifyTest')) {
      $id('btnNotifyTest').addEventListener('click', async () => {
        if (nmMsg) { nmMsg.className = 'msg'; nmMsg.textContent = 'invio...'; }
        try {
          await App.post('/api/notify', { text: 'Notifica di prova dal web', tts: !!($id('notifyTts') && $id('notifyTts').checked) });
          if (nmMsg) { nmMsg.className = 'msg ok'; nmMsg.textContent = 'inviata al vetro'; }
        } catch (e) {
          if (nmMsg) { nmMsg.className = 'msg err'; nmMsg.textContent = 'errore: ' + e.message; }
        }
      });
    }

    // Auto-save: any change (a switch, a select) is saved on its own after a short
    // debounce, with a small toast, so the user never has to remember "Salva". The
    // Salva button stays for an immediate, explicit save. webLang is separate: it
    // applies the page language at once (see below).
    let saveT = null;
    let dirty = false;
    const doSave = async (silent) => {
      try {
        await App.post('/api/settings', collect());
        dirty = false;
        if (silent) App.toast('salvato', 'ok', 900);
        else { msg.className = 'msg ok'; msg.textContent = 'salvato'; App.flash(); }
      } catch (e) {
        msg.className = 'msg err';
        msg.textContent = 'errore: ' + e.message;
      }
    };
    const queueSave = () => {
      dirty = true;
      clearTimeout(saveT);
      saveT = setTimeout(() => doSave(true), 500);
    };
    root.querySelectorAll('input, select').forEach((el) => {
      if (el.id === 'webLang') return;  // handled on its own (language applies at once)
      el.addEventListener('change', queueSave);
    });
    // If the user leaves before the debounce fires, flush the pending change.
    App._setFlush = () => { if (dirty) doSave(true); };

    $id('btnSave').addEventListener('click', () => doSave(false));

    // The page language is its own setting and applies at once, without Save: the
    // glass may stay Italian while the page is English.
    $id('webLang').addEventListener('change', async (e) => {
      const v = Number(e.target.value);
      setLang(v === 1 ? 'en' : 'it');
      try { await App.post('/api/settings', { webLang: v }); } catch (err) { /* local */ }
    });

    $id('btnReload').addEventListener('click', async () => {
      try {
        const d = await App.get('/api/settings');
        App.state.settings = d;
        fill(d);
        msg.className = 'msg ok';
        msg.textContent = 'ricaricato';
      } catch (e) {
        msg.className = 'msg err';
        msg.textContent = 'errore: ' + e.message;
      }
    });
  },

  unmount() {
    // A pending auto-save (debounce not fired yet) is flushed before leaving.
    if (App._setFlush) { App._setFlush(); App._setFlush = null; }
  },
});
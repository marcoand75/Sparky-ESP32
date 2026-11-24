// The connectivity: the Wi-Fi networks, the Bluetooth radio and the live stream that
// the glass can show. Nothing here reboots the robot: the BLE starts and stops at
// runtime, and the Wi-Fi changes are saved on the device.

import App, { icon, esc } from '../app.js';

const BLE_SVC = '0000FFE0-0000-1000-8000-00805F9B34FB';
const BLE_CHR = '0000FFE1-0000-1000-8000-00805F9B34FB';

export default App.register({
  id: 'conn',
  label: 'Connettività',
  icon: 'conn',
  group: 'Sistema',
  hint: 'Wi-Fi, Bluetooth e lo streaming video/audio',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('conn')}</span><h2>Wi-Fi</h2>
          <span class="h-actions">
            <button class="sm" id="btnWifiScan">Scansiona</button>
            <span class="pill" id="wifiState">—</span>
          </span>
        </div>
        <div class="panel-b">
          <div class="row" style="padding-top:0"><span class="r-label">Rete</span><span class="r-value" id="wifiCount">—</span></div>
          <div class="list" id="wifiList"></div>

          <div class="rows" style="margin-top:12px">
            <div class="row stack">
              <span class="r-label">Rete salvata <small>SSID</small></span>
              <input id="wifiSsid" type="text" placeholder="SSID">
            </div>
            <div class="row stack">
              <span class="r-label">Password</span>
              <input id="wifiPass" type="password" placeholder="password" autocomplete="off">
            </div>
            <div class="row">
              <span class="r-label">Mantieni la password esistente</span>
              <label class="switch"><input id="wifiKeepPass" type="checkbox"><i></i></label>
            </div>
          </div>
          <div class="btns" style="margin-top:10px">
            <button class="primary" id="btnWifiSave">Salva</button>
            <button id="btnWifiConnect">Salva e connetti</button>
            <button class="ghost" id="btnWifiNew">Nuova</button>
          </div>
          <div class="msg" id="wifiMsg"></div>

          <p class="small muted" style="margin-top:12px">Le password restano nel device. Le reti salvate sono persistenti anche senza SD.</p>
          <div class="list" id="savedList"></div>

          <div class="rows" style="margin-top:12px">
            <div class="row stack">
              <span class="r-label">Spegni la radio Wi-Fi <small>a schermo spento, per non consumare</small></span>
              <select id="wifiOff">
                <option value="0">mai</option>
                <option value="1">1 min</option>
                <option value="2">2 min</option>
                <option value="5">5 min</option>
                <option value="10">10 min</option>
                <option value="15">15 min</option>
                <option value="30">30 min</option>
              </select>
            </div>
          </div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('conn')}</span><h2>Bluetooth Low Energy</h2>
          <span class="h-actions">
            <button class="sm" id="btnBle">Attiva BLE</button>
            <button class="sm" id="btnBleScan">Scansiona</button>
            <span class="pill" id="bleState">—</span>
          </span>
        </div>
        <div class="panel-b">
          <div class="kpis" id="bleInfo"></div>
          <div class="list" id="bleList" style="margin-top:10px"></div>
          <p class="small muted" style="margin-top:12px">Il BLE costa circa 64 KB di RAM interna: accanto al web server servono almeno <b>90 KB liberi</b> e un blocco contiguo di <b>32 KB</b>; se mancano la radio non parte e il pulsante lo segnala (il dispositivo <b>non</b> si riavvia). La pagina BLE Scanner sul vetro, invece, in quel caso salva la preferenza e riavvia: la radio parte al boot, prima del Wi-Fi, e il web resta spento finché non la si spegne da lì.</p>
          <p class="small muted">Servizio GATT <code>${BLE_SVC}</code> — caratteristica <code>${BLE_CHR}</code>.</p>
        </div>
      </section>

      <section class="panel span-2">
        <div class="panel-h"><span class="h-icon">${icon('streams')}</span><h2>Streaming</h2>
          <span class="h-actions"><button class="sm" id="btnStreamRefresh">Aggiorna</button></span>
        </div>
        <div class="panel-b">
          <div class="kpis" id="streamInfo" style="margin-bottom:12px"></div>
          <div class="rows">
            <div class="row stack">
              <span class="r-label">URL video <small>MJPEG, il vetro diventa lo stream</small></span>
              <div class="barRow">
                <input id="streamUrl" type="text" placeholder="http://192.168.100.68:8080/">
                <button class="primary" id="btnStreamOpen">Apri</button>
                <button class="danger" id="btnStreamClose">Chiudi</button>
              </div>
            </div>
            <div class="row stack">
              <span class="r-label">URL audio <small>PCM 16 kHz mono, vuoto = in attesa</small></span>
              <div class="barRow">
                <input id="audioUrl" type="text" placeholder="http://192.168.100.68:8080/pcm">
                <button id="btnAudioOn">Audio on</button>
                <button class="ghost" id="btnAudioOff">Audio off</button>
              </div>
            </div>
          </div>
          <p class="small muted" style="margin-top:10px">
            <code>ffmpeg -i in.mp4 -f mpjpeg -q:v 6 -r 10 http://&lt;device&gt;:8080/mjpe</code> ·
            audio: <code>ffmpeg -i in.mp4 -f s16le -ar 16000 -ac 1 http://&lt;device&gt;:8081/pcm</code>
          </p>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    let wifiOld = '';

    const msg = $id('wifiMsg');
    const say = (text, kind) => {
      msg.className = 'msg' + (kind ? ' ' + kind : '');
      msg.textContent = text || '';
    };

    // ---- Wi-Fi ----
    const wifiReset = () => {
      wifiOld = '';
      $id('wifiSsid').value = '';
      $id('wifiPass').value = '';
      $id('wifiKeepPass').checked = false;
      say('');
    };

    const wifiEdit = (ssid, hasPassword) => {
      wifiOld = ssid || '';
      $id('wifiSsid').value = ssid || '';
      $id('wifiPass').value = '';
      $id('wifiKeepPass').checked = !!hasPassword;
      say('Modifica: ' + ssid);
    };

    const wifiPick = (ssid, open) => {
      wifiOld = '';
      $id('wifiSsid').value = ssid || '';
      $id('wifiPass').value = '';
      $id('wifiKeepPass').checked = false;
      if (open) wifiSave(true);
      else say('Inserisci la password e premi Salva e connetti');
    };

    const wifiSave = async (connect) => {
      const ssid = $id('wifiSsid').value.trim();
      const pass = $id('wifiPass').value;
      const keep = $id('wifiKeepPass').checked;
      if (!ssid) { say('serve un SSID', 'err'); return; }
      say('salvo...');
      try {
        let r;
        if (connect && !(keep && !pass)) {
          r = await App.post('/api/wifi/connect', { ssid, pass });
        } else {
          r = await App.post('/api/wifi/save', { ssid, oldSsid: wifiOld, pass, keepPassword: keep });
        }
        if (!r.ok) { say('errore: ' + (r.error || '?'), 'err'); return; }
        wifiReset();
        say(connect ? 'salvata e connessione avviata' : 'salvata', 'ok');
        load();
      } catch (e) { say('errore di rete', 'err'); }
    };

    const loadSaved = async () => {
      const el = $id('savedList');
      el.innerHTML = '<p class="muted">carico...</p>';
      try {
        const r = await App.get('/api/wifi/saved');
        const list = r.list || [];
        el.innerHTML = '';
        if (!list.length) { el.innerHTML = '<p class="muted">nessuna rete salvata</p>'; return; }
        for (const n of list) {
          const row = document.createElement('div');
          row.className = 'item';
          const nm = document.createElement('span');
          nm.className = 'nm';
          nm.textContent = (n.ssid || '?') + (n.active ? ' · in uso' : '') + (n.hasPassword ? '' : ' · aperta');
          const btns = document.createElement('span');
          btns.className = 'btns';
          // Connetti: the device joins this saved network with the password it keeps; the
          // page sends only the SSID. The link may move to another address, so the answer
          // can arrive late or not at all: the poll below notices it.
          const cx = document.createElement('button');
          cx.className = 'sm primary';
          cx.textContent = n.active && n.connected ? 'Riconnetti' : 'Connetti';
          cx.addEventListener('click', async () => {
            say('connessione a ' + n.ssid + '...');
            try {
              const r2 = await App.post('/api/wifi/use?ssid=' + encodeURIComponent(n.ssid));
              if (!r2.ok) { say('rifiutato: ' + (r2.error || '?'), 'err'); return; }
              say('il robot si collega a ' + n.ssid + ': se cambia indirizzo riapri la pagina dal nuovo IP', 'ok');
              let tries = 0;
              const iv = setInterval(async () => {
                tries++;
                try {
                  await App.get('/api/info');
                  clearInterval(iv);
                  say('collegato a ' + n.ssid, 'ok');
                  load();
                } catch (e) {
                  if (tries >= 8) { clearInterval(iv); say('link spostato: riapri la pagina al nuovo IP', 'err'); }
                }
              }, 1500);
            } catch (e) { say('errore di rete', 'err'); }
          });
          const ed = document.createElement('button');
          ed.className = 'sm';
          ed.textContent = 'Modifica';
          ed.addEventListener('click', () => wifiEdit(n.ssid || '', !!n.hasPassword));
          const del = document.createElement('button');
          del.className = 'sm danger';
          del.textContent = 'Elimina';
          del.addEventListener('click', async () => {
            if (!confirm('Eliminare la rete salvata ' + n.ssid + '?')) return;
            try {
              const r2 = await App.post('/api/wifi/forget?ssid=' + encodeURIComponent(n.ssid));
              if (!r2.ok) { say('errore: ' + (r2.error || '?'), 'err'); return; }
              load();
            } catch (e) { say('errore di rete', 'err'); }
          });
          btns.append(cx, ed, del);
          row.append(nm, btns);
          el.appendChild(row);
        }
      } catch (e) {
        el.innerHTML = `<p class="muted">errore: ${esc(e.message)}</p>`;
      }
    };

    const wifiScan = async () => {
      const el = $id('wifiList');
      el.innerHTML = '<p class="muted">scansione...</p>';
      await App.post('/api/wifi/scan');
      let tries = 0;
      const iv = setInterval(async () => {
        tries++;
        let r = null;
        try { r = await App.get('/api/wifi/scan'); } catch (e) { clearInterval(iv); return; }
        if (r.done || tries > 25) {
          clearInterval(iv);
          el.innerHTML = '';
          const list = r.nets || [];
          if (!list.length) { el.innerHTML = '<p class="muted">nessuna rete trovata</p>'; return; }
          for (const n of list) {
            const row = document.createElement('div');
            row.className = 'item';
            row.style.cursor = 'pointer';
            const name = document.createElement('span');
            name.className = 'nm';
            name.textContent = n.ssid || '';
            const sig = document.createElement('span');
            sig.className = 'meta';
            sig.textContent = (n.rssi || 0) + ' dBm' + (n.open ? '' : ' 🔒');
            row.append(name, sig);
            row.addEventListener('click', () => wifiPick(n.ssid || '', !!n.open));
            el.appendChild(row);
          }
        } else {
          el.innerHTML = `<p class="muted">scansione... (${tries})</p>`;
        }
      }, 1000);
    };

    // ---- BLE ----
    // The state of the radio (null when the device is not there).
    const bleState = async () => {
      try { return await App.get('/api/ble'); } catch (e) { return null; }
    };

    const bleLoad = async () => {
      const d = await bleState();
      if (!d) return;
      const st = $id('bleState');
      st.textContent = d.state || 'off';
      st.className = 'pill ' + (d.started ? 'on' : 'off');
      const b = $id('btnBle');
      b.textContent = d.started ? 'Disattiva BLE' : 'Attiva BLE';
      b.classList.toggle('on', !!d.started);
      const info = $id('bleInfo');
      // The device answers "address" and "free" (the old names "mac" and "heap" are
      // kept as aliases on the firmware, but the page reads the real ones).
      info.innerHTML =
        `<div class="kpi"><span>MAC</span><b style="font-size:12px">${esc(d.address || d.mac || '-')}</b></div>
         <div class="kpi"><span>Heap libero</span><b style="font-size:12px">${((d.free || d.heap || 0) / 1024).toFixed(1)} KB</b></div>
         <div class="kpi"><span>Dopo init</span><b style="font-size:12px">${((d.heapAfter || 0) / 1024).toFixed(1)} KB</b></div>`;
    };

    const bleScan = async () => {
      const el = $id('bleList');
      el.innerHTML = '<p class="muted">scansione... (5 s)</p>';
      let sr = null;
      try { sr = await App.post('/api/ble/scan'); } catch (e) { el.innerHTML = '<p class="muted">errore di rete</p>'; return; }
      if (!sr.ok) { el.innerHTML = `<p class="muted">${esc((sr && sr.error) || 'BLE non disponibile')}</p>`; return; }
      let tries = 0;
      const iv = setInterval(async () => {
        tries++;
        let d = null;
        try { d = await App.get('/api/ble'); } catch (e) { clearInterval(iv); return; }
        if (d.scanBusy && tries < 20) return;
        clearInterval(iv);
        const list = d.nets || [];
        el.innerHTML = '';
        if (!list.length) { el.innerHTML = '<p class="muted">nessun dispositivo</p>'; return; }
        for (const n of list) {
          const row = document.createElement('div');
          row.className = 'item';
          const left = document.createElement('span');
          left.className = 'nm';
          left.innerHTML = `${esc(n.name || '?')}<br><span class="meta">${esc(n.addr)}${n.uuid ? ' · 0x' + n.uuid.toString(16).padStart(4, '0') : ''}</span>`;
          const right = document.createElement('span');
          right.className = 'meta';
          right.textContent = (n.rssi || 0) + ' dBm ';
          if (n.connectable) {
            const b = document.createElement('button');
            b.className = 'sm';
            b.textContent = 'servizi';
            b.addEventListener('click', async () => {
              // The inspection connects to the peer and reads its GATT table: it takes
              // seconds, so the device does it in a task and the answer is immediate.
              // The result is polled from the app's state (the same text the glass
              // shows on its services page).
              b.disabled = true;
              b.textContent = '...';
              try {
                await App.post('/api/app/ble?cmd=inspect&addr=' + encodeURIComponent(n.addr));
              } catch (e) { /* the device is not there */ }
              let tries = 0;
              const iv = setInterval(async () => {
                tries++;
                let d = null;
                try { d = await App.get('/api/app/ble'); } catch (e) { clearInterval(iv); return; }
                if (d.inspecting && tries < 20) return;
                clearInterval(iv);
                b.disabled = false;
                b.textContent = 'servizi';
                const txt = (d && d.services) || '';
                alert('Servizi di ' + n.addr + ':\n\n' + (txt || (d && d.error) || '?'));
              }, 1000);
            });
            right.appendChild(b);
          } else {
            right.insertAdjacentHTML('beforeend', '<span class="muted" title="non accetta connessioni">n/c</span>');
          }
          row.append(left, right);
          el.appendChild(row);
        }
      }, 1000);
    };

    // ---- the live stream ----
    const streamLoad = async () => {
      let d = null;
      try { d = await App.get('/api/stream'); } catch (e) { return; }
      $id('streamInfo').innerHTML = `
        <div class="kpi"><span>Stato</span><b style="font-size:13px">${esc(d.state || '-')}</b></div>
        <div class="kpi"><span>FPS</span><b style="font-size:13px">${d.fps || 0}</b></div>
        <div class="kpi"><span>Risoluzione</span><b style="font-size:13px">${d.w || 0}x${d.h || 0}</b></div>
        <div class="kpi"><span>Frame</span><b style="font-size:13px">${d.frames || 0}</b></div>
        <div class="kpi"><span>MB</span><b style="font-size:13px">${((d.bytes || 0) / 1048576).toFixed(1)}</b></div>
        <div class="kpi"><span>Audio</span><b style="font-size:13px">${d.audio ? 'on' : 'off'}</b></div>`;
    };

    const load = async () => {
      await bleLoad();
      await streamLoad();
      try {
        const s = await App.get('/api/net');
        $id('wifiState').textContent = s.state || 'idle';
        $id('wifiState').className = 'pill ' + (s.ssid ? 'on' : 'off');
        $id('wifiCount').textContent = s.ssid
          ? ('ssid ' + (s.ssid || '-') + '  ' + (s.ip || 'no ip') + '  ' + (s.rssi || 0) + ' dBm')
          : 'nessuna rete configurata';
      } catch (e) { /* the device is not there */ }
      loadSaved();
    };

    $id('btnWifiScan').addEventListener('click', wifiScan);
    // Wi-Fi radio timeout: the minutes are counted from the screen going dark, and the
    // radio comes back with the screen (the usual scan/retry). 0 = never.
    const wo = $id('wifiOff');
    if (wo) {
      try {
        const s0 = await App.get('/api/settings');
        if (s0 && s0.wifiOff !== undefined && s0.wifiOff !== null) wo.value = String(s0.wifiOff);
      } catch (e) { /* the device is not there yet: keep "mai" */ }
      wo.addEventListener('change', async () => {
        try {
          await App.post('/api/settings', { wifiOff: Number(wo.value) });
          say('spegnimento Wi-Fi: ' + wo.options[wo.selectedIndex].text, 'ok');
          App.flash();
        } catch (e) { say('errore: ' + e.message, 'err'); }
      });
    }
    $id('btnWifiSave').addEventListener('click', () => wifiSave(false));
    $id('btnWifiConnect').addEventListener('click', () => wifiSave(true));
    $id('btnWifiNew').addEventListener('click', wifiReset);
    $id('btnBle').addEventListener('click', async () => {
      // The switch asks for a state (the device decides the flip). bleState() answers an
      // object when the device is there: the state is `started`, not the object itself.
      const d0 = await bleState();
      if (!d0) { App.toast('BLE: dispositivo non raggiungibile', 'err'); return; }
      const want = d0.started ? 0 : 1;
      let r = null;
      try { r = await App.post('/api/ble/toggle?on=' + want); } catch (e) { App.toast('BLE: dispositivo non raggiungibile', 'err'); return; }
      if (r && r.error) App.toast('BLE: ' + r.error, 'err');
      // The radio is on the air a moment later: wait for it and refresh.
      let now = null;
      for (let i = 0; i < 12; i++) {
        await new Promise((res) => setTimeout(res, 500));
        now = await bleState();
        if (now && now.started === (want === 1)) break;
      }
      await bleLoad();
      if (r && r.error) return;
      const ok = !!(now && now.started === (want === 1));
      if (ok) { App.toast(want === 1 ? 'BLE attivo' : 'BLE spento', 'ok'); return; }
      // The radio did not reach the requested state: the app knows why (it refused the
      // start for lack of heap) and /api/app/ble carries the reason.
      let why = '';
      try { const d = await App.get('/api/app/ble'); why = (d && (d.detail || d.error)) || ''; } catch (e) { /* the device is not there */ }
      App.toast('BLE: ' + (why || 'stato non raggiunto'), 'err');
    });
    $id('btnBleScan').addEventListener('click', bleScan);
    $id('btnStreamRefresh').addEventListener('click', streamLoad);
    $id('btnStreamOpen').addEventListener('click', async () => {
      const u = $id('streamUrl').value;
      if (!u) return;
      const r = await App.post('/api/stream/open', { url: u });
      if (!r.ok) App.toast('Stream: ' + (r.error || 'errore'), 'err');
      streamLoad();
    });
    $id('btnStreamClose').addEventListener('click', async () => {
      await App.post('/api/stream/close');
      streamLoad();
    });
    $id('btnAudioOn').addEventListener('click', async () => {
      await App.post('/api/stream/audio', { url: $id('audioUrl').value });
      streamLoad();
    });
    $id('btnAudioOff').addEventListener('click', async () => {
      await App.post('/api/stream/audio', { url: '-' });
      streamLoad();
    });

    await load();
    // No auto-polling of the live stream state: the user clicks "Aggiorna" in the
    // panel header when they want fresh numbers.
  },

  unmount() {
    // no periodic timer
  },
});
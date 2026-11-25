// The device: what it is, what it has, and how it is doing. The same numbers the
// page shows in the top bar, in full.

import App, { icon, up, esc } from '../app.js';

function battLine(d) {
  if (!d.battValid) return 'n/a' + (d.battUsb ? ' (USB, nessuna pila letta)' : '');
  const eta = d.battEtaMin > 0
    ? ' · ~' + Math.floor(d.battEtaMin / 60) + 'h' + String(d.battEtaMin % 60).padStart(2, '0') + ' rimaste'
    : '';
  const state = d.battCharging ? ' · in carica' : (d.battUsb ? ' · USB' : ' · a batteria');
  return d.battPct + '% · ' + (d.battMv / 1000).toFixed(2) + ' V · ' + d.battMa + ' mA' + state + eta;
}

const kb = (v) => (v >= 1024 ? (v / 1024).toFixed(1) + ' MB' : v + ' KB');

export default App.register({
  id: 'info',
  label: 'Info',
  icon: 'info',
  group: 'Dispositivo',
  hint: 'Uptime, memoria, rete, pila e scheda SD',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('info')}</span><h2>Il dispositivo</h2><span class="h-actions"><button class="sm" id="btnRefresh">Aggiorna</button></span></div>
        <div class="panel-b">
          <div class="kpis">
            <div class="kpi accent"><span>Uptime</span><b id="kUp">—</b></div>
            <div class="kpi"><span>Heap libero</span><b id="kHeap">—</b></div>
            <div class="kpi"><span>Minimo</span><b id="kHeapMin">—</b></div>
            <div class="kpi"><span>PSRAM</span><b id="kPsram">—</b></div>
          </div>
          <div class="rows" style="margin-top:10px">
            <div class="row"><span class="r-label">Wi-Fi</span><span class="r-value" id="kWifi">—</span></div>
            <div class="row"><span class="r-label">Indirizzo</span><span class="r-value mono" id="kIp">—</span></div>
            <div class="row"><span class="r-label">Ora</span><span class="r-value" id="kTime">—</span></div>
            <div class="row"><span class="r-label">Pila</span><span class="r-value" id="kBatt">—</span></div>
            <div class="row"><span class="r-label">SD card</span><span class="r-value" id="kSd">—</span></div>
            <div class="row"><span class="r-label">IMU</span><span class="r-value" id="kImu">—</span></div>
            <div class="row"><span class="r-label">Microfono</span><span class="r-value" id="kMic">—</span></div>
            <div class="row"><span class="r-label">Eventi registrati</span><span class="r-value" id="kEvents">—</span></div>
            <div class="row"><span class="r-label">Firmware</span><span class="r-value mono" id="kFw">—</span></div>
          </div>
          <div class="msg" id="infoMsg"></div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('brain')}</span><h2>Il carattere</h2></div>
        <div class="panel-b">
          <div class="rows">
            <div class="row"><span class="r-label">Espressione</span><span class="r-value" id="kExpr">—</span></div>
            <div class="row"><span class="r-label">Attività</span><span class="r-value" id="kAct">—</span></div>
            <div class="row"><span class="r-label">Motivo</span><span class="r-value" id="kReason">—</span></div>
          </div>
          <p class="small muted" style="margin:12px 0 0">
            Il robot ha un umore che cambia con il tempo, la compagnia e gli stimoli: la pagina
            <b>Brain</b> mostra il viso e le espressioni, questa solo lo stato.
          </p>
        </div>
      </section>

      <section class="panel" style="grid-column: 1 / -1">
        <div class="panel-h"><span class="h-icon">${icon('terminal')}</span><h2>Log seriale</h2>
          <span class="h-actions">
            <button class="sm" id="btnLogStart">▶ Start</button>
            <button class="sm" id="btnLogStop" disabled>⏸ Stop</button>
          </span>
        </div>
        <div class="panel-b">
          <pre id="logView" class="log-view">Premi Start per vedere il log seriale del dispositivo in tempo reale.</pre>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const set = (id, v) => { const e = $id(id); if (e) e.textContent = v; };
    const msg = $id('infoMsg');

    const load = async () => {
      try {
        const d = await App.get('/api/info');
        App.state.info = d;
        set('kUp', up(d.uptime));
        set('kHeap', kb(d.heapKb));
        set('kHeapMin', kb(d.heapMinKb));
        set('kPsram', kb(d.psramKb));
        set('kWifi', (d.ssid || '-') + ' ' + (d.rssi || 0) + ' dBm');
        set('kIp', d.ip || '-');
        set('kTime', d.rtcValid ? d.time : '--:--');
        set('kBatt', battLine(d));
        set('kSd', d.sdTotalMb ? (d.sdTotalMb + ' MB totali, ' + d.sdUsedMb + ' MB usati') : 'non montata');
        set('kImu', d.imuValid ? 'ok' : 'n/a');
        set('kMic', (d.micLevel || 0).toFixed(3));
        set('kEvents', String(d.events === undefined ? '—' : d.events));
        try {
          const v = await App.get('/api/version');
          set('kFw', (v.version || '—') + (v.build ? ' · ' + v.build : ''));
        } catch (e) { set('kFw', '—'); }
        if (msg) { msg.className = 'msg'; msg.textContent = ''; }
      } catch (e) {
        if (msg) { msg.className = 'msg err'; msg.textContent = 'errore: ' + e.message; }
      }
      try {
        const s = await App.get('/api/face/state');
        set('kExpr', s.expr || '—');
        set('kAct', s.activity || '—');
        set('kReason', s.reason || '');
      } catch (e) { /* the brain answers on its own */ }
    };

    $id('btnRefresh').addEventListener('click', load);
    await load();

    // ---- live serial log (stopped by default) ----
    const logView = $id('logView');
    const btnLogStart = $id('btnLogStart');
    const btnLogStop = $id('btnLogStop');
    let logTimer = 0;
    let logSince = 0;

    const pollLog = async () => {
      try {
        const d = await App.get('/api/serial?since=' + logSince);
        if (d && d.ok) {
          logSince = d.size;
          if (d.data) {
            logView.textContent += d.data;
            // keep the last ~100 KB to bound the DOM
            if (logView.textContent.length > 100000)
              logView.textContent = logView.textContent.slice(-100000);
            logView.scrollTop = logView.scrollHeight;
          }
        }
      } catch (e) { /* the device is not there: keep the last lines */ }
    };

    const startLog = () => {
      if (logTimer) return;
      if (btnLogStart) btnLogStart.disabled = true;
      if (btnLogStop) btnLogStop.disabled = false;
      logView.textContent = '';
      logSince = 0;   // the buffer holds ~8 KB: start from the oldest line
      pollLog();
      logTimer = setInterval(pollLog, 1000);
    };

    const stopLog = () => {
      if (logTimer) { clearInterval(logTimer); logTimer = 0; }
      if (btnLogStart) btnLogStart.disabled = false;
      if (btnLogStop) btnLogStop.disabled = true;
    };

    if (btnLogStart) btnLogStart.addEventListener('click', startLog);
    if (btnLogStop) btnLogStop.addEventListener('click', stopLog);
    App._infoLogStop = stopLog;
    // No auto-polling: the user clicks "Aggiorna" or connects from the top bar.
  },

  unmount() {
    if (App._infoLogStop) App._infoLogStop();
    App._infoLogStop = null;
    // no timer to stop
  },
});
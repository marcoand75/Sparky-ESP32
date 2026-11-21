// The HTTP API of the robot, in one page: what the firmware offers and what it
// answers. The same list is in docs/5-API-HTTP.md.

import App, { icon } from '../app.js';

const ENDPOINTS = [
  ['GET', '/', 'La pagina (questa)'],
  ['GET', '/app/*', 'I file della pagina: app.css, app.js, tabs/*.js, face/face.js'],
  ['GET', '/app/chart.umd.min.js', 'Chart.js incorporato'],
  ['GET', '/control', 'Il controllo remoto: vetro dal vivo e tasti'],
  ['GET', '/faces', 'Le facce del robot (apre la pagina Brain)'],

  ['GET', '/api/info', 'Il dispositivo: uptime, heap, RSSI, IP, SD, IMU, pila, ora'],
  ['GET', '/api/stats', 'Sommario delle metriche, dettagli top, eventi recenti'],
  ['GET', '/api/stats?hours=24', 'Le metriche della finestra scelta'],
  ['GET', '/api/stats/export', 'Lo storico completo in CSV'],
  ['GET', '/api/power', 'La potenza della sessione (batteria % e mA)'],
  ['GET', '/api/settings', 'Le impostazioni attuali'],
  ['POST', '/api/settings', 'Salva le impostazioni (JSON) e le applica subito'],
  ['POST', '/api/levels', 'Solo volume, luminosità, mp3Volume (immediato)'],
  ['POST', '/api/screen', 'Accende o spegne il vetro (JSON {on})'],
  ['POST', '/api/reboot', 'Riavvia il robot'],

  ['GET', '/api/audio/list', 'Le clip caricate'],
  ['POST', '/api/audio', 'Carica una clip (multipart, ?name=)'],
  ['GET', '/api/audio/status', 'Stato della conversione della clip'],
  ['GET', '/api/audio/cover', 'La copertina (?name=)'],
  ['POST', '/api/audio/play', 'Suona (JSON {name, volume?})'],
  ['POST', '/api/audio/delete', 'Elimina (JSON {name})'],
  ['GET', '/api/music/list?path=', 'I brani MP3 della cartella'],
  ['POST', '/api/music/play', 'Suona un brano (JSON {path, volume?})'],
  ['POST', '/api/music/stop', 'Ferma la musica'],
  ['GET', '/api/music/status', 'Brano in corso e volume memorizzato'],

  ['GET', '/api/fs/list?path=', 'Elenco della SD'],
  ['POST', '/api/fs/upload?path=', 'Carica un file nella SD (multipart)'],
  ['GET', '/api/fs/download?path=', 'Scarica un file dalla SD'],
  ['POST', '/api/fs/delete', 'Elimina (JSON {path})'],
  ['POST', '/api/fs/mkdir', 'Crea cartella (JSON {path})'],
  ['POST', '/api/fs/rename', 'Rinomina o sposta (JSON {path,newPath})'],

  ['GET', '/api/face/state', 'Espressione, attività, atto in scena, stato'],
  ['GET', '/api/face/exprs', 'Il catalogo: occhi, bocca, colori, wobble, blink'],
  ['GET', '/api/face/graph', 'La rete dei passaggi tra le espressioni'],
  ['GET', '/api/face/acts', 'Gli atti (animazioni) disponibili'],
  ['GET', '/api/face/live', 'Il fotogramma sul vetro adesso: occhi, bocca, decori'],
  ['GET', '/api/face/expr?name=', 'Chiede un\'espressione (name=)'],
  ['GET', '/api/face/act?name=', 'Esegue un atto (name=)'],

  ['GET', '/api/assistant', 'La configurazione degli assistenti'],
  ['POST', '/api/assistant', 'Salva chiave Gemini o profili (JSON)'],
  ['POST', '/api/assistant/verify', 'Verifica un endpoint (JSON {url,key})'],
  ['POST', '/api/assistant/models', 'Elenca i modelli (JSON {url,key})'],
  ['POST', '/api/assistant/voicebox', 'Profili o modelli Voicebox (JSON {base,what})'],
  ['POST', '/api/assistant/start', 'Avvia Gemini'],
  ['POST', '/api/assistant/stop', 'Ferma Gemini'],
  ['GET', '/api/chat/status', 'Stato della chat (occupato, risposta, errore)'],
  ['GET', '/api/chat?text=', 'Manda un messaggio all\'assistente attivo'],
  ['GET', '/api/voice/tts?text=', 'Genera e suona la voce (Voicebox)'],
  ['GET', '/api/voice/stt', 'Registra 4 s e trascrive'],
  ['GET', '/api/voice/status', 'Stato della voce (occupato, trascrizione)'],

  ['GET', '/api/net', 'Lo stato della rete Wi-Fi'],
  ['POST', '/api/wifi/scan', 'Avvia la scansione delle reti'],
  ['GET', '/api/wifi/scan', 'Le reti trovate finora'],
  ['GET', '/api/wifi/saved', 'Le reti salvate'],
  ['POST', '/api/wifi/save', 'Salva una rete (JSON {ssid,pass,keepPassword})'],
  ['POST', '/api/wifi/connect', 'Salva e connette (JSON {ssid,pass})'],
  ['POST', '/api/wifi/forget?ssid=', 'Dimentica una rete'],
  ['GET', '/api/ble', 'Stato del BLE, MAC, heap, dispositivi trovati'],
  ['POST', '/api/ble/toggle', 'Attiva o disattiva il BLE a runtime (no riavvio)'],
  ['POST', '/api/ble/scan', 'Scansiona per 5 s'],
  ['POST', '/api/ble/inspect', 'I servizi di un dispositivo (JSON {addr})'],

  ['POST', '/api/app/ble?cmd=open', 'Apre la pagina BLE Scanner sul vetro'],
  ['POST', '/api/app/ble?cmd=scan', 'Scansione di 5 s (ok:false se la radio è spenta)'],
  ['POST', '/api/app/ble?cmd=on', 'Accende la radio (dal web: no riavvio, può essere rifiutata)'],
  ['POST', '/api/app/ble?cmd=off', 'Spegne la radio'],
  ['POST', '/api/app/ble?cmd=inspect&addr=', 'I servizi di un dispositivo (addr=)'],
  ['GET', '/api/app/<id>', 'Stato di una app (state, error, detail, campi propri)'],
  ['POST', '/api/input/tap?x=&y=', 'Tocco sul vetro in face unit (come un dito)'],
  ['POST', '/api/input/button?btn=pwr&kind=short', 'Pulsante laterale (boot/pwr, short/long)'],

  ['GET', '/api/streams', 'Gli stream MJPEG salvati'],
  ['POST', '/api/streams/save', 'Salva uno stream (JSON)'],
  ['POST', '/api/streams/delete', 'Elimina uno stream (JSON {index})'],
  ['POST', '/api/stream/play', 'Avvia lo stream sul vetro (?i=)'],
  ['GET', '/api/stream', 'Stato dello stream (fps, risoluzione, MB)'],
  ['POST', '/api/stream/open', 'Apri un URL (JSON {url})'],
  ['POST', '/api/stream/close', 'Chiudi lo stream'],
  ['POST', '/api/stream/audio', 'Audio PCM da un URL (JSON {url})'],

  ['GET', '/api/news', 'I titoli delle sorgenti'],
  ['GET', '/api/news/sources', 'Le sorgenti RSS/Atom'],
  ['POST', '/api/news/sources', 'Salva le sorgenti (JSON {feeds})'],
];

const METHOD_CLASS = { GET: 'get', POST: 'post' };

export default App.register({
  id: 'api',
  label: 'API',
  icon: 'api',
  group: 'Sistema',
  hint: 'Tutti gli endpoint del robot, con la risposta che danno',

  render() {
    return `
    <section class="panel">
      <div class="panel-h"><span class="h-icon">${icon('api')}</span><h2>HTTP API</h2>
        <span class="h-actions"><button class="sm" id="btnCopy">Copia come markdown</button></span>
      </div>
      <div class="panel-b">
        <p class="small muted" style="margin-top:0">URL base <code>http://&lt;ip-del-robot&gt;</code>. Tutto risponde JSON tranne la pagina, la copertina e il CSV.</p>
        <table class="tbl" id="apiTable"></table>
      </div>
    </section>`;
  },

  mount(root) {
    const table = root.querySelector('#apiTable');
    table.innerHTML =
      '<tr><th>Metodo</th><th>Percorso</th><th>Cosa fa</th></tr>' +
      ENDPOINTS.map(([m, p, d]) => `<tr>
        <td><span class="pill ${m === 'GET' ? 'on' : ''}" style="padding:2px 8px;font-size:11px">${m}</span></td>
        <td class="mono">${p}</td>
        <td class="muted">${d}</td></tr>`).join('');

    root.querySelector('#btnCopy').addEventListener('click', async () => {
      const md = '# API del robot\n\n' + ENDPOINTS.map(([m, p, d]) => `- \`${m} ${p}\` — ${d}`).join('\n');
      try {
        await navigator.clipboard.writeText(md);
        App.toast('Copiato', 'ok', 1200);
      } catch (e) {
        App.toast('copia non disponibile', 'err');
      }
    });
  },
});
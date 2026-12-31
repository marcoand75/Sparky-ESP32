// The HTTP API of the robot, in one page: what the firmware offers, what it answers,
// and a button to try it. The same list is in docs/5-API-HTTP.md.
//
// The shape is a small Swagger: groups are collapsible, every endpoint shows the
// method, the path, what it does and (when it is useful) an example request and the
// answer. "Prova" calls the device from the browser and shows the answer here.

import App, { icon } from '../app.js';

// [method, path, description, example request (optional), example answer (optional)]
const GROUPS = [
  ['Sistema', [
    ['GET', '/', 'La pagina (questa)'],
    ['GET', '/app/*', 'I file della pagina: app.css, app.js, tabs/*.js, face/face.js'],
    ['GET', '/control', 'Il controllo remoto: vetro dal vivo e tasti'],
    ['GET', '/faces', 'Le facce del robot (apre la pagina Brain)'],
    ['GET', '/api/version', 'Versione firmware SemVer e commit build', null, '{"version":"1.2.0","build":"5f6b6c4"}'],
    ['GET', '/api/info', 'Il dispositivo: uptime, heap, RSSI, IP, SD, IMU, pila, ora, lingue, wifiOff'],
    ['GET', '/api/stats', 'Sommario delle metriche, dettagli top, eventi recenti'],
    ['GET', '/api/stats?hours=24', 'Le metriche della finestra scelta'],
    ['GET', '/api/stats/export', 'Lo storico completo in CSV'],
    ['GET', '/api/power', 'La potenza della sessione (batteria % e mA)'],
    ['GET', '/api/settings', 'Le impostazioni attuali (volume, luminosità, lingue, notifiche, wifiOff…)'],
    ['POST', '/api/settings', 'Salva le impostazioni (JSON) e le applica subito',
      '{"idleDim":1,"wifiOff":2,"notifySys":true,"notifyTts":false,"notifyMask":15}',
      '{"ok":true}'],
    ['POST', '/api/levels', 'Solo volume, luminosità, mp3Volume (immediato)', '{"brightness":60}', '{"ok":true}'],
    ['POST', '/api/screen', 'Accende o spegne il vetro', '{"on":false}', '{"ok":true}'],
    ['POST', '/api/reboot', 'Riavvia il robot'],
    ['GET', '/api/serial?since=', 'Log seriale (eventi)'],
  ]],
  ['Notifiche', [
    ['POST', '/api/notify', 'Notifica sul vetro: testo nel fumetto, opzionale TTS o audio WAV',
      '{"text":"Ciao","tts":true,"priority":0}', '{"ok":true,"id":3}'],
    ['POST', '/api/notify', 'Con audio da file SD, URL o base64',
      '{"text":"Suono","audioFile":"/sparky/audio/x.wav"}', '{"ok":true,"id":4}'],
    ['GET', '/api/notify', 'Stato: messaggio corrente, coda, contatore', null,
      '{"active":true,"current":"Ciao","queued":1,"shown":2}'],
    ['POST', '/api/notify/cancel', 'Annulla il messaggio sul vetro (audio e typing si fermano)', null, '{"ok":true}'],
    ['DELETE', '/api/notify', 'Svuota la coda', null, '{"ok":true}'],
  ]],
  ['Audio e musica', [
    ['GET', '/api/audio/list', 'Le clip caricate'],
    ['POST', '/api/audio', 'Carica una clip (multipart, ?name=)'],
    ['GET', '/api/audio/status', 'Stato della conversione della clip'],
    ['GET', '/api/audio/cover', 'La copertina (?name=)'],
    ['POST', '/api/audio/play', 'Suona (JSON {name, volume?})', '{"name":"clip","volume":50}', '{"ok":true}'],
    ['POST', '/api/audio/delete', 'Elimina (JSON {name})', '{"name":"clip"}', '{"ok":true}'],
    ['GET', '/api/music/list?path=', 'I brani MP3 della cartella'],
    ['POST', '/api/music/play', 'Suona un brano (JSON {path, volume?})', '{"path":"/music/a.mp3"}', '{"ok":true}'],
    ['POST', '/api/music/stop', 'Ferma la musica'],
    ['GET', '/api/music/status', 'Brano in corso e volume memorizzato'],
  ]],
  ['File (SD)', [
    ['GET', '/api/fs/list?path=', 'Elenco della SD'],
    ['POST', '/api/fs/upload?path=', 'Carica un file nella SD (multipart)'],
    ['GET', '/api/fs/download?path=', 'Scarica un file dalla SD'],
    ['POST', '/api/fs/delete', 'Elimina (JSON {path})', '{"path":"/x.txt"}', '{"ok":true}'],
    ['POST', '/api/fs/mkdir', 'Crea cartella (JSON {path})', '{"path":"/y"}', '{"ok":true}'],
    ['POST', '/api/fs/rename', 'Rinomina o sposta (JSON {path,newPath})', '{"path":"/a","newPath":"/b"}', '{"ok":true}'],
  ]],
  ['Viso', [
    ['GET', '/api/face/state', 'Espressione, attività, atto in scena, stato'],
    ['GET', '/api/face/exprs', 'Il catalogo: occhi, bocca, colori, wobble, blink (~29 KB, chunked)'],
    ['GET', '/api/face/graph', 'La rete dei passaggi tra le espressioni'],
    ['GET', '/api/face/acts', 'Gli atti (animazioni) disponibili'],
    ['GET', '/api/face/live', 'Il fotogramma sul vetro adesso: occhi, bocca, decori'],
    ['GET', '/api/face/expr?name=', 'Chiede un\'espressione (name=)'],
    ['GET', '/api/face/act?name=', 'Esegue un atto (name=)'],
  ]],
  ['Assistente e voce', [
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
  ]],
  ['Rete', [
    ['GET', '/api/net', 'Lo stato della rete Wi-Fi'],
    ['POST', '/api/wifi/scan', 'Avvia la scansione delle reti'],
    ['GET', '/api/wifi/scan', 'Le reti trovate finora'],
    ['GET', '/api/wifi/saved', 'Le reti salvate'],
    ['POST', '/api/wifi/save', 'Salva una rete (JSON {ssid,pass,keepPassword})', '{"ssid":"X","pass":"Y"}', '{"ok":true}'],
    ['POST', '/api/wifi/connect', 'Salva e connette (JSON {ssid,pass})', '{"ssid":"X","pass":"Y"}', '{"ok":true}'],
    ['POST', '/api/wifi/use?ssid=', 'Connette una rete già salvata (la password resta sul device)', null, '{"ok":true,"ssid":"X"}'],
    ['POST', '/api/wifi/forget?ssid=', 'Dimentica una rete'],
    ['GET', '/api/ble', 'Stato del BLE, MAC, heap, dispositivi trovati'],
    ['POST', '/api/ble/toggle', 'Attiva o disattiva il BLE a runtime (no riavvio)'],
    ['POST', '/api/ble/scan', 'Scansiona per 5 s'],
    ['POST', '/api/ble/inspect', 'I servizi di un dispositivo (JSON {addr})'],
  ]],
  ['App sul vetro', [
    ['POST', '/api/app/ble?cmd=open', 'Apre la pagina BLE Scanner sul vetro'],
    ['POST', '/api/app/ble?cmd=scan', 'Scansione di 5 s (ok:false se la radio è spenta)'],
    ['POST', '/api/app/ble?cmd=on', 'Accende la radio (dal web: no riavvio, può essere rifiutata)'],
    ['POST', '/api/app/ble?cmd=off', 'Spegne la radio'],
    ['POST', '/api/app/ble?cmd=inspect&addr=', 'I servizi di un dispositivo (addr=)'],
    ['GET', '/api/app/<id>', 'Stato di una app (state, error, detail, campi propri)'],
    ['POST', '/api/app/<id>?cmd=open', 'Apre la app'],
    ['POST', '/api/app/<id>?cmd=close', 'Chiude la app'],
    ['POST', '/api/input/tap?x=&y=', 'Tocco sul vetro in face unit (x 0..128, y -44.9..111); &ms= per tenerlo giù', null, '{"ok":true,"x":64,"y":0,"ms":0}'],
    ['POST', '/api/input/button?btn=pwr&kind=short', 'Pulsante laterale (boot/pwr, short/long)'],
  ]],
  ['Stream e news', [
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
  ]],
  ['CSI Radar', [
    ['GET', '/radar', 'Dashboard web standalone Sparky-CSI Radar (X-Z, X-Y, waterfall, respiro)'],
    ['GET', '/api/radar/state', 'Stato live dei 3 piani (SOL/P1/PT), sottoportanti e stima respiro'],
    ['GET', '/api/radar/config', 'Configurazione nodi TP-Link Deco, posizioni, soglie e flag in NVS'],
    ['POST', '/api/radar/config', 'Aggiorna e salva la configurazione nodi / soglie in NVS'],
    ['POST', '/api/radar/calibrate', 'Avvia calibrazione baseline 30 s (?sec=)'],
    ['GET', '/api/radar/scan', 'Scansiona BSSID Wi-Fi 2,4 GHz nelle vicinanze'],
    ['POST', '/api/radar/control', 'Comandi capture/pause (JSON {action:"start|stop|pause|resume"})'],
    ['GET', '/api/radar/export', 'Esporta storico CSI Radar in CSV (porta :81 /ws/radar per stream 8-10 Hz)'],
  ]],
];

const METHOD_CLASS = { GET: 'get', POST: 'post', DELETE: 'del' };

function tryable(method, path) {
  if (path.includes('<') || path.includes('*') || path.includes('?x=') || path.includes('?name=') ||
      path.includes('?path=') || path.includes('?ssid=') || path.includes('?since=') || path.includes('?i=') ||
      path.includes('?text=') || path.includes('?hours=') || path.includes('?addr=')) return false;
  return true;
}

export default App.register({
  id: 'api',
  label: 'API',
  icon: 'api',
  group: 'Sistema',
  hint: 'Tutti gli endpoint del robot, con esempi e prova',

  render() {
    return `
    <section class="panel">
      <div class="panel-h"><span class="h-icon">${icon('api')}</span><h2>HTTP API</h2>
        <span class="h-actions"><button class="sm" id="btnCopy">Copia come markdown</button></span>
      </div>
      <div class="panel-b">
        <p class="small muted" style="margin-top:0">URL base <code>http://&lt;ip-del-robot&gt;</code>. Tutto risponde JSON tranne la pagina, la copertina e il CSV. I gruppi sono collassabili; <b>Prova</b> chiama il device e mostra la risposta.</p>
        <div id="apiGroups"></div>
      </div>
    </section>`;
  },

  mount(root) {
    const box = root.querySelector('#apiGroups');
    box.innerHTML = GROUPS.map(([name, items]) => `
      <details class="api-group" style="border:1px solid var(--line);border-radius:10px;margin-bottom:10px;padding:6px 10px">
        <summary style="cursor:pointer;font-weight:600;padding:4px 0">${name} <span class="muted" style="font-weight:400">(${items.length})</span></summary>
        <table class="tbl" style="margin-top:6px">
          <tr><th>Metodo</th><th>Percorso</th><th>Cosa fa</th><th></th></tr>
          ${items.map(([m, p, d, req, res]) => `
            <tr>
              <td><span class="pill ${m === 'GET' ? 'on' : ''}" style="padding:2px 8px;font-size:11px">${m}</span></td>
              <td class="mono">${p}</td>
              <td class="muted">${d}
                ${req ? `<pre class="mono" style="white-space:pre-wrap;margin:4px 0 0;font-size:11px">req ${req}</pre>` : ''}
                ${res ? `<pre class="mono" style="white-space:pre-wrap;margin:2px 0 0;font-size:11px">res ${res}</pre>` : ''}
                <pre class="mono api-out" style="display:none;white-space:pre-wrap;margin:4px 0 0;font-size:11px"></pre>
              </td>
              <td>${tryable(m, p) ? `<button class="sm" data-m="${m}" data-p="${p}">Prova</button>` : ''}</td>
            </tr>`).join('')}
        </table>
      </details>`).join('');

    box.querySelectorAll('button[data-m]').forEach((b) => {
      b.addEventListener('click', async () => {
        const m = b.dataset.m, p = b.dataset.p;
        const out = b.closest('tr').querySelector('.api-out');
        out.style.display = 'block';
        out.textContent = '...';
        try {
          const r = await fetch(p, m === 'GET' ? {} : { method: m });
          const t = await r.text();
          out.textContent = `${r.status} ${t.slice(0, 400)}`;
        } catch (e) {
          out.textContent = 'errore: ' + e.message;
        }
      });
    });

    root.querySelector('#btnCopy').addEventListener('click', async () => {
      const md = '# API del robot\n\n' + GROUPS.map(([g, items]) =>
        `## ${g}\n` + items.map(([m, p, d]) => `- \`${m} ${p}\` — ${d}`).join('\n')).join('\n\n');
      try {
        await navigator.clipboard.writeText(md);
        App.toast('Copiato', 'ok', 1200);
      } catch (e) {
        App.toast('copia non disponibile', 'err');
      }
    });
  },
});
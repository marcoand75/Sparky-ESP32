// Project info, GitHub Releases update checker, author attribution, and third-party notices.

import App, { esc, icon } from '../app.js';

function mb(bytes) {
  if (!bytes) return '';
  if (bytes < 1024 * 1024) return Math.max(1, Math.round(bytes / 1024)) + ' KB';
  return (bytes / (1024 * 1024)).toFixed(2) + ' MB';
}

function parseNotes(body) {
  return String(body || '')
    .split('\n')
    .map((l) => l.trim())
    .filter((l) => l.startsWith('- '))
    .map((l) => l.slice(2).replace(/\*\*(.*?)\*\*/g, '$1').replace(/`([^`]+)`/g, '$1').trim())
    .slice(0, 6);
}

export default App.register({
  id: 'about',
  label: 'Informazioni',
  icon: 'info',
  group: 'Sistema',
  hint: 'Progetto, aggiornamenti GitHub, autore, licenze e attribuzioni',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('info')}</span><h2>Sparky-ESP32</h2></div>
        <div class="panel-b">
          <p class="small" style="margin-top:0">Desktop robot su <b>ESP32-S3</b> (Waveshare AMOLED touch 368×448): viso vettoriale reattivo, assistente vocale, push-to-talk, lettore MP3, galleria foto, Game Boy, feed RSS, BLE Scanner, Sparky-CSI Radar e console web locale.</p>
          <p class="small muted">Tutto gira sul dispositivo: nessun cloud richiesto (l'assistente supporta Gemini o server locali OpenAI-compatibili / AiLocalVoiceServer).</p>
          <div class="rows" style="margin-top:10px">
            <div class="row"><span class="r-label">Versione firmware</span><span class="pill" id="abVer">—</span></div>
            <div class="row"><span class="r-label">Commit build</span><span class="mono" id="abBuild">—</span></div>
            <div class="row"><span class="r-label">Sito progetto</span><a href="https://marcoand75.github.io/Sparky-ESP32/" target="_blank" rel="noopener noreferrer">marcoand75.github.io/Sparky-ESP32</a></div>
            <div class="row"><span class="r-label">Download &amp; Flash</span><a href="https://marcoand75.github.io/Sparky-ESP32/download.html" target="_blank" rel="noopener noreferrer">download.html</a></div>
            <div class="row"><span class="r-label">Repository</span><a href="https://github.com/marcoand75/Sparky-ESP32" target="_blank" rel="noopener noreferrer">github.com/marcoand75/Sparky-ESP32</a></div>
          </div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h">
          <span class="h-icon">${icon('wifi')}</span><h2>Aggiornamenti GitHub</h2>
          <span class="h-actions"><button class="sm primary" id="btnCheckUpd">Controlla ora</button></span>
        </div>
        <div class="panel-b">
          <div class="rows">
            <div class="row"><span class="r-label">Stato release</span><span class="pill" id="updStatusPill">—</span></div>
            <div class="row"><span class="r-label">Ultima su GitHub</span><span class="mono" id="updLatest">—</span></div>
            <div class="row">
              <span class="r-label">Controlla automaticamente all'avvio <small>Solo dal browser verso GitHub Releases</small></span>
              <label class="switch"><input id="chkAutoUpd" type="checkbox"><i></i></label>
            </div>
          </div>
          <div id="updBox" style="margin-top:10px"></div>
          <p class="small muted" style="margin:10px 0 0">Lo schema partizioni singolo da 6 MB disabilita l'OTA wireless: per aggiornare usa il pacchetto USB (<code>flash.bat</code> / <code>flash.ps1</code> / <code>esptool</code>) oppure <code>pio run -t upload</code>.</p>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('assistant')}</span><h2>Sviluppatore e collegamenti</h2></div>
        <div class="panel-b">
          <div class="rows">
            <div class="row"><span class="r-label">Autore</span><span>Marco Andreacchio (<a href="https://github.com/marcoand75" target="_blank" rel="noopener noreferrer">@marcoand75</a>)</span></div>
            <div class="row"><span class="r-label">Sito principale</span><a href="https://marcoand75.github.io/" target="_blank" rel="noopener noreferrer">marcoand75.github.io</a></div>
            <div class="row"><span class="r-label">Email</span><a href="mailto:marcoand75@gmail.com">marcoand75@gmail.com</a></div>
            <div class="row"><span class="r-label">Licenza</span><a href="https://github.com/marcoand75/Sparky-ESP32/blob/main/LICENSE" target="_blank" rel="noopener noreferrer">MIT License</a></div>
            <div class="row"><span class="r-label">Segnalazioni</span><a href="https://github.com/marcoand75/Sparky-ESP32/issues" target="_blank" rel="noopener noreferrer">GitHub Issues</a></div>
          </div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('files')}</span><h2>Licenze e attribuzioni</h2></div>
        <div class="panel-b">
          <p class="small" style="margin-top:0">Copyright © 2026 Marco Andreacchio (marcoand75) — rilasciato sotto licenza <b>MIT</b>.</p>
          <p class="small muted">Componenti e librerie open-source integrate o supportate dal progetto:</p>
          <ul class="small muted" style="margin:6px 0 8px; padding-left:18px; line-height:1.5">
            <li>Arduino-ESP32 &amp; Espressif ESP-SR (Apache-2.0 / MIT)</li>
            <li>ArduinoJson (MIT), WebSockets (LGPL-2.1), NimBLE-Arduino (Apache-2.0)</li>
            <li>Arduino_GFX (MIT), PNGdec &amp; JPEGDEC (Apache-2.0), minimp3 (CC0)</li>
            <li>Peanut-GB &amp; minigb_apu (MIT), Chart.js (MIT), raylib (zlib, emulatore)</li>
          </ul>
          <a class="sm" href="https://github.com/marcoand75/Sparky-ESP32/blob/main/THIRD-PARTY-NOTICES.txt" target="_blank" rel="noopener noreferrer">Apri THIRD-PARTY-NOTICES.txt ↗</a>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const abVer = root.querySelector('#abVer');
    const abBuild = root.querySelector('#abBuild');
    const pill = root.querySelector('#updStatusPill');
    const latestEl = root.querySelector('#updLatest');
    const box = root.querySelector('#updBox');
    const chk = root.querySelector('#chkAutoUpd');
    const btn = root.querySelector('#btnCheckUpd');

    if (chk) {
      let enabled = true;
      try { enabled = localStorage.getItem('sparky-auto-upd') !== '0'; } catch (e) {}
      chk.checked = enabled;
      chk.addEventListener('change', () => {
        try { localStorage.setItem('sparky-auto-upd', chk.checked ? '1' : '0'); } catch (e) {}
      });
    }

    const renderVersion = (d) => {
      if (!d) return;
      if (abVer) abVer.textContent = d.version || d.fw || '1.2.0';
      if (abBuild) abBuild.textContent = d.build || '—';
    };

    if (App.state.version) {
      renderVersion(App.state.version);
    } else {
      try {
        const d = await App.get('/api/version');
        App.state.version = d;
        renderVersion(d);
      } catch (e) {}
    }

    const renderUpd = (info) => {
      if (!info) {
        if (pill) { pill.className = 'pill'; pill.textContent = 'Non verificato'; }
        return;
      }
      if (info.status === 'available') {
        if (pill) { pill.className = 'pill err'; pill.textContent = 'Aggiornamento disponibile'; }
        if (latestEl) latestEl.textContent = 'v' + info.latest;
      } else if (info.status === 'current') {
        if (pill) { pill.className = 'pill on'; pill.textContent = 'Aggiornato'; }
        if (latestEl) latestEl.textContent = 'v' + info.latest;
      } else {
        if (pill) { pill.className = 'pill'; pill.textContent = 'Offline / LAN'; }
        if (latestEl) latestEl.textContent = '—';
      }

      if (!box) return;
      if (info.status === 'offline') {
        box.innerHTML = `<p class="small muted" style="margin:0">Nessun accesso a GitHub Releases da questo browser (connettività internet assente o LAN isolata).</p>`;
        return;
      }
      const notes = parseNotes(info.body);
      const assets = (info.assets || []).filter((a) => /kit\.zip|merged\.bin|firmware\.bin|SHA256SUMS/i.test(a.name));
      box.innerHTML = `
        <div class="btns">
          ${assets.slice(0, 4).map((a) => `<a class="sm" style="padding:5px 9px;border:1px solid var(--line);border-radius:8px;text-decoration:none" href="${esc(a.url)}" target="_blank" rel="noopener noreferrer">⬇ ${esc(a.name)}${a.size ? ' (' + mb(a.size) + ')' : ''}</a>`).join('')}
          <a class="sm" style="padding:5px 9px;border:1px solid var(--line);border-radius:8px;text-decoration:none" href="${esc(info.url)}" target="_blank" rel="noopener noreferrer">GitHub Release ↗</a>
        </div>
        ${notes.length ? `<ul class="upd-notes">${notes.map((n) => `<li>${esc(n)}</li>`).join('')}</ul>` : ''}
      `;
    };

    renderUpd(App.state.ghUpdate || null);
    if (!App.state.ghUpdate && App._updPromise) {
      if (pill) { pill.className = 'pill'; pill.textContent = 'Verifica...'; }
      App._updPromise.then((info) => {
        if (document.body.contains(pill)) renderUpd(info);
      });
    }
    if (btn) {
      btn.addEventListener('click', async () => {
        if (pill) { pill.className = 'pill'; pill.textContent = 'Verifica...'; }
        const info = await App.checkUpdates(true);
        renderUpd(info);
      });
    }
  },
});

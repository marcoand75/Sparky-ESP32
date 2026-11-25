// The information about the project: what it is, who made it, a mini README and the
// licence. A quiet page, separate from the device dashboard (Info): this is about the
// project itself, not the live status.

import App, { icon } from '../app.js';

export default App.register({
  id: 'about',
  label: 'Informazioni',
  icon: 'info',
  group: 'Sistema',
  hint: 'Il progetto, lo sviluppatore, mini README e licenza',

  render() {
    return `
    <div class="grid cols-2">
      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('info')}</span><h2>Sparky-ESP32</h2></div>
        <div class="panel-b">
          <p class="small" style="margin-top:0">Desktop robot su <b>ESP32-S3</b> con schermo AMOLED touch rotondo: un viso che cambia espressione, assistente vocale, push-to-talk, musica da SD, galleria foto, notizie RSS, scanner BLE e una completa interfaccia web servita dal robot stesso.</p>
          <p class="small muted">Tutto gira sul dispositivo: il firmware è il prodotto, la pagina web è solo un telecomando. Nessun cloud richiesto (l'assistente può usare un server OpenAI-compatibile locale o Gemini).</p>
          <div class="rows" style="margin-top:10px">
            <div class="row"><span class="r-label">Versione firmware</span><span class="pill" id="abVer">—</span></div>
            <div class="row"><span class="r-label">Repository</span><a href="https://github.com/marcoand75/Sparky-ESP32" target="_blank" rel="noopener">github.com/marcoand75/Sparky-ESP32</a></div>
          </div>
        </div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('assistant')}</span><h2>Sviluppatore</h2></div>
        <div class="panel-b">
          <div class="rows">
            <div class="row"><span class="r-label">Autore</span><span>Marco Andreacchio</span></div>
            <div class="row"><span class="r-label">Email</span><span>marcoand75@gmail.com</span></div>
            <div class="row"><span class="r-label">Licenza</span><span>MIT License</span></div>
          </div>
        </div>
      </section>

      <section class="panel span-2">
        <div class="panel-h"><span class="h-icon">${icon('files')}</span><h2>Mini README</h2></div>
        <div class="panel-b">
          <p class="small" style="margin-top:0"><b>Sparky-ESP32</b> — the desktop robot. Un piccolo compagno da scrivania costruito su ESP32-S3 con AMOLED touch rotondo.</p>
          <ul class="small muted" style="margin:8px 0 0; padding-left:18px">
            <li>Viso animato con espressioni e animazioni (atti).</li>
            <li>Assistente vocale (Gemini o profilo OpenAI-compatibile), push-to-talk.</li>
            <li>Musica da SD, galleria foto, notizie RSS, scanner BLE.</li>
            <li>Interfaccia web completa servita dal robot (nessun cloud richiesto).</li>
          </ul>
          <p class="small muted" style="margin-top:10px">Licenza MIT — Copyright (c) 2026 marcoand75. Permission is hereby granted, free of charge, to any person obtaining a copy of this software to deal in the Software without restriction.</p>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const v = root.querySelector('#abVer');
    if (v) {
      try {
        const d = await App.get('/api/version');
        v.textContent = (d && (d.version || d.fw || d.build)) ? (d.version || d.fw || d.build) : '—';
      } catch (e) {
        v.textContent = '—';
      }
    }
  },
});
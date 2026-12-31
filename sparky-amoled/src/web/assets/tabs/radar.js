// Integrated Sparky-CSI Radar tab inside Sparky's main web interface.
// Embeds the standalone /radar dashboard and forwards language state cleanly.

import App, { icon } from '../app.js';
import { getLang } from '../i18n.js';

export default App.register({
  id: 'radar',
  label: 'CSI Radar',
  icon: 'radar',
  group: 'Robot',
  hint: 'Rilevamento RF multi-piano (SOL / P1 / PT), presenza e respiro via Wi-Fi CSI',

  render() {
    const lang = getLang();
    return `
    <div class="panel" style="overflow:hidden">
      <div class="panel-h">
        <span class="h-icon">${icon('radar')}</span>
        <h2>Sparky-CSI Radar (Geometria Multi-Piano)</h2>
        <span class="h-actions">
          <a class="sm" href="/radar?lang=${lang}" target="_blank" rel="noopener" style="padding:5px 10px;border:1px solid var(--line);border-radius:8px;text-decoration:none">Apri a schermo intero ↗</a>
        </span>
      </div>
      <div class="panel-b" style="padding:0">
        <iframe id="radarFrame" src="/radar?lang=${lang}" title="Sparky-CSI Radar" style="width:100%;height:78vh;min-height:620px;border:0;background:#05070d;display:block"></iframe>
      </div>
    </div>`;
  },
});

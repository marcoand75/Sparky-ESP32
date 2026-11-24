// The statistics: the KPIs of the device, the volume over time, the types of event,
// the details that come back more often and the power of the session.
// The charts are Chart.js, loaded only when this tab is opened.

import App, { icon, esc, up } from '../app.js';

let chartPromise = null;
function chart() {
  if (window.Chart) return Promise.resolve(window.Chart);
  if (!chartPromise) {
    chartPromise = new Promise((resolve, reject) => {
      const s = document.createElement('script');
      s.src = '/app/chart.umd.min.js';
      s.onload = () => resolve(window.Chart);
      s.onerror = () => reject(new Error('Chart.js non caricato'));
      document.head.appendChild(s);  // (a script that is not in the page never runs)
    });
  }
  return chartPromise;
}

const cssVar = (name) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();

export default App.register({
  id: 'stats',
  label: 'Statistiche',
  icon: 'stats',
  group: 'Dispositivo',
  hint: 'Cosa è successo, quanto spesso e con quanta energia',

  render() {
    return `
    <div class="kpis" style="margin-bottom:14px">
      <div class="kpi accent"><span>Eventi</span><b id="kEvents">—</b></div>
      <div class="kpi"><span>Eventi / ora</span><b id="kPerHour">—</b></div>
      <div class="kpi"><span>Fascia più attiva</span><b id="kBusy">—</b></div>
      <div class="kpi"><span>Dettaglio top</span><b id="kTop2">—</b></div>
      <div class="kpi teal"><span>Uptime</span><b id="kUp">—</b></div>
      <div class="kpi"><span>Heap libero / min</span><b id="kHeap">—</b></div>
      <div class="kpi"><span>Wi-Fi</span><b id="kRssi">—</b></div>
      <div class="kpi amber"><span>Pila</span><b id="kPwr">—</b></div>
      <div class="kpi"><span>Storage</span><b id="kSd">—</b></div>
    </div>

    <div class="grid cols-2">
      <section class="panel span-2">
        <div class="panel-h"><span class="h-icon">${icon('stats')}</span><h2>Volume nel tempo</h2>
          <span class="h-actions">
            <span class="small muted" id="rangeLbl"></span>
            <select id="stRange" style="width:auto;padding:4px 8px">
              <option value="1">1 ora</option>
              <option value="6">6 ore</option>
              <option value="24" selected>24 ore</option>
              <option value="72">3 giorni</option>
              <option value="168">7 giorni</option>
              <option value="720">30 giorni</option>
            </select>
          </span>
        </div>
        <div class="panel-b"><div style="position:relative;height:260px"><canvas id="chTime"></canvas></div></div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('stats')}</span><h2>Tipi di evento</h2></div>
        <div class="panel-b"><div style="position:relative;height:240px"><canvas id="chTypes"></canvas></div></div>
      </section>

      <section class="panel">
        <div class="panel-h"><span class="h-icon">${icon('stats')}</span><h2>Dettagli più frequenti</h2></div>
        <div class="panel-b"><div style="position:relative;height:240px"><canvas id="chTop"></canvas></div></div>
      </section>

      <section class="panel span-2">
        <div class="panel-h"><span class="h-icon">${icon('stats')}</span><h2>Ripartizione per tipo</h2></div>
        <div class="panel-b"><table class="tbl" id="stTable"></table></div>
      </section>

      <section class="panel span-2">
        <div class="panel-h"><span class="h-icon">${icon('brightness')}</span><h2>Potenza della sessione</h2></div>
        <div class="panel-b"><div style="position:relative;height:240px"><canvas id="chPwr"></canvas></div></div>
      </section>

      <section class="panel span-2">
        <div class="panel-h"><span class="h-icon">${icon('news')}</span><h2>Ultimi eventi</h2>
          <span class="h-actions"><a class="btn-like" href="/api/stats/export"><button class="sm" type="button">Scarica CSV</button></a></span>
        </div>
        <div class="panel-b"><div class="list" id="recent"></div></div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);
    const set = (id, v) => { const e = $id(id); if (e) e.textContent = v; };
    let hours = Number($id('stRange').value) || 24;
    let charts = App._charts = {};
    let C = null;
    try { C = await chart(); } catch (e) { /* no charts, the tables still work */ }

    const colors = () => ({
      ink: cssVar('--ink') || '#e9eef8',
      muted: cssVar('--muted') || '#8d9ab0',
      line: cssVar('--line') || '#232c3c',
      accent: cssVar('--accent') || '#4c8dff',
      teal: cssVar('--teal') || '#37d4a0',
      surface: cssVar('--surface') || '#141a24',
    });

    const baseOptions = (c) => ({
      responsive: true,
      maintainAspectRatio: false,
      animation: { duration: 220 },
      plugins: { legend: { display: false } },
      scales: {
        x: { ticks: { color: c.muted, maxTicksLimit: 12 }, grid: { display: false } },
        y: { ticks: { color: c.muted }, grid: { color: c.line }, beginAtZero: true },
      },
    });

    const fmtSlot = (i, d) => {
      if (!d || !d.clock) return 'fascia ' + (i + 1);
      const sec = d.bucketSec || 3600;
      const t0 = (Date.now() / 1000) - hours * 3600 + i * sec;
      const t = new Date(t0 * 1000);
      if (sec >= 86400) return String(t.getDate()).padStart(2, '0') + '/' + String(t.getMonth() + 1).padStart(2, '0');
      return String(t.getHours()).padStart(2, '0') + ':' + String(t.getMinutes()).padStart(2, '0');
    };

    const draw = async () => {
      let d = null, inf = null, pd = null;
      try { d = await App.get('/api/stats?hours=' + hours); } catch (e) { /* the device is not there */ }
      try { inf = await App.get('/api/info'); } catch (e) { /* same */ }
      try { pd = await App.get('/api/power'); } catch (e) { /* same */ }

      const total = d ? (d.total || 0) : 0;
      set('kEvents', String(total));
      set('kPerHour', d ? String(d.perHour || 0) : '-');
      const sec = (d && d.bucketSec) || 3600;
      if (d && d.busiest) set('kBusy', fmtSlot(d.busiestIdx, d) + ' · ' + d.busiest);
      const top0 = d && d.top && d.top.length ? d.top[0] : null;
      set('kTop2', top0 ? (top0.name + ' · ' + top0.count) : '-');
      if (inf) {
        set('kUp', up(inf.uptime || 0));
        set('kHeap', (inf.heapKb !== undefined ? inf.heapKb : '?') + ' / ' + (inf.heapMinKb !== undefined ? inf.heapMinKb : '?') + ' KB');
        set('kRssi', (inf.ssid || '-') + ' ' + (inf.rssi || 0) + ' dBm');
        const p = inf.battValid
          ? (inf.battPct + '%' + (inf.battCharging ? ' chg' : (inf.battUsb ? ' usb' : ' batt')))
          : 'n/a';
        set('kPwr', p);
        set('kSd', inf.sdTotalMb ? (inf.sdUsedMb + ' / ' + inf.sdTotalMb + ' MB') : '-');
      }
      const lbl = $id('rangeLbl');
      if (lbl) lbl.textContent = 'ultime ' + hours + ' ore';

      if (!C) return;
      const c = colors();
      Chart.defaults.color = c.muted;
      Chart.defaults.font.family = getComputedStyle(document.body).fontFamily;

      const labels = (d && d.buckets ? d.buckets : []).map((_, i) => fmtSlot(i, d));
      const data = (d && d.buckets) || [];
      if (charts.time) charts.time.destroy();
      if ($id('chTime')) {
        charts.time = new C($id('chTime'), {
          type: 'bar',
          data: { labels, datasets: [{ data, backgroundColor: c.accent, borderRadius: 4 }] },
          options: baseOptions(c),
        });
      }

      const types = (d && d.types ? d.types : []).slice().sort((a, b) => b.count - a.count);
      const top = (d && d.top ? d.top : []).slice().sort((a, b) => b.count - a.count).slice(0, 8);
      const palette = ['#4c8dff', '#37d4a0', '#ffb648', '#ff5f6d', '#a98bff', '#35e0ff', '#ffd84a', '#ff5a96'];

      if (charts.types) charts.types.destroy();
      if ($id('chTypes')) {
        charts.types = new C($id('chTypes'), {
          type: 'doughnut',
          data: {
            labels: types.map((t) => t.type),
            datasets: [{ data: types.map((t) => t.count), backgroundColor: palette, borderWidth: 0 }],
          },
          options: {
            responsive: true, maintainAspectRatio: false,
            plugins: { legend: { position: 'right', labels: { color: c.ink, boxWidth: 10 } } },
          },
        });
      }

      if (charts.top) charts.top.destroy();
      if ($id('chTop')) {
        charts.top = new C($id('chTop'), {
          type: 'bar',
          data: {
            labels: top.map((t) => t.name),
            datasets: [{ data: top.map((t) => t.count), backgroundColor: c.teal, borderRadius: 4 }],
          },
          options: {
            indexAxis: 'y',
            responsive: true, maintainAspectRatio: false,
            plugins: { legend: { display: false } },
            scales: {
              x: { ticks: { color: c.muted }, grid: { color: c.line } },
              y: { ticks: { color: c.ink }, grid: { display: false } },
            },
          },
        });
      }

      const tbl = $id('stTable');
      if (tbl) {
        const sum = types.reduce((a, t) => a + t.count, 0) || 1;
        tbl.innerHTML =
          '<tr><th>Tipo</th><th style="text-align:right">Eventi</th><th style="text-align:right">Quota</th><th>Barra</th></tr>' +
          types.map((t) => {
            const pct = (t.count * 100) / sum;
            return `<tr><td>${esc(t.type)}</td>
              <td style="text-align:right">${t.count}</td>
              <td style="text-align:right">${pct.toFixed(1)}%</td>
              <td style="width:45%"><div style="height:6px;border-radius:3px;background:var(--surface-3)"><div style="height:6px;border-radius:3px;width:${pct.toFixed(1)}%;background:${c.accent}"></div></div></td></tr>`;
          }).join('') || '<tr><td class="muted">nessun evento nell\'intervallo</td></tr>';
      }

      const P = (pd && pd.power) || [];
      if ($id('kPwr') && P.length && !(inf && inf.battValid)) {
        set('kPwr', P[P.length - 1].pct + '%');
      }
      if (charts.pwr) charts.pwr.destroy();
      if (C && P.length && $id('chPwr')) {
        charts.pwr = new C($id('chPwr'), {
          data: {
            labels: P.map((p) => up(p.up)),
            datasets: [
              { type: 'line', label: 'batteria %', data: P.map((p) => p.pct), borderColor: c.teal, backgroundColor: c.teal, yAxisID: 'y', tension: 0.3, pointRadius: 0 },
              { type: 'bar', label: 'mA', data: P.map((p) => p.ma), backgroundColor: c.accent, yAxisID: 'y1' },
            ],
          },
          options: {
            responsive: true, maintainAspectRatio: false,
            plugins: { legend: { labels: { color: c.ink } } },
            scales: {
              x: { ticks: { color: c.muted, maxTicksLimit: 8 }, grid: { display: false } },
              y: { position: 'left', ticks: { color: c.teal }, grid: { color: c.line } },
              y1: { position: 'right', ticks: { color: c.muted }, grid: { display: false } },
            },
          },
        });
      }

      const rc = $id('recent');
      if (rc) {
        let ss = null;
        try { ss = await App.get('/api/stats'); } catch (e) { /* same */ }
        rc.innerHTML = '';
        for (const e of ((ss && ss.recent) || [])) {
          const row = document.createElement('div');
          row.className = 'item';
          row.innerHTML = `<span class="nm"><b>${e.up}s</b> ${esc(e.type)} ${esc(e.detail)}</span><span class="meta">${Number(e.value).toFixed(2)}</span>`;
          rc.appendChild(row);
        }
        if (!rc.childElementCount) rc.innerHTML = '<p class="muted">nessun evento recente</p>';
      }
    };

    $id('stRange').addEventListener('change', (e) => {
      hours = Number(e.target.value) || 24;
      draw();
    });

    // One-shot load on mount; charts redraw only when the user changes the range
    // or the theme switches. No background polling.
    await draw();

    // the theme changes the colors of the charts
    App._statsTheme = () => draw();
  },

  unmount() {
    App._statsTheme = null;
    for (const k of Object.keys(App._charts || {})) {
      try { App._charts[k].destroy(); } catch (e) { /* already gone */ }
    }
    App._charts = null;
  },

  // the charts live here so the unmount can destroy them
  theme() { if (App._statsTheme) App._statsTheme(); },
});
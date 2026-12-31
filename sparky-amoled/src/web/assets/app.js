// The core of the page: the shell (the rail of icons and the top bar), the router
// between the tabs, the client of the API and the little helpers every tab uses.
//
// The tabs are modules - one file per tab in ./tabs - and each one calls
// App.register(). Nothing here knows what a tab does: it gives it a place, a title
// and an icon, and shows it.
//
// They are imported at the end of start(), not at the top of this file: a tab reads
// App.register() while it is being evaluated, and App does not exist until this
// module has been evaluated.

// ---- the icons ---------------------------------------------------------------------
// Thin, rounded strokes: the same weight everywhere, so the rail reads as one set.

import { setLang, startI18n } from './i18n.js';

const ICONS = {
  brain:
    '<path d="M9.2 9.2a3 3 0 1 1-2.4 4.8"/><path d="M14.8 9.2a3 3 0 1 0 2.4 4.8"/><path d="M12 14.2v1.6"/><path d="M8.2 18.2c1 .9 2.4 1.4 3.8 1.4s2.8-.5 3.8-1.4"/><path d="M9.2 9.2h.01M14.8 9.2h.01"/>',
  settings:
    '<path d="M4 7h9M17 7h3M4 17h3M11 17h9"/><circle cx="15" cy="7" r="2"/><circle cx="9" cy="17" r="2"/>',
  info: '<circle cx="12" cy="12" r="8.5"/><path d="M12 11v5"/><path d="M12 8h.01"/>',
  tools:
    '<path d="M14.7 6.3a3.6 3.6 0 0 0 4.9 4.9l-8 8a2.6 2.6 0 0 1-3.7-3.7z"/><path d="M14.7 6.3 18 3"/>',
  mp3: '<circle cx="7" cy="18" r="2.4"/><circle cx="17" cy="16" r="2.4"/><path d="M9.4 18V6.6L19.4 4.6V16"/>',
  stats:
    '<path d="M4 20V10M10 20V4M16 20v-7M22 20H2"/>',
  files:
    '<path d="M3 7.5A1.5 1.5 0 0 1 4.5 6h4l2 2.4h7A1.5 1.5 0 0 1 19 10v7.5A1.5 1.5 0 0 1 17.5 19h-13A1.5 1.5 0 0 1 3 17.5z"/>',
  assistant:
    '<path d="M12 3.5 13.6 9l5.4 1.6-5.4 1.6L12 17.6l-1.6-5.4L5 10.6 10.4 9z"/><path d="M18.5 16.5 19 18l1.5.5L19 19l-.5 1.5L18 19l-1.5-.5L18 18z"/>',
  api: '<path d="M8.5 8.5 5 12l3.5 3.5M15.5 8.5 19 12l-3.5 3.5M13.5 5.5l-3 13"/>',
  chat:
    '<path d="M20 12.5a7 7 0 0 1-7 7H8l-4 2.5.8-4A7 7 0 0 1 4 12.5 7 7 0 0 1 11 5.5h2a7 7 0 0 1 7 7z"/>',
  conn: '<path d="M2.5 8.5a15 15 0 0 1 19 0M5.5 12a10.5 10.5 0 0 1 13 0M8.5 15.5a6 6 0 0 1 7 0"/><path d="M12 19h.01"/>',
  news: '<rect x="3.5" y="5" width="17" height="14.5" rx="1.6"/><path d="M7 9h4M7 12.5h4M7 16h4M14 9.5h3.5M14 13h3.5M14 16h3.5"/>',
  streams:
    '<rect x="3" y="6" width="12.5" height="12" rx="2"/><path d="M15.5 10.5 21 7.5v9l-5.5-3z"/>',
  screen:
    '<rect x="3.5" y="4.5" width="17" height="11" rx="1.6"/><path d="M9 20h6M12 15.5V20"/>',
  reboot:
    '<path d="M20 12a8 8 0 1 1-2.3-5.6"/><path d="M20 4.5V10h-5.4"/>',
  link: '<path d="M10 14a4 4 0 0 0 5.7 0l2.3-2.3a4 4 0 0 0-5.7-5.7L11 7.3"/><path d="M14 10a4 4 0 0 0-5.7 0L6 12.3a4 4 0 0 0 5.7 5.7L13 16.7"/>',
  unlink: '<path d="M15 7l2-2M9 17l-2 2M4 4l16 16"/>',
  sun: '<circle cx="12" cy="12" r="4"/><path d="M12 2.5v2M12 19.5v2M2.5 12h2M19.5 12h2M5.2 5.2l1.4 1.4M17.4 17.4l1.4 1.4M18.8 5.2l-1.4 1.4M6.6 17.4l-1.4 1.4"/>',
  moon: '<path d="M20 14.5A8.5 8.5 0 0 1 9.5 4 8.5 8.5 0 1 0 20 14.5z"/>',
  volume:
    '<path d="M4 9.5h3L12 5.5v13L7 14.5H4z"/><path d="M16 9a4 4 0 0 1 0 6"/>',
  brightness:
    '<circle cx="12" cy="12" r="3.6"/><path d="M12 3v2.2M12 18.8V21M3 12h2.2M18.8 12H21M5.6 5.6l1.6 1.6M16.8 16.8l1.6 1.6M18.4 5.6l-1.6 1.6M7.2 16.8l-1.6 1.6"/>',
  music:
    '<circle cx="7" cy="18" r="2.4"/><circle cx="17" cy="16" r="2.4"/><path d="M9.4 18V6.6L19.4 4.6V16"/>',
  play: '<path d="M8 5.5v13l11-6.5z"/>',
  stop: '<rect x="6.5" y="6.5" width="11" height="11" rx="1.4"/>',
  save: '<path d="M5 4.5h11L19.5 8v11.5h-15z"/><path d="M8.5 4.5v5h7v-5M8.5 19.5v-6h7v6"/>',
  trash: '<path d="M5 7h14M9 7V5h6v2M7 7l1 12h8l1-12"/>',
  upload: '<path d="M12 16V4.5M8 8l4-3.5 4 3.5M4.5 15v4.5h15V15"/>',
  folder: '<path d="M3 7.5A1.5 1.5 0 0 1 4.5 6h4l2 2.4h7A1.5 1.5 0 0 1 19 10v7.5A1.5 1.5 0 0 1 17.5 19h-13A1.5 1.5 0 0 1 3 17.5z"/>',
  plus: '<path d="M12 5v14M5 12h14"/>',
  up: '<path d="M12 19V5M6 11l6-6 6 6"/>',
  check: '<path d="M5 12.5 9.5 17 19 7"/>',
  close: '<path d="M6 6l12 12M18 6 6 18"/>',
  dot: '<circle cx="12" cy="12" r="8.5"/><circle cx="12" cy="12" r="3.2" fill="currentColor" stroke="none"/>',
  control:
    '<rect x="7.5" y="3" width="9" height="18" rx="2"/><circle cx="12" cy="7.5" r="1.4"/><path d="M10.3 11.5h.01M13.7 11.5h.01M10.3 14.5h.01M13.7 14.5h.01M10.3 17.5h.01M13.7 17.5h.01"/>',
  game:
    '<rect x="2.5" y="6" width="19" height="12" rx="2.2"/><path d="M7 10v4M5 12h4"/><circle cx="15.8" cy="10.8" r="1.2"/><circle cx="18" cy="13.2" r="1.2"/>',
  radar:
    '<circle cx="12" cy="12" r="9"/><circle cx="12" cy="12" r="5"/><path d="M12 12l6.2-6.2"/><circle cx="12" cy="12" r="1.4" fill="currentColor" stroke="none"/>',
};

// One icon as an SVG string (or an element, with iconEl()).
export function icon(name, cls = '') {
  const body = ICONS[name] || ICONS.dot;
  return `<svg${cls ? ` class="${cls}"` : ''} viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${body}</svg>`;
}

// ---- the small helpers -------------------------------------------------------------

export const $ = (sel, root = document) => root.querySelector(sel);
export const $$ = (sel, root = document) => Array.from(root.querySelectorAll(sel));

export function esc(s) {
  return String(s === undefined || s === null ? '' : s).replace(/[&<>"']/g, (c) => (
    { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]
  ));
}

export function bytes(n) {
  n = Number(n) || 0;
  if (n >= 1024 * 1024) return (n / 1024 / 1024).toFixed(1) + ' MB';
  if (n >= 1024) return (n / 1024).toFixed(1) + ' KB';
  return n + ' B';
}

export function up(seconds) {
  seconds = Math.max(0, Math.floor(Number(seconds) || 0));
  const d = Math.floor(seconds / 86400);
  const h = Math.floor((seconds % 86400) / 3600);
  const m = Math.floor((seconds % 3600) / 60);
  const s = seconds % 60;
  if (d) return `${d}g ${h}h ${String(m).padStart(2, '0')}m`;
  if (h) return `${h}h ${String(m).padStart(2, '0')}m`;
  if (m) return `${m}m ${String(s).padStart(2, '0')}s`;
  return `${s}s`;
}

export function clock(sec) {
  sec = Math.floor(Number(sec) || 0);
  return String(Math.floor(sec / 60)).padStart(2, '0') + ':' + String(sec % 60).padStart(2, '0');
}

// The colour of an expression (0xRRGGBB) as a CSS colour.
export function inkCss(ink) {
  return '#' + (Number(ink) & 0xffffff).toString(16).padStart(6, '0');
}

// A promise that waits for the page to be visible again.
export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// ---- the app -----------------------------------------------------------------------

const App = {
  tabs: [],
  current: null,
  state: {
    linked: true,
    info: null,
    screenOn: true,
    player: null,
  },

  // A tab: { id, label, icon, group, hint, render(), mount(root), unmount() }
  register(tab) {
    if (!tab || !tab.id) return;
    if (App.tabs.some((t) => t.id === tab.id)) return;
    App.tabs.push(tab);
    if (App.ready) App.buildRail();
  },

  // ---- the shell ----
  buildRail() {
    const rail = $('#rail');
    if (!rail) return;
    rail.innerHTML = '';
    let group = null;
    for (const tab of App.tabs) {
      if (tab.hidden) continue;  // a sub-tab shown inside a host, not in the rail
      if (tab.group && tab.group !== group) {
        group = tab.group;
        const sep = document.createElement('div');
        sep.className = 'rail-sep';
        rail.appendChild(sep);
      }
      const b = document.createElement('button');
      b.className = 'rail-btn';
      b.type = 'button';
      b.dataset.tab = tab.id;
      b.innerHTML = icon(tab.icon) + `<span class="rail-label">${esc(tab.label)}</span>`;
      b.setAttribute('aria-label', tab.label);
      b.addEventListener('click', () => App.go(tab.id));
      rail.appendChild(b);
    }
    // the tools that are not tabs, at the bottom
    const sep = document.createElement('div');
    sep.className = 'rail-sep';
    rail.appendChild(sep);
    rail.appendChild(App.railButton('sun', 'Tema chiaro / scuro', () => App.toggleTheme()));
    rail.appendChild(App.railButton('reboot', 'Riavvia il robot', () => App.reboot()));
  },

  railButton(iconName, label, onClick, cls = '') {
    const b = document.createElement('button');
    b.type = 'button';
    b.className = 'rail-btn' + (cls ? ' ' + cls : '');
    b.innerHTML = icon(iconName) + `<span class="rail-label">${esc(label)}</span>`;
    b.setAttribute('aria-label', label);
    b.addEventListener('click', onClick);
    return b;
  },

  // A tab that hosts several hidden sub-tabs with a segmented control on top: the
  // sub-tabs keep their own render()/mount(), the host shows one at a time. This is how
  // the rail stays short (Media = MP3 + Audio, Chat = Chat + Assistente) without losing
  // the per-area pages.
  host(id, label, iconName, group, hint, subIds) {
    const tab = {
      id, label, icon: iconName, group, hint,
      _root: null,
      _activeSub: null,
      render() {
        const subs = subIds.map((sid) => App.tabs.find((t) => t.id === sid)).filter(Boolean);
        const btns = subs
          .map((s, i) => `<button class="subtab${i ? '' : ' active'}" role="tab" aria-selected="${i ? 'false' : 'true'}" data-sub="${s.id}">${esc(s.label)}</button>`)
          .join('');
        const panes = subs
          .map((s, i) => `<div class="subpane${i ? '' : ' active'}" role="tabpanel" data-pane="${s.id}">${s.render ? s.render() : ''}</div>`)
          .join('');
        return `<div class="subnav" role="tablist">${btns}</div>${panes}`;
      },
      mount(root) {
        tab._root = root;
        const subs = subIds.map((sid) => App.tabs.find((t) => t.id === sid)).filter(Boolean);
        // Only the host's OWN sub-nav (a direct child): a sub-tab may have its own
        // .subtab controls inside (e.g. the Assistant mode switch) and those must not be
        // captured here — that emptied the pane and broke the switch.
        const nav = root.querySelector(':scope > .subnav');
        const tabs = nav ? Array.from(nav.querySelectorAll('.subtab')) : [];
        const activate = (sid) => {
          // Leaving a sub-tab stops it: a preview that keeps polling would hold the
          // single socket of the device while another page is open.
          const prev = tab._activeSub;
          if (prev && prev !== sid) {
            const old = subs.find((x) => x.id === prev);
            if (old && old.unmount) { try { old.unmount(); } catch (e) {} }
          }
          tab._activeSub = sid;
          tabs.forEach((b) => {
            const on = b.dataset.sub === sid;
            b.classList.toggle('active', on);
            b.setAttribute('aria-selected', on ? 'true' : 'false');
          });
          root.querySelectorAll(':scope > .subpane').forEach((p) => p.classList.toggle('active', p.dataset.pane === sid));
          const s = subs.find((x) => x.id === sid);
          const pane = root.querySelector(':scope > .subpane[data-pane="' + sid + '"]');
          if (s && pane) {
            if (!pane._mounted) {
              pane._mounted = true;
              if (s.mount) { try { s.mount(pane); } catch (e) { console.error(e); } }
            } else if (s.resume) {
              // It was already mounted (the DOM of the pane stays): it only has to
              // pick up where it stopped.
              try { s.resume(); } catch (e) {}
            }
          }
        };
        tabs.forEach((b) => b.addEventListener('click', () => activate(b.dataset.sub)));
        if (subs[0]) activate(subs[0].id);
      },
      unmount() {
        const sub = App.tabs.find((t) => t.id === tab._activeSub);
        if (sub && sub.unmount) { try { sub.unmount(); } catch (e) {} }
      },
    };
    App.register(tab);
  },

  // ---- the router ----
  go(id, opts = {}) {
    const tab = App.tabs.find((t) => t.id === id);
    if (!tab) return;
    if (App.current === tab && !opts.force) return;

    const prev = App.current;
    if (prev && prev.unmount) {
      try { prev.unmount(); } catch (e) { console.warn(e); }
    }
    if (prev) {
      const old = $('#tab-' + prev.id);
      if (old) old.classList.remove('active');
    }

    let section = $('#tab-' + tab.id);
    if (!section) {
      section = document.createElement('section');
      section.id = 'tab-' + tab.id;
      section.className = 'tab';
      $('#content').appendChild(section);
    }
    section.innerHTML = tab.render ? tab.render() : '';
    section.classList.add('active');
    App.current = tab;

    $$('.rail-btn[data-tab]').forEach((b) => b.classList.toggle('active', b.dataset.tab === tab.id));
    $('#pageTitle').textContent = tab.label;
    $('#pageHint').textContent = tab.hint || '';
    if (!opts.silent) {
      const h = '#' + tab.id;
      if (location.hash !== h) history.replaceState(null, '', h);
    }
    $('#content').scrollTop = 0;

    if (tab.mount) {
      try { tab.mount(section); } catch (e) { console.error(e); }
    }
    App.state.tab = tab.id;
  },

  // ---- the api ----
  async api(path, opts = {}) {
    const res = await fetch(path, Object.assign({ cache: 'no-store' }, opts));
    const text = await res.text();
    let data = null;
    try { data = text ? JSON.parse(text) : null; } catch (e) { data = text; }
    if (!res.ok) {
      const msg = (data && data.error) || `HTTP ${res.status}`;
      throw new Error(msg);
    }
    return data;
  },

  get(path) { return App.api(path); },

  async post(path, body) {
    return App.api(path, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: body === undefined ? undefined : JSON.stringify(body),
    });
  },

  // ---- the toast ----
  toast(msg, kind = '', ms = 1600) {
    let el = $('#toast');
    if (!el) {
      el = document.createElement('div');
      el.id = 'toast';
      el.className = 'toast';
      document.body.appendChild(el);
    }
    el.textContent = msg;
    el.className = 'toast show' + (kind ? ' ' + kind : '');
    clearTimeout(App._toastT);
    App._toastT = setTimeout(() => { el.className = 'toast' + (kind ? ' ' + kind : ''); }, ms);
  },

  flash() { App.toast('Salvato', 'ok', 1200); },

  // ---- the theme ----
  toggleTheme() {
    const cur = document.documentElement.dataset.theme === 'light' ? 'light' : 'dark';
    const next = cur === 'light' ? 'dark' : 'light';
    document.documentElement.dataset.theme = next;
    try { localStorage.setItem('sparky-theme', next); } catch (e) {}
    App.state.theme = next;
    if (App.current && App.current.theme) App.current.theme();
  },

  // ---- the device link ----
  setLinked(on) {
    App.state.linked = !!on;
    const b = $('#btnLink');
    if (b) {
      b.innerHTML = icon(on ? 'unlink' : 'link') + (on ? ' Disconnetti' : ' Riconnetti');
      b.classList.toggle('on', !on);
    }
    // No auto-timers: each tab starts its own polls when it needs them.
    if (!on) {
      App.stopTimers();
      const st = $('#hdrStatus');
      if (st) {
        st.className = 'pill off';
        st.innerHTML = '<span class="dot"></span>disconnesso';
      }
    } else {
      // On connect do ONE refresh of the top bar and player, no periodic polling.
      App.refreshHdrOne();
      App.refreshPlayerOne();
    }
  },

  startTimers() {
    App.stopTimers();
    if (!App.state.linked) return;
    App._t1 = setInterval(() => App.refreshHdrOne(), 5000);
    App._t2 = setInterval(() => App.refreshPlayerOne(), 2000);
  },

  stopTimers() {
    clearInterval(App._t1);
    clearInterval(App._t2);
    App._t1 = App._t2 = null;
  },

  // One-shot refresh of the top bar: no timer started, just a single fetch.
  async refreshHdrOne() {
    try {
      const d = await App.get('/api/info');
      App.state.info = d;
      const el = $('#hdrStatus');
      if (el) {
        const ok = navigator.onLine !== false;
        el.className = 'pill ' + (ok ? 'on' : 'off');
        el.innerHTML = `<span class="dot"></span>${esc(d.ip || '-')} · ${esc(d.time || '--:--')}`;
      }
      if (typeof d.screenOn === 'boolean') {
        App.state.screenOn = d.screenOn;
        const b = $('#btnScreen');
        if (b) {
          b.innerHTML = icon('screen');
          b.classList.toggle('on', d.screenOn);
          b.title = d.screenOn ? 'Spegni lo schermo' : 'Accendi lo schermo';
          b.setAttribute('aria-label', b.title);
        }
      }
      // Time left on the pack: only while the robot really runs on the battery (USB out,
      // not charging). The device computes the minutes once (batteryEtaMin), the same
      // number the glass shows next to the percentage.
      const etaEl = $('#hdrEta');
      if (etaEl) {
        const eta = Number(d.battEtaMin) || 0;
        const show = d.battUsb === false && !d.battCharging && eta > 0;
        etaEl.style.display = show ? '' : 'none';
        if (show) {
          const h = Math.floor(eta / 60), m = eta % 60;
          etaEl.innerHTML = `<span class="dot"></span>~${h > 0 ? h + 'h' + String(m).padStart(2, '0') : m + 'm'}`;
        }
      }
    } catch (e) { /* the robot is rebooting: the pill keeps the last state */ }
  },

  // One-shot refresh of the player line in the top bar.
  async refreshPlayerOne() {
    if (!App.state.linked) return;
    try {
      const d = await App.get('/api/music/status');
      App.state.player = d;
      const now = $('#playerNow');
      if (now) now.textContent = (d && d.music) ? d.music : 'Nessun brano';
      const el = $('#mp3Vol');
      if (d && typeof d.volume === 'number' && el && document.activeElement !== el) {
        el.value = d.volume;
        const lb = $('#mp3VolVal');
        if (lb) lb.textContent = d.volume + '%';
      }
      // the stop button lights up while something is playing (info only: no poll)
      const stop = $('#btnMp3Stop');
      if (stop) {
        const playing = !!(d && (d.playing || d.paused));
        stop.classList.toggle('on', playing);
        stop.title = playing ? 'Ferma MP3' : 'Nessun brano in riproduzione';
      }
    } catch (e) { /* nothing to show */ }
  },

  async screenToggle() {
    const next = !App.state.screenOn;
    try {
      const d = await App.post('/api/screen', { on: next });
      App.state.screenOn = !!d.on;
      await App.refreshHdrOne();
      App.toast(d.on ? 'Schermo acceso' : 'Schermo spento', '', 1200);
    } catch (e) { App.toast('errore: ' + e.message, 'err'); }
  },

  // The always-visible MP3 stop button in the top bar: stops whatever the player is
  // playing, from any tab, without needing to open the MP3 page.
  async stopMusic() {
    try {
      await App.post('/api/music/stop');
      App.toast('MP3 fermato', '', 1200);
      await App.refreshPlayerOne();
    } catch (e) { App.toast('errore: ' + e.message, 'err'); }
  },

  async reboot() {
    if (!confirm('Riavviare il robot?')) return;
    App.setLinked(false);
    const st = $('#hdrStatus');
    if (st) { st.className = 'pill err'; st.innerHTML = '<span class="dot"></span>riavvio...'; }
    App.post('/api/reboot').catch(() => {});
    let tries = 0;
    const t = setInterval(async () => {
      tries++;
      try {
        const r = await fetch('/api/info', { cache: 'no-store' });
        if (r.ok) {
          clearInterval(t);
          App.setLinked(true);
          if (App.current && App.current.mount) App.current.mount($('#tab-' + App.current.id));
          App.toast('Riconnesso', 'ok', 1400);
        }
      } catch (e) { /* not yet */ }
      if (tries > 36) {
        clearInterval(t);
        if (st) { st.className = 'pill err'; st.innerHTML = '<span class="dot"></span>offline'; }
      }
    }, 5000);
  },

  // ---- the quick levels of the top bar ----
  levelInput(key, value) {
    const lb = $('#' + (key === 'volume' ? 'volVal' : key === 'brightness' ? 'bVal' : 'mp3VolVal'));
    if (lb) lb.textContent = value + '%';
    clearTimeout(App._lvT[key]);
    App._lvT[key] = setTimeout(async () => {
      const body = {};
      body[key] = Number(value);
      try { await App.post('/api/levels', body); } catch (e) { /* the device will answer */ }
    }, 140);
  },

  // ---- the top bar ----
  buildTopbar() {
    const tools = $('#topTools');
    if (!tools) return;
    const fwVer = (App.state.version && App.state.version.version) ? App.state.version.version : '1.2.0';
    const fwBuild = (App.state.version && App.state.version.build) ? App.state.version.build : '';
    const verText = 'v' + fwVer;
    const verTitle = fwBuild ? `Firmware ${verText} · build ${fwBuild}` : `Firmware ${verText}`;
    tools.innerHTML = `
      <span class="version-chip" id="fwVerChip" title="${verTitle}">${verText}</span>
      <button class="upd-chip" id="updNavBadge" type="button" hidden title="Aggiornamento firmware disponibile su GitHub">Novità</button>
      <a class="brand-credit" href="https://github.com/marcoand75/Sparky-ESP32" target="_blank" rel="noopener noreferrer" title="Autore: Marco Andreacchio (marcoand75) · Repository GitHub Sparky-ESP32">
        <svg class="brand-gh-icon" viewBox="0 0 16 16" aria-hidden="true"><path fill="currentColor" d="M8 0C3.58 0 0 3.58 0 8c0 3.54 2.29 6.53 5.47 7.59.4.07.55-.17.55-.38 0-.19-.01-.82-.01-1.49-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82.64-.18 1.32-.27 2-.27.68 0 1.36.09 2 .27 1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48 0 1.07-.01 1.93-.01 2.2 0 .21.15.46.55.38A8.013 8.013 0 0016 8c0-4.42-3.58-8-8-8z"/></svg>
        <span class="brand-credit-author">marcoand75</span><span class="brand-credit-sep">/</span><span class="brand-credit-repo">Sparky-ESP32</span>
      </a>
      <a class="brand-credit brand-hub" href="https://marcoand75.github.io/" target="_blank" rel="noopener noreferrer" title="Sito principale Marco Andreacchio">marcoand75.github.io</a>
      <div class="quick" title="Volume">
        ${icon('volume')}
        <input id="vol" type="range" min="0" max="100" value="60" aria-label="Volume">
        <span class="quick-val" id="volVal">60%</span>
      </div>
      <div class="quick" title="Luminosità">
        ${icon('brightness')}
        <input id="b" type="range" min="5" max="100" value="80" aria-label="Luminosità">
        <span class="quick-val" id="bVal">80%</span>
      </div>
      <div class="quick" title="Volume MP3">
        ${icon('music')}
        <input id="mp3Vol" type="range" min="0" max="100" value="60" aria-label="Volume MP3">
        <span class="quick-val" id="mp3VolVal">60%</span>
      </div>
      <button id="btnMp3Stop" class="icon" title="Ferma MP3">${icon('stop')}</button>
      <span class="pill" id="hdrEta" style="display:none" title="Autonomia stimata con la carica attuale"><span class="dot"></span>…</span>
      <span class="pill" id="hdrStatus"><span class="dot"></span>…</span>
      <button id="btnScreen" class="icon" title="Schermo">${icon('screen')}</button>
      <button id="btnLink">${icon('unlink')} Disconnetti</button>
    `;

    $('#vol').addEventListener('input', (e) => App.levelInput('volume', e.target.value));
    $('#b').addEventListener('input', (e) => App.levelInput('brightness', e.target.value));
    $('#mp3Vol').addEventListener('input', (e) => App.levelInput('mp3Volume', e.target.value));
    $('#btnMp3Stop').addEventListener('click', () => App.stopMusic());
    $('#btnScreen').addEventListener('click', () => App.screenToggle());
    $('#btnLink').addEventListener('click', () => App.setLinked(!App.state.linked));
    const updBtn = $('#updNavBadge');
    if (updBtn) updBtn.addEventListener('click', () => App.go('about'));
    App.applyUpdateBadge();
  },

  cmpVer(a, b) {
    const parse = (s) => String(s || '0').replace(/^[vV]/, '').split(/[-+]/)[0].split('.').map((x) => parseInt(x, 10) || 0);
    const pa = parse(a), pb = parse(b);
    for (let i = 0; i < 3; i++) {
      const da = pa[i] || 0, db = pb[i] || 0;
      if (da !== db) return da > db ? 1 : -1;
    }
    return 0;
  },

  applyUpdateBadge() {
    const btn = $('#updNavBadge');
    if (!btn) return;
    const upd = App.state.ghUpdate;
    if (upd && upd.available && upd.latest) {
      btn.textContent = 'Agg. v' + upd.latest;
      btn.hidden = false;
    } else {
      btn.hidden = true;
    }
  },

  async checkUpdates(force = false) {
    const cacheKey = 'sparky-gh-release-v1';
    if (!force) {
      try {
        const raw = sessionStorage.getItem(cacheKey);
        if (raw) {
          const cached = JSON.parse(raw);
          if (cached && cached.ts && Date.now() - cached.ts < 15 * 60 * 1000) {
            App.state.ghUpdate = cached.info;
            App.applyUpdateBadge();
            return cached.info;
          }
        }
      } catch (e) {}
    }
    const cur = (App.state.version && App.state.version.version) ? App.state.version.version : '1.2.0';
    const ctrl = typeof AbortController !== 'undefined' ? new AbortController() : null;
    const timer = ctrl ? setTimeout(() => ctrl.abort(), 4500) : null;
    try {
      const res = await fetch('https://api.github.com/repos/marcoand75/Sparky-ESP32/releases/latest', {
        headers: { Accept: 'application/vnd.github+json' },
        signal: ctrl ? ctrl.signal : undefined,
      });
      if (timer) clearTimeout(timer);
      if (!res.ok) throw new Error('HTTP ' + res.status);
      const data = await res.json();
      const latest = String(data.tag_name || '').replace(/^[vV]/, '');
      const available = !!latest && App.cmpVer(latest, cur) > 0;
      const info = {
        status: available ? 'available' : 'current',
        current: cur,
        latest,
        available,
        name: data.name || data.tag_name || ('v' + latest),
        url: data.html_url || 'https://github.com/marcoand75/Sparky-ESP32/releases/latest',
        publishedAt: data.published_at || '',
        body: data.body || '',
        assets: Array.isArray(data.assets) ? data.assets.map((a) => ({
          name: a.name,
          size: a.size,
          url: a.browser_download_url,
        })) : [],
      };
      App.state.ghUpdate = info;
      try { sessionStorage.setItem(cacheKey, JSON.stringify({ ts: Date.now(), info })); } catch (e) {}
      App.applyUpdateBadge();
      return info;
    } catch (e) {
      if (timer) clearTimeout(timer);
      const info = { status: 'offline', current: cur, error: e && e.message ? e.message : 'offline', available: false };
      App.state.ghUpdate = info;
      App.applyUpdateBadge();
      return info;
    }
  },

  _lvT: {},

  // ---- the boot ----
  async start() {
    // the tabs: imported now, because their modules call App.register() as they are
    // evaluated and this module must be complete first
    await import('./tabs/index.js');

    // the theme before anything else, so there is no white flash
    let theme = 'dark';
    try { theme = localStorage.getItem('sparky-theme') || 'dark'; } catch (e) {}
    document.documentElement.dataset.theme = theme;
    App.state.theme = theme;

    App.buildTopbar();
    App.ready = true;
    App.buildRail();

    // the levels and the settings, once
    try {
      const [d, ver] = await Promise.all([
        App.get('/api/settings').catch(() => null),
        App.get('/api/version').catch(() => null),
      ]);
      if (d) {
        App.state.settings = d;
        const set = (id, v) => { const e = $('#' + id); if (e && v !== undefined) e.value = v; };
        set('vol', d.volume);
        set('b', d.brightness);
        const volVal = $('#volVal'); if (volVal) volVal.textContent = (d.volume || 0) + '%';
        const bVal = $('#bVal'); if (bVal) bVal.textContent = (d.brightness || 0) + '%';
      }
      if (ver) App.state.version = ver;
    } catch (e) { /* the device is not there yet */ }

    // The page has its own language (webLang), independent from the glass (lang).
    const langCode = App.state.settings && App.state.settings.webLang === 1 ? 'en' : 'it';
    try { localStorage.setItem('sparky-web-lang', langCode); } catch (e) {}
    setLang(langCode);
    startI18n();

    App.buildTopbar();
    try {
      if (localStorage.getItem('sparky-auto-upd') !== '0') {
        App._updPromise = App.checkUpdates(false);
      }
    } catch (e) {}
    // Connection established, but NO background polling starts here: each tab manages
    // its own polls manually, or triggers them by clicking a refresh button.
    App.refreshHdrOne();
    App.refreshPlayerOne();

    // the route: #tab, ?tab=, or the first tab (Info, the default landing)
    const params = new URLSearchParams(location.search);
    const wanted = (location.hash || '').replace('#', '') || params.get('tab') || App.tabs[0].id;
    App.go(App.tabs.some((t) => t.id === wanted) ? wanted : App.tabs[0].id, { silent: true, force: true });

    window.addEventListener('hashchange', () => {
      const id = (location.hash || '').replace('#', '');
      if (id && App.current && App.current.id !== id) App.go(id, { silent: true });
    });
  },
};

App._lvT = {};

// The API and the helpers on the window: the tabs are modules, but a couple of them
// are also called from the console while testing.
window.App = App;

export default App;

// The page starts here: the tabs are already registered (see ./tabs/index.js).
App.start().catch((e) => {
  console.error(e);
  const content = document.getElementById('content');
  if (content) {
    content.innerHTML = '<div class="panel"><div class="panel-b">errore: ' + (e && e.message ? e.message : e) + '</div></div>';
  }
});
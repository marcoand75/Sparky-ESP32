// Sparky-ESP32 — shared site module
// Handles: header nav (built once, active by current page), i18n (IT/EN),
// animated counters from stats.js, theme toggle and scroll reveals.
// Included on every page as <script type="module" src="assets/site.js"></script>
import { DICT } from './i18n.js';

// ---- current page --------------------------------------------------------
const PATH = location.pathname.split('/').pop() || 'index.html';
const PAGE = {
  'index.html': 'home',
  'device.html': 'device',
  'webpage.html': 'webpage',
  'api.html': 'api',
  'tech.html': 'tech',
  'emulator.html': 'emu',
  'docs.html': 'docs',
}[PATH] || 'home';

// ---- nav definition (label, href, i18n key) ------------------------------
const NAV = [
  { key: 'nav.home', href: 'index.html' },
  { key: 'nav.device', href: 'device.html' },
  { key: 'nav.webpage', href: 'webpage.html' },
  { key: 'nav.emulator', href: 'emulator.html' },
  { key: 'nav.tech', href: 'tech.html' },
  { key: 'nav.api', href: 'api.html' },
  { key: 'nav.docs', href: 'docs.html' },
  { key: 'nav.repo', href: 'https://github.com/marcoand75/Sparky-ESP32', external: true },
];

let LANG = localStorage.getItem('lang') || (navigator.language || 'it').slice(0, 2);
if (!DICT[LANG]) LANG = 'it';

let THEME = localStorage.getItem('theme') || 'dark';

// ---- i18n ----------------------------------------------------------------
function t(key) {
  const v = DICT[LANG][key];
  return v != null ? v : key;
}
function applyLang() {
  document.documentElement.lang = LANG;
  document.documentElement.dataset.lang = LANG;
  // data-i18n nodes
  document.querySelectorAll('[data-i18n]').forEach((el) => {
    const v = t(el.dataset.i18n);
    if (v != null) el.innerHTML = v;
  });
  // inline bilingual spans: html[lang] CSS hides the non-current language
  const btn = document.getElementById('langBtn');
  if (btn) btn.textContent = LANG === 'it' ? 'EN' : 'IT';
  // footer copy uses the same key with inline spans (handled by CSS)
}
function toggleLang() {
  LANG = LANG === 'it' ? 'en' : 'it';
  localStorage.setItem('lang', LANG);
  applyLang();
}

// ---- theme ---------------------------------------------------------------
function applyTheme() {
  document.documentElement.dataset.theme = THEME;
  const btn = document.getElementById('themeBtn');
  if (btn) btn.textContent = THEME === 'dark' ? '☀️' : '🌙';
}
function toggleTheme() {
  THEME = THEME === 'dark' ? 'light' : 'dark';
  localStorage.setItem('theme', THEME);
  applyTheme();
}

// ---- header nav (built once) --------------------------------------------
function buildNav() {
  const header = document.getElementById('site-header');
  if (!header) return;
  const active = PAGE;
  const links = NAV.map((n) => {
    const isActive = (() => {
      if (n.external) return false;
      if (n.href === 'index.html') return active === 'home';
      return PAGE === n.href.replace('.html', '');
    })();
    return `
      <a href="${n.href}" ${n.external ? 'target="_blank" rel="noopener"' : ''}
         data-i18n="${n.key}"
         class="${isActive ? 'active' : ''}">${t(n.key)}</a>`;
  }).join('');
  header.innerHTML = `
    <div class="nav wrap">
      <span class="brand"><span class="dot"></span>Sparky<span class="accent">-ESP32</span></span>
      ${links}
      <button id="themeBtn" class="lang-btn" aria-label="${t('theme.label')}">${THEME === 'dark' ? '☀️' : '🌙'}</button>
      <button id="langBtn" class="lang-btn" aria-label="${t('lang.label')}">${LANG === 'it' ? 'EN' : 'IT'}</button>
    </div>
  `;
  const lb = header.querySelector('#langBtn');
  const tb = header.querySelector('#themeBtn');
  if (lb) lb.addEventListener('click', toggleLang);
  if (tb) tb.addEventListener('click', toggleTheme);
  applyLang();
}

// ---- animated counters ----------------------------------------------------
function initCounters() {
  if (!window.SITE_STATS) return;
  const els = document.querySelectorAll('[data-key]');
  els.forEach((el) => {
    const v = window.SITE_STATS[el.dataset.key];
    if (v == null) return;
    el.dataset.count = String(v);
  });
  const animate = (el) => {
    const target = +el.dataset.count;
    const div = +(el.dataset.div || 1);
    const suf = el.dataset.suffix || '';
    const t0 = performance.now();
    const dur = 1100;
    const step = (t) => {
      const p = Math.min(1, (t - t0) / dur);
      const cur = Math.round(target * (1 - Math.pow(1 - p, 3)));
      el.textContent = (div > 1 ? (cur / div).toFixed(1) : cur) + suf;
      if (p < 1) requestAnimationFrame(step);
    };
    requestAnimationFrame(step);
  };
  const io = new IntersectionObserver((es) => {
    es.forEach((e) => {
      if (e.isIntersecting) { animate(e.target); io.unobserve(e.target); }
    });
  }, { threshold: 0.4 });
  els.forEach((el) => io.observe(el));
}

// ---- scroll reveal --------------------------------------------------------
function initReveals() {
  const io = new IntersectionObserver((es) => {
    es.forEach((e) => {
      if (e.isIntersecting) {
        e.target.classList.add('visible');
        io.unobserve(e.target);
      }
    });
  }, { threshold: 0.18 });
  document.querySelectorAll('.reveal').forEach((el) => io.observe(el));
}

// ---- boot -----------------------------------------------------------------
document.addEventListener('DOMContentLoaded', () => {
  applyTheme();
  buildNav();
  initCounters();
  initReveals();
});

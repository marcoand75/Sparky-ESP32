// Sparky-ESP32 — shared site module
// Builds the common navigation, manages IT/EN and the colour theme, animates
// repository counters, reveals content on scroll, and starts hero faces.

import { DICT } from './i18n.js';
import { HeroFace } from './hero-face.js';

document.documentElement.classList.add('js');

const PAGE_BY_FILE = {
  'index.html': 'home',
  'device.html': 'device',
  'webpage.html': 'webpage',
  'api.html': 'api',
  'tech.html': 'tech',
  'emulator.html': 'emulator',
  'docs.html': 'docs',
};

const fileName = location.pathname.split('/').pop() || 'index.html';
const PAGE_NAME = PAGE_BY_FILE[fileName] || document.body?.dataset.page || 'home';

const NAV_ITEMS = [
  { id: 'home', key: 'nav.home', href: 'index.html' },
  { id: 'device', key: 'nav.device', href: 'device.html' },
  { id: 'webpage', key: 'nav.webpage', href: 'webpage.html' },
  { id: 'emulator', key: 'nav.emulator', href: 'emulator.html' },
  { id: 'tech', key: 'nav.tech', href: 'tech.html' },
  { id: 'api', key: 'nav.api', href: 'api.html' },
  { id: 'docs', key: 'nav.docs', href: 'docs.html' },
  { id: 'repo', key: 'nav.repo', href: 'https://github.com/marcoand75/Sparky-ESP32', external: true },
];

const storedLanguage = localStorage.getItem('sparky_lang');
const browserLanguage = navigator.language?.toLowerCase().startsWith('it') ? 'it' : 'en';
let LANG = DICT[storedLanguage] ? storedLanguage : browserLanguage;
let THEME = localStorage.getItem('sparky_theme') === 'light' ? 'light' : 'dark';

function t(key, lang = LANG) {
  return DICT[lang]?.[key] ?? DICT.it?.[key] ?? key;
}

function translationFor(element, lang) {
  const primary = element.dataset.i18n;
  const alternate = element.dataset.i18nEn;
  if (lang === 'en' && alternate) return DICT.en?.[alternate] ?? primary;
  if (lang === 'it' && element.dataset.i18nIt) {
    return DICT.it?.[element.dataset.i18nIt] ?? primary;
  }
  return DICT[lang]?.[primary] ?? primary;
}

function applyLang() {
  document.documentElement.lang = LANG;

  document.querySelectorAll('[data-i18n]').forEach((element) => {
    const value = translationFor(element, LANG);
    if (value !== element.dataset.i18n) element.innerHTML = value;
  });

  document.querySelectorAll('[data-i18n-title]').forEach((element) => {
    element.title = t(element.dataset.i18nTitle, LANG);
  });

  document.querySelectorAll('[data-i18n-description]').forEach((element) => {
    element.content = t(element.dataset.i18nDescription, LANG);
  });

  document.querySelectorAll('[data-i18n-attr]').forEach((element) => {
    element.dataset.i18nAttr.split(';').forEach((entry) => {
      const [attribute, key] = entry.split(':').map((part) => part.trim());
      if (attribute && key) element.setAttribute(attribute, t(key, LANG));
    });
  });

  document.querySelectorAll('[data-lang-code]').forEach((element) => {
    const isCurrent = element.dataset.langCode === LANG;
    element.classList.toggle('is-current', isCurrent);
    element.setAttribute('aria-current', isCurrent ? 'true' : 'false');
  });

  const langButton = document.getElementById('langBtn');
  if (langButton) {
    const target = LANG === 'it' ? 'en' : 'it';
    langButton.setAttribute('aria-label', t(target === 'en' ? 'lang.switchToEn' : 'lang.switchToIt', LANG));
    langButton.setAttribute('title', t(target === 'en' ? 'lang.switchToEn' : 'lang.switchToIt', LANG));
  }

  const menuButton = document.getElementById('menuToggle');
  if (menuButton) {
    const open = menuButton.getAttribute('aria-expanded') === 'true';
    menuButton.setAttribute('aria-label', t(open ? 'nav.closeMenu' : 'nav.openMenu', LANG));
    menuButton.setAttribute('title', t(open ? 'nav.closeMenu' : 'nav.openMenu', LANG));
  }

  document.dispatchEvent(new CustomEvent('sparky:languagechange', { detail: { language: LANG } }));
}

function toggleLang() {
  LANG = LANG === 'it' ? 'en' : 'it';
  localStorage.setItem('sparky_lang', LANG);
  applyLang();
}

function applyTheme() {
  document.documentElement.dataset.theme = THEME;

  const button = document.getElementById('themeBtn');
  if (button) {
    const isDark = THEME === 'dark';
    button.dataset.theme = THEME;
    button.querySelector('.theme-text').textContent = t(isDark ? 'theme.dark' : 'theme.light', LANG);
    button.setAttribute('aria-label', t(isDark ? 'theme.switchToLight' : 'theme.switchToDark', LANG));
    button.setAttribute('title', t(isDark ? 'theme.switchToLight' : 'theme.switchToDark', LANG));
  }

  document.dispatchEvent(new CustomEvent('sparky:themechange', { detail: { theme: THEME } }));
}

function toggleTheme() {
  THEME = THEME === 'dark' ? 'light' : 'dark';
  localStorage.setItem('sparky_theme', THEME);
  applyTheme();
}

function menuIcon(open) {
  return open
    ? '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M6 6l12 12M18 6L6 18"/></svg>'
    : '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 7h16M4 12h16M4 17h16"/></svg>';
}

function buildNav() {
  const header = document.getElementById('site-header');
  if (!header) return;

  const links = NAV_ITEMS.map((item) => {
    const isActive = !item.external && item.id === PAGE_NAME;
    const external = item.external ? ' target="_blank" rel="noopener noreferrer"' : '';
    const current = isActive ? ' aria-current="page"' : '';
    return `<a href="${item.href}"${external}${current} data-i18n="${item.key}" class="nav-link${isActive ? ' active' : ''}">${t(item.key)}</a>`;
  }).join('');

  header.innerHTML = `
    <a class="skip-link" href="#main-content" data-i18n="nav.skip">Skip to content</a>
    <nav class="nav wrap" aria-label="Primary navigation" data-i18n-attr="aria-label:nav.label">
      <a href="index.html" class="brand" aria-label="Sparky-ESP32 home">
        <span class="brand-mark" aria-hidden="true"><span class="dot"></span></span>
        <span class="brand-name">Sparky<span class="accent">-ESP32</span></span>
      </a>
      <button id="menuToggle" class="menu-toggle" type="button" aria-controls="navLinks" aria-expanded="false" aria-label="Open navigation menu" title="Open navigation menu">
        ${menuIcon(false)}
      </button>
      <div id="navLinks" class="nav-links">
        ${links}
      </div>
      <div class="nav-actions">
        <button id="langBtn" class="ctrl-btn lang-btn" type="button" aria-label="Change language" title="Change language">
          <span data-lang-code="it">IT</span><span class="lang-divider">/</span><span data-lang-code="en">EN</span>
        </button>
        <button id="themeBtn" class="ctrl-btn theme-btn" type="button" aria-label="Toggle theme" title="Toggle theme">
          <span class="theme-icon" aria-hidden="true"></span><span class="theme-text">Dark</span>
        </button>
      </div>
    </nav>`;

  const menuButton = document.getElementById('menuToggle');
  const menu = document.getElementById('navLinks');

  const setMenu = (open) => {
    menu.classList.toggle('open', open);
    menuButton.setAttribute('aria-expanded', String(open));
    menuButton.setAttribute('aria-label', t(open ? 'nav.closeMenu' : 'nav.openMenu', LANG));
    menuButton.setAttribute('title', t(open ? 'nav.closeMenu' : 'nav.openMenu', LANG));
    menuButton.innerHTML = menuIcon(open);
  };

  menuButton.addEventListener('click', () => {
    setMenu(menuButton.getAttribute('aria-expanded') !== 'true');
  });

  menu.querySelectorAll('a').forEach((link) => link.addEventListener('click', () => setMenu(false)));

  const desktopQuery = window.matchMedia('(min-width: 981px)');
  desktopQuery.addEventListener('change', (event) => {
    if (event.matches) setMenu(false);
  });

  document.getElementById('langBtn')?.addEventListener('click', toggleLang);
  document.getElementById('themeBtn')?.addEventListener('click', toggleTheme);
}

function initCounters() {
  if (!window.SITE_STATS) return;
  const targets = document.querySelectorAll('[data-key]');

  targets.forEach((element) => {
    const value = window.SITE_STATS[element.dataset.key];
    if (value == null) return;
    element.dataset.count = String(value);
  });

  const animate = (element) => {
    const target = Number(element.dataset.count);
    const divisor = Number(element.dataset.div || 1);
    const suffix = element.dataset.suffix || '';
    const start = performance.now();
    const duration = 1100;

    const tick = (now) => {
      const progress = Math.min(1, (now - start) / duration);
      const eased = 1 - Math.pow(1 - progress, 3);
      const value = Math.round(target * eased);
      element.textContent = (divisor > 1 ? (value / divisor).toFixed(1) : value) + suffix;
      if (progress < 1) requestAnimationFrame(tick);
    };

    requestAnimationFrame(tick);
  };

  const observer = new IntersectionObserver((entries) => {
    entries.forEach((entry) => {
      if (!entry.isIntersecting) return;
      animate(entry.target);
      observer.unobserve(entry.target);
    });
  }, { threshold: 0.3 });

  targets.forEach((element) => observer.observe(element));
}

function initReveals() {
  const elements = document.querySelectorAll('.reveal, .reveal-stagger');
  if (!elements.length) return;

  const observer = new IntersectionObserver((entries, instance) => {
    entries.forEach((entry) => {
      if (!entry.isIntersecting) return;
      entry.target.classList.add('visible');
      instance.unobserve(entry.target);
    });
  }, { threshold: 0.12, rootMargin: '0px 0px -40px 0px' });

  elements.forEach((element) => observer.observe(element));
}

function initHeroFaces() {
  document.querySelectorAll('[data-hero-face]').forEach((canvas) => {
    const scale = Number(canvas.dataset.scale || 0.9);
    const face = new HeroFace(canvas, { scale });
    face.start();
  });
}

// Image lightbox: every screenshot of the site opens enlarged, with the caption
// of the figure, the keyboard navigation between the images and the current
// language kept in sync (the caption is cloned inside the dialog, so the
// IT/EN spans follow the same rules as the rest of the page).
function initLightbox() {
  const images = [...document.querySelectorAll('main img')].filter(
    (image) => !image.closest('a') && image.dataset.zoom !== 'off'
  );
  if (!images.length) return;

  const icons = {
    close: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M6 6l12 12M18 6L6 18"/></svg>',
    prev: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M15 5l-7 7 7 7"/></svg>',
    next: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M9 5l7 7-7 7"/></svg>',
    zoom: '<svg viewBox="0 0 24 24" aria-hidden="true"><circle cx="10.5" cy="10.5" r="6"/><path d="M15 15l4.5 4.5"/></svg>',
  };

  let overlay = null;
  let current = 0;
  let opener = null;

  const describe = (image) => `${image.alt || t('zoom.dialog')} — ${t('zoom.open')}`;

  function syncLabels() {
    images.forEach((image) => image.setAttribute('aria-label', describe(image)));
    if (!overlay) return;
    overlay.setAttribute('aria-label', t('zoom.dialog'));
    const buttons = [
      ['.lightbox-close', 'zoom.close'],
      ['.lightbox-prev', 'zoom.prev'],
      ['.lightbox-next', 'zoom.next'],
    ];
    buttons.forEach(([selector, key]) => {
      const button = overlay.querySelector(selector);
      if (!button) return;
      button.setAttribute('aria-label', t(key));
      button.setAttribute('title', t(key));
    });
  }

  function fit() {
    const target = overlay?.querySelector('.lightbox-image');
    if (!target || !target.naturalWidth) return;
    const boxWidth = Math.min(window.innerWidth * 0.9, 1400);
    const boxHeight = window.innerHeight * 0.78;
    const scale = Math.min(boxWidth / target.naturalWidth, boxHeight / target.naturalHeight, 2.6);
    target.style.width = `${Math.round(target.naturalWidth * scale)}px`;
    target.style.height = `${Math.round(target.naturalHeight * scale)}px`;
    // The device screenshots are 368x448: enlarged they stay sharp with
    // nearest-neighbour, the web screenshots are downscaled and stay smooth.
    target.classList.toggle('is-upscaled', scale > 1.02);
    // Bigger than the viewport? The image can be opened at 100% with a click.
    const canActual = target.naturalWidth > Math.round(target.naturalWidth * scale) + 1;
    target.dataset.canActual = canActual ? '1' : '0';
    const hint = overlay.querySelector('.lightbox-hint');
    hint.hidden = !canActual;
    if (canActual) hint.textContent = t('zoom.actual');
  }

  function toggleActual() {
    const target = overlay.querySelector('.lightbox-image');
    if (target.dataset.canActual !== '1') return;
    const panel = overlay.querySelector('.lightbox-panel');
    const actual = panel.classList.toggle('is-actual');
    if (actual) {
      target.style.width = `${target.naturalWidth}px`;
      target.style.height = `${target.naturalHeight}px`;
    } else {
      panel.classList.remove('is-actual');
      fit();
    }
  }

  function show(index) {
    current = (index + images.length) % images.length;
    const source = images[current];
    const target = overlay.querySelector('.lightbox-image');
    target.src = source.currentSrc || source.src;
    target.alt = source.alt || '';
    fit();
    if (!target.complete) target.addEventListener('load', fit, { once: true });

    const caption = overlay.querySelector('.lightbox-caption');
    const sourceCaption = source.closest('figure')?.querySelector('figcaption');
    caption.replaceChildren();
    if (sourceCaption) [...sourceCaption.childNodes].forEach((node) => caption.appendChild(node.cloneNode(true)));
    else if (source.alt) caption.textContent = source.alt;

    overlay.querySelector('.lightbox-panel').classList.remove('is-actual');
    overlay.querySelector('.lightbox-counter').textContent = `${current + 1} / ${images.length}`;
    const single = images.length < 2;
    overlay.querySelector('.lightbox-prev').hidden = single;
    overlay.querySelector('.lightbox-next').hidden = single;
  }

  function step(delta) {
    show(current + delta);
  }

  function open(index, trigger) {
    if (!overlay) buildOverlay();
    opener = trigger;
    overlay.hidden = false;
    document.body.classList.add('lightbox-open');
    const scrollbar = window.innerWidth - document.documentElement.clientWidth;
    if (scrollbar > 0) document.body.style.paddingRight = `${scrollbar}px`;
    syncLabels();
    show(index);
    overlay.querySelector('.lightbox-close').focus({ preventScroll: true });
  }

  function close() {
    if (!overlay || overlay.hidden) return;
    overlay.hidden = true;
    document.body.classList.remove('lightbox-open');
    document.body.style.paddingRight = '';
    opener?.focus({ preventScroll: true });
    opener = null;
  }

  function trapFocus(event) {
    const buttons = [...overlay.querySelectorAll('button:not([hidden])')];
    if (!buttons.length) return;
    const first = buttons[0];
    const last = buttons[buttons.length - 1];
    if (event.shiftKey && document.activeElement === first) {
      event.preventDefault();
      last.focus();
    } else if (!event.shiftKey && document.activeElement === last) {
      event.preventDefault();
      first.focus();
    }
  }

  function buildOverlay() {
    overlay = document.createElement('div');
    overlay.className = 'lightbox';
    overlay.hidden = true;
    overlay.setAttribute('role', 'dialog');
    overlay.setAttribute('aria-modal', 'true');
    overlay.innerHTML = `
      <div class="lightbox-backdrop" data-lb="close"></div>
      <figure class="lightbox-panel">
        <img class="lightbox-image" alt="">
        <figcaption class="lightbox-caption"></figcaption>
      </figure>
      <button class="lightbox-btn lightbox-close" type="button" data-lb="close">${icons.close}</button>
      <button class="lightbox-btn lightbox-prev" type="button" data-lb="prev">${icons.prev}</button>
      <button class="lightbox-btn lightbox-next" type="button" data-lb="next">${icons.next}</button>
      <p class="lightbox-counter" aria-live="polite"></p>
      <p class="lightbox-hint" hidden></p>`;
    document.body.appendChild(overlay);

    overlay.addEventListener('click', (event) => {
      const action = event.target.closest('[data-lb]')?.dataset.lb;
      if (action === 'close') close();
      else if (action === 'prev') step(-1);
      else if (action === 'next') step(1);
      else if (event.target.classList.contains('lightbox-image')) toggleActual();
    });

    document.addEventListener('keydown', (event) => {
      if (!overlay || overlay.hidden) return;
      if (event.key === 'Escape') {
        event.preventDefault();
        close();
      } else if (event.key === 'ArrowLeft') {
        event.preventDefault();
        step(-1);
      } else if (event.key === 'ArrowRight') {
        event.preventDefault();
        step(1);
      } else if (event.key === 'Tab') {
        trapFocus(event);
      }
    });

    window.addEventListener('resize', () => {
      if (overlay && !overlay.hidden) fit();
    });
    document.addEventListener('sparky:languagechange', syncLabels);
  }

  images.forEach((image, index) => {
    image.classList.add('is-zoomable');
    image.setAttribute('tabindex', '0');
    image.setAttribute('role', 'button');
    image.setAttribute('aria-haspopup', 'dialog');
    const holder = image.closest('figure') || image.parentElement;
    if (holder && !holder.querySelector(':scope > .zoom-badge')) {
      holder.classList.add('has-zoom');
      const badge = document.createElement('span');
      badge.className = 'zoom-badge';
      badge.setAttribute('aria-hidden', 'true');
      badge.innerHTML = icons.zoom;
      holder.appendChild(badge);
    }
    image.addEventListener('click', () => open(index, image));
    image.addEventListener('keydown', (event) => {
      if (event.key !== 'Enter' && event.key !== ' ') return;
      event.preventDefault();
      open(index, image);
    });
  });

  syncLabels();
}

function loadStats() {
  // stats.js is regenerated by tools/site_update.ps1; the cache-busting query
  // refreshes the counters even when the host or the browser caches assets.
  return new Promise((resolve) => {
    const script = document.createElement('script');
    script.src = `assets/stats.js?v=${Date.now()}`;
    script.onload = resolve;
    script.onerror = resolve;
    document.head.appendChild(script);
  });
}

async function init() {
  buildNav();
  initHeroFaces();
  await loadStats();
  initCounters();
  initReveals();
  initLightbox();
  applyLang();
  applyTheme();
}

if (document.readyState === 'loading') {
  document.addEventListener('DOMContentLoaded', init, { once: true });
} else {
  init();
}

window.SparkySite = {
  get language() { return LANG; },
  get theme() { return THEME; },
  toggleLanguage: toggleLang,
  toggleTheme: toggleTheme,
};

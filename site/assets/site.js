// Sparky-ESP32 — shared site module
// Progressive enhancement: navigation, language and theme are already in the
// HTML, this file only wires the controls, animates the repository counters
// (starting from the real values written in the HTML), reveals content on
// scroll, and starts hero faces.

import { DICT } from './i18n.js';
import { HeroFace } from './hero-face.js';

document.documentElement.classList.add('js');

const fileName = location.pathname.split('/').pop() || 'index.html';

const STORAGE_PREFIX = 'sparky_';

function readStorage(key) {
  try {
    return localStorage.getItem(STORAGE_PREFIX + key);
  } catch (error) {
    return null;
  }
}

function writeStorage(key, value) {
  try {
    localStorage.setItem(STORAGE_PREFIX + key, value);
  } catch (error) {
    /* private mode or storage disabled: the choice lasts for this page only */
  }
}

// The static HTML is Italian: the stored preference wins, otherwise the page
// keeps its declared language (no automatic browser sniffing, §5.2).
const storedLanguage = readStorage('lang');
let LANG = storedLanguage === 'en' || storedLanguage === 'it' ? storedLanguage : 'it';
// theme-init.js already resolved the theme in <head>; the page must not
// override it when the script is present.
let THEME = document.documentElement.dataset.theme === 'light' ? 'light' : 'dark';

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

function setMetaContent(selector, value) {
  document.querySelectorAll(selector).forEach((element) => {
    element.setAttribute('content', value);
  });
}

function applyLang() {
  document.documentElement.lang = LANG;

  document.querySelectorAll('[data-i18n]').forEach((element) => {
    const value = translationFor(element, LANG);
    if (value !== element.dataset.i18n) element.innerHTML = value;
  });

  document.querySelectorAll('[data-i18n-title]').forEach((element) => {
    const value = t(element.dataset.i18nTitle, LANG);
    // <title> carries its text as content: the title attribute would not
    // change the document title.
    if (element.tagName === 'TITLE') element.textContent = value;
    else element.title = value;
  });

  const description = document.querySelector('meta[name="description"][data-i18n-description]');
  if (description) {
    description.content = t(description.dataset.i18nDescription, LANG);
    // The social cards follow the visible language.
    setMetaContent('meta[property="og:title"], meta[name="twitter:title"]', document.title);
    setMetaContent(
      'meta[property="og:description"], meta[name="twitter:description"]',
      description.content
    );
  }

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
  writeStorage('lang', LANG);
  applyLang();
}

function applyTheme() {
  document.documentElement.dataset.theme = THEME;

  const button = document.getElementById('themeBtn');
  if (button) {
    const isDark = THEME === 'dark';
    button.dataset.theme = THEME;
    button.querySelector('.theme-text').textContent = t(isDark ? 'theme.dark' : 'theme.light', LANG);
    button.setAttribute('aria-pressed', String(isDark));
    button.setAttribute('aria-label', t(isDark ? 'theme.switchToLight' : 'theme.switchToDark', LANG));
    button.setAttribute('title', t(isDark ? 'theme.switchToLight' : 'theme.switchToDark', LANG));
  }

  document.dispatchEvent(new CustomEvent('sparky:themechange', { detail: { theme: THEME } }));
}

function toggleTheme() {
  THEME = THEME === 'dark' ? 'light' : 'dark';
  writeStorage('theme', THEME);
  applyTheme();
}

function menuIcon(open) {
  const svg = open
    ? '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M6 6l12 12M18 6L6 18"/></svg>'
    : '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 7h16M4 12h16M4 17h16"/></svg>';
  return svg + '<span class="menu-label">Menu</span>';
}

// The navigation is already in the HTML (§3.2): here we only add the mobile
// menu behaviour and the control wiring.
function initNav() {
  const menuButton = document.getElementById('menuToggle');
  const menu = document.getElementById('navLinks');
  const langButton = document.getElementById('langBtn');
  const themeButton = document.getElementById('themeBtn');

  if (menuButton && menu) {
    menuButton.hidden = false;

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

    const desktopQuery = window.matchMedia('(min-width: 1061px)');
    desktopQuery.addEventListener('change', (event) => {
      if (event.matches) setMenu(false);
    });
  }

  if (langButton) {
    langButton.hidden = false;
    langButton.addEventListener('click', toggleLang);
  }

  if (themeButton) {
    themeButton.hidden = false;
    themeButton.addEventListener('click', toggleTheme);
  }
}

// The real value lives in the HTML (data-count): the animation only replays
// it, it never invents it (§12.4).
function initCounters() {
  const targets = document.querySelectorAll('[data-stat]');

  const animate = (element) => {
    const target = Number(element.dataset.count);
    if (!Number.isFinite(target)) return;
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

  if (!targets.length || !('IntersectionObserver' in window)) return;

  const observer = new IntersectionObserver((entries) => {
    entries.forEach((entry) => {
      if (!entry.isIntersecting) return;
      animate(entry.target);
      observer.unobserve(entry.target);
    });
  }, { threshold: 0.3 });

  targets.forEach((element) => observer.observe(element));
}

// Only what is below the fold is hidden, and only when the observer exists.
function initReveals() {
  const elements = document.querySelectorAll('.reveal, .reveal-stagger');
  if (!elements.length) return;

  const still = matchMedia('(prefers-reduced-motion: reduce)').matches;
  if (still || !('IntersectionObserver' in window)) return;

  const observer = new IntersectionObserver((entries, instance) => {
    entries.forEach((entry) => {
      if (!entry.isIntersecting) return;
      entry.target.classList.remove('pending');
      entry.target.classList.add('visible');
      instance.unobserve(entry.target);
    });
  }, { threshold: 0.12, rootMargin: '0px 0px -40px 0px' });

  elements.forEach((element) => {
    if (element.getBoundingClientRect().top > innerHeight) {
      element.classList.add('pending');
      observer.observe(element);
    } else {
      element.classList.add('visible');
    }
  });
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

const GITHUB_REPO = 'marcoand75/Sparky-ESP32';
const RELEASE_CACHE_KEY = 'sparky_gh_release';

function formatMb(bytes) {
  if (!bytes) return '';
  return (bytes / (1024 * 1024)).toFixed(2) + ' MB';
}

function initScrollFX() {
  const bar = document.createElement('div');
  bar.className = 'scroll-progress';
  bar.setAttribute('aria-hidden', 'true');
  const barFill = document.createElement('span');
  bar.appendChild(barFill);
  document.body.prepend(bar);

  const btn = document.createElement('button');
  btn.id = 'backToTop';
  btn.className = 'back-to-top';
  btn.type = 'button';
  btn.setAttribute('aria-label', LANG === 'en' ? 'Back to top' : 'Torna in cima');
  btn.textContent = '↑';
  btn.addEventListener('click', () => window.scrollTo({ top: 0, behavior: 'smooth' }));
  document.body.appendChild(btn);

  const onScroll = () => {
    const doc = document.documentElement;
    const max = doc.scrollHeight - window.innerHeight;
    const pct = max > 0 ? Math.min(100, Math.max(0, (window.scrollY / max) * 100)) : 0;
    barFill.style.width = pct.toFixed(1) + '%';
    btn.classList.toggle('show', window.scrollY > 360);
  };
  window.addEventListener('scroll', onScroll, { passive: true });
  onScroll();

  document.addEventListener('sparky:languagechange', () => {
    btn.setAttribute('aria-label', LANG === 'en' ? 'Back to top' : 'Torna in cima');
  });
}

let LATEST_RELEASE = null;

function renderGitHubRelease(rel) {
  if (!rel || !rel.tag_name) return;
  const ver = String(rel.tag_name).replace(/^v/i, '');
  const rawDate = rel.published_at || rel.created_at;
  const dateLabel = rawDate
    ? new Date(rawDate).toLocaleDateString(LANG === 'en' ? 'en-US' : 'it-IT', { year: 'numeric', month: 'short', day: 'numeric' })
    : '';
  const assets = Array.isArray(rel.assets) ? rel.assets : [];
  const kitAsset = assets.find((a) => /firmware-kit.*\.zip$/i.test(a.name)) || assets.find((a) => /\.zip$/i.test(a.name));
  const mergedAsset = assets.find((a) => /merged.*\.bin$/i.test(a.name));
  const emuAsset = assets.find((a) => /emulator.*\.zip$/i.test(a.name));
  const sumsAsset = assets.find((a) => /SHA256SUMS/i.test(a.name));

  document.querySelectorAll('[data-gh-release="kicker"]').forEach((el) => {
    el.textContent = LANG === 'en'
      ? `Release ${rel.tag_name} · ESP32-S3 Firmware & Windows Emulator`
      : `Release ${rel.tag_name} · Firmware ESP32-S3 & Emulatore Windows`;
  });
  document.querySelectorAll('[data-gh-release="badge"]').forEach((el) => {
    el.textContent = dateLabel ? `Release ${rel.tag_name} · ${dateLabel}` : `Release ${rel.tag_name}`;
  });
  document.querySelectorAll('[data-gh-release="kit"]').forEach((el) => {
    if (kitAsset?.browser_download_url) {
      el.setAttribute('href', kitAsset.browser_download_url);
      const sz = formatMb(kitAsset.size);
      el.textContent = LANG === 'en'
        ? `⬇ Firmware Kit (.zip${sz ? ' · ' + sz : ''})`
        : `⬇ Firmware Kit (.zip${sz ? ' · ' + sz : ''})`;
    } else if (rel.html_url) {
      el.setAttribute('href', rel.html_url);
    }
  });
  document.querySelectorAll('[data-gh-release="merged"]').forEach((el) => {
    if (mergedAsset?.browser_download_url) {
      el.setAttribute('href', mergedAsset.browser_download_url);
      const sz = formatMb(mergedAsset.size);
      el.textContent = LANG === 'en'
        ? `⬇ All-in-one Merged Flash (.bin${sz ? ' · ' + sz : ''})`
        : `⬇ Immagine Unica Merged (.bin${sz ? ' · ' + sz : ''})`;
    } else if (rel.html_url) {
      el.setAttribute('href', rel.html_url);
    }
  });
  document.querySelectorAll('[data-gh-release="emu"]').forEach((el) => {
    if (emuAsset?.browser_download_url) {
      el.setAttribute('href', emuAsset.browser_download_url);
      const sz = formatMb(emuAsset.size);
      el.textContent = LANG === 'en'
        ? `⬇ Windows Emulator (.zip${sz ? ' · ' + sz : ''})`
        : `⬇ Emulatore Windows (.zip${sz ? ' · ' + sz : ''})`;
    } else if (rel.html_url) {
      el.setAttribute('href', rel.html_url);
    }
  });
  document.querySelectorAll('[data-gh-release="sums"]').forEach((el) => {
    if (sumsAsset?.browser_download_url) el.setAttribute('href', sumsAsset.browser_download_url);
    else if (rel.html_url) el.setAttribute('href', rel.html_url);
  });
  document.querySelectorAll('[data-gh-release="notes-box"]').forEach((box) => {
    const body = String(rel.body || '');
    const secHead = LANG === 'en' ? '## English' : '## Italiano';
    const start = body.indexOf(secHead);
    const slice = start >= 0 ? body.slice(start) : body;
    const bullets = slice.split('\n').map((l) => l.trim()).filter((l) => l.startsWith('- ')).map((l) => l.slice(2).replace(/\*\*(.*?)\*\*/g, '$1').replace(/`([^`]+)`/g, '$1').trim()).slice(0, 6);
    const titleEl = box.querySelector('[data-gh-notes-title]');
    const listEl = box.querySelector('[data-gh-notes-list]');
    const linkEl = box.querySelector('[data-gh-notes-link]');
    if (titleEl) {
      titleEl.textContent = LANG === 'en'
        ? `What's new in ${rel.tag_name}${dateLabel ? ' (' + dateLabel + ')' : ''}`
        : `Novità nella release ${rel.tag_name}${dateLabel ? ' (' + dateLabel + ')' : ''}`;
    }
    if (listEl) {
      listEl.innerHTML = '';
      bullets.forEach((b) => {
        const li = document.createElement('li');
        li.textContent = b;
        listEl.appendChild(li);
      });
    }
    if (linkEl && rel.html_url) linkEl.href = rel.html_url;
    box.hidden = bullets.length === 0 && !rel.html_url;
  });
}

async function initGitHubRelease() {
  if (!document.querySelector('[data-gh-release]')) return;
  try {
    const raw = sessionStorage.getItem(RELEASE_CACHE_KEY);
    if (raw) {
      const c = JSON.parse(raw);
      if (c && c.ts && Date.now() - c.ts < 600000 && c.data) {
        LATEST_RELEASE = c.data;
        renderGitHubRelease(LATEST_RELEASE);
        return;
      }
    }
  } catch (e) {}
  try {
    const res = await fetch(`https://api.github.com/repos/${GITHUB_REPO}/releases/latest`, {
      headers: { Accept: 'application/vnd.github+json' },
    });
    if (!res.ok) return;
    const data = await res.json();
    if (!data || !data.tag_name) return;
    LATEST_RELEASE = data;
    try { sessionStorage.setItem(RELEASE_CACHE_KEY, JSON.stringify({ ts: Date.now(), data })); } catch (e) {}
    renderGitHubRelease(LATEST_RELEASE);
  } catch (e) {}
}

document.addEventListener('sparky:languagechange', () => {
  if (LATEST_RELEASE) renderGitHubRelease(LATEST_RELEASE);
});

function init() {
  initNav();
  initScrollFX();
  initHeroFaces();
  initCounters();
  initReveals();
  initLightbox();
  initGitHubRelease();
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
  get page() { return fileName; },
  toggleLanguage: toggleLang,
  toggleTheme: toggleTheme,
};

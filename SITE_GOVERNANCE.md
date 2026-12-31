# Sparky-ESP32 — Sito web: documento di governance / Website governance

Questo documento **regola la gestione nel tempo** del sito statico di presentazione di Sparky-ESP32, ospitato in `site/`. Ogni modifica al sito deve rispettare queste regole.

This document **governs the long-term management** of the Sparky-ESP32 static presentation site hosted in `site/`. Every change to the site must follow these rules.

Il sito segue lo **standard di sito v2.1.0** (estensione v2.0.0 con backlink hub, progress bar, back-to-top e pagina Download): norma base in `docs/SITE-STANDARD.md`, dati del progetto e deroghe in `docs/SITE-PROFILE.md`, configurazione macchina in `site.config.json`, controllo automatico in `tools/check_site.py`. In caso di conflitto vale lo standard; le differenze deliberate sono registrate come deroghe nel profilo.

The site follows **site standard v2.1.0** (v2.0.0 extended with hub backlink, scroll progress, back-to-top, and Download page): base rules in `docs/SITE-STANDARD.md`, project data and derogations in `docs/SITE-PROFILE.md`, machine configuration in `site.config.json`, and the automated check in `tools/check_site.py`. The standard wins on conflict; deliberate differences are registered as derogations in the profile.

---

## 1. Obiettivo del sito / Site goal

Sito statico di presentazione: nessun build, nessun framework, nessun server-side. Contiene otto pagine indicizzabili più la pagina `404.html`.

Static presentation site: no build, no framework, no server-side rendering. It contains eight indexable pages plus `404.html`.

| Pagina / Page | File | Contenuto / Content |
|---|---|---|
| Home | `index.html` | Presentazione, statistiche animate, architettura in sintesi, link rapidi. / Overview, animated statistics, architecture summary, quick links. |
| Download | `download.html` | Pacchetti v1.2.0 precompilati, flash USB, script e checksum SHA-256. / Prebuilt v1.2.0 packages, USB flash scripts, and SHA-256 checksums. |
| Device | `device.html` | Hardware, display, 14 app del menu (incl. CSI Radar) con schermate reali, procedure di cattura. / Hardware, display, 14 menu apps (incl. CSI Radar) with real screenshots, capture procedure. |
| Webpage | `webpage.html` | Le aree e le 12 schede della console web (incl. CSI Radar e dashboard `/radar`). / The areas and 12 tabs of the web console (incl. CSI Radar and `/radar` dashboard). |
| Emulator | `emulator.html` | `robot_emu.exe` (build Windows verificata), comandi, tastiera, modalità script, limiti. / `robot_emu.exe` (verified Windows build), commands, keyboard, script mode, limits. |
| Tecnico / Technical | `tech.html` | Architettura, loop, Brain, Face engine, Notifier, app lifecycle, CSI Radar, rete, alimentazione, limiti, 9 diagrammi Mermaid. / Architecture, loop, Brain, face engine, Notifier, app lifecycle, CSI Radar, network, power, limits, 9 Mermaid diagrams. |
| API | `api.html` | 122 handler HTTP su 98 URI in 10 gruppi (+ WebSocket `:81`), convenzioni, codici di stato, esempi. / 122 HTTP handlers across 98 URIs in 10 groups (+ WebSocket `:81`), conventions, status codes, examples. |
| Documentazione / Docs | `docs.html` | Sintesi della documentazione firmware e spec CSI Radar, procedure di release e sito. / Synthesis of firmware docs & CSI Radar spec, release workflow, and site governance. |

---

## 2. Struttura dei file / File structure

```
site/
  index.html          home
  device.html         device (hardware + app)
  webpage.html        web UI tabs
  emulator.html       emulator guide
  tech.html           technical deep dive (Mermaid diagrams)
  api.html            API reference
  docs.html           update procedure + governance summary
  404.html            pagina di errore (percorsi assoluti /Sparky-ESP32/...)
  sitemap.xml         mappa dei 7 URL indicizzabili
  llms.txt            descrizione sintetica per assistenti AI (convenzione proposta)
  assets/
    style.css         design system (CSS variables, components)
    theme-init.js     tema sincrono nel <head> (nessun lampo, prefisso localStorage "sparky_")
    i18n.js           dizionario IT/EN (DICT) — dictionary IT/EN
    site.js           i18n, theme, counters, reveal, hero bootstrap, image lightbox
    hero-face.js      renderer del viso su canvas / canvas face renderer
    favicon.svg, og-cover.png
  img/
    device-face.png, device-board.webp, board-details.webp
    dev-*.png         13 screenshot device (368×448)
    web-*.png         screenshot web UI
docs/
  SITE-STANDARD.md    standard di sito applicato (v2.0.0)
  SITE-PROFILE.md     dati del progetto, gap analysis, deroghe, stato pubblicazione
  SITE-UPDATE.md      promemoria operativo per l'aggiornamento del sito
site.config.json      dati del sito (baseUrl, lingue, versione standard, deployment)
tools/
  check_site.py       controllo automatico dello standard (0 errori richiesti)
  site_update.ps1     riscrive i contatori con i valori reali nell'HTML
  device_capture.ps1  cattura le app dal dispositivo fisico via API
  emu_build.ps1       build dell'emulatore
```

Regole / Rules:

- **Non creare pagine HTML nuove senza aggiornare la navigazione**: la nav è **scritta nell'HTML di ogni pagina** (con `aria-current="page"` sul link attivo) e il dizionario (`assets/i18n.js`). Non esiste più una lista `NAV_ITEMS` in `assets/site.js`.
  **Do not add HTML pages without updating the navigation**: the nav is **written in the HTML of every page** (with `aria-current="page"` on the active link) and the dictionary (`assets/i18n.js`). There is no longer a `NAV_ITEMS` list in `assets/site.js`.
- Ogni pagina nuova richiede: title e meta description (IT + EN), canonical assoluto, Open Graph, Twitter Card, JSON-LD, un solo `<h1>`, skip-link, `img` con `alt`/`width`/`height`/`loading`/`decoding`, voce in `sitemap.xml` e in `llms.txt`.
  Every new page requires: title and meta description (IT + EN), absolute canonical, Open Graph, Twitter Card, JSON-LD, exactly one `<h1>`, skip link, `img` with `alt`/`width`/`height`/`loading`/`decoding`, and an entry in `sitemap.xml` and `llms.txt`.
- **Tutte le immagini nuove** vanno in `site/img/` con naming `dev-<app>.png` (device) o `web-<area>-<sottotab>.png` (web).
  **All new images** belong in `site/img/` using `dev-<app>.png` (device) or `web-<area>-<subtab>.png` (web).
- **I contatori non si modificano a mano**: `tools/site_update.ps1` riscrive il valore reale (`data-count`) e il testo visibile negli elementi `<b data-stat="...">` dell'HTML. Non esiste più `site/assets/stats.js`.
  **Never edit the counters by hand**: `tools/site_update.ps1` rewrites the real value (`data-count`) and the visible text in the `<b data-stat="...">` elements of the HTML. `site/assets/stats.js` no longer exists.
- **Le pagine sono statiche**: nessun build, nessun server-side. Caricabili su GitHub Pages (repo pubblico/Pro), Vercel o Netlify.
  **The pages are static**: no build, no server-side. Loadable from GitHub Pages (public repo or Pro), Vercel, or Netlify.
- Il dizionario canonico è `site/assets/i18n.js`; i duplicati legacy `site/i18n.js` e `site/style.css` sono stati eliminati.
  The canonical dictionary is `site/assets/i18n.js`; the legacy duplicates `site/i18n.js` and `site/style.css` have been removed.
- **`robots.txt` non va in questo repository**: in un sito di progetto GitHub Pages vale solo quello alla radice dell'host (repository `marcoand75.github.io` o dominio proprio). Vedi `docs/SITE-PROFILE.md`.
  **`robots.txt` does not belong in this repository**: for a GitHub Pages project site only the one at the host root applies (the `marcoand75.github.io` repository or a custom domain). See `docs/SITE-PROFILE.md`.

---

## 3. Design system / Design system

Il sito usa un design system proprio in `assets/style.css`, ispirato alla web UI del robot (`sparky-amoled/src/web/assets/app.css`).

The site uses its own design system in `assets/style.css`, inspired by the robot's web UI (`sparky-amoled/src/web/assets/app.css`).

- **Tema scuro e chiaro** tramite variabili CSS (`--bg`, `--surface`, `--line`, `--text`, `--text-dim`, `--accent`, `--focus`, `--teal`, `--amber`, `--red`). I token hanno gli stessi nomi in ogni tema e in ogni progetto conforme allo standard. La scelta viene salvata in `localStorage` (`sparky_theme`), letta da `assets/theme-init.js` **sincronamente nel `<head>`** (nessun lampo), e annunciata con l'evento `sparky:themechange`. Se non c'è una scelta salvata vale `prefers-color-scheme`.
  **Dark and light themes** through CSS variables (`--bg`, `--surface`, `--line`, `--text`, `--text-dim`, `--accent`, `--focus`, `--teal`, `--amber`, `--red`). The tokens keep the same names in every theme and in every project compliant with the standard. The choice is stored in `localStorage` (`sparky_theme`), read by `assets/theme-init.js` **synchronously in the `<head>`** (no flash), and announced with the `sparky:themechange` event. Without a stored choice, `prefers-color-scheme` applies.
- **Componente shell**: header sticky con nav rail, brand, selettore lingua, toggle tema, menu mobile.
  **Shell component**: sticky header with nav rail, brand, language selector, theme toggle, mobile menu.
- **Componenti**: `.panel`, `.card`, `.shot`, `.gallery`, `.kpis`/`.kpi`, `.pill`, `.badge`, `.method`, `pre.ex`, `pre.code`, `.note`, `.callout-grid`, `.process`, `.timeline`, `.table-wrap`, `.mermaid-wrap`, `.lightbox`.
  **Components**: as listed, with `.table-wrap` for horizontal scrolling and `.mermaid-wrap` for diagrams.
- **Lightbox immagini**: le schermate delle gallerie e le immagini hero si aprono ingrandite in una finestra modale (`.lightbox`), con didascalia bilingue, navigazione da tastiera (←/→ per le immagini, Esc per chiudere), contatore e passaggio al 100% con un clic sull'immagine. Le immagini del dispositivo (368×448) sono ingrandite con rendering pixelato per restare nitide; le schermate web (1280×900) sono adattate al viewport e possono essere aperte al 100%. L'implementazione è in `assets/site.js` (`initLightbox`), le chiavi linguistiche in `assets/i18n.js` (`zoom.*`).
  **Image lightbox**: gallery screenshots and hero images open enlarged in a modal window (`.lightbox`), with bilingual captions, keyboard navigation (←/→ between images, Esc to close), a counter, and a click-to-100% toggle. Device images (368×448) are enlarged with pixelated rendering to stay sharp; web screenshots (1280×900) fit the viewport and can be opened at 100%. Implemented in `assets/site.js` (`initLightbox`), with the language keys in `assets/i18n.js` (`zoom.*`).
- **Motion**: reveal allo scroll (`.reveal`), hover su card e immagini, rispetto di `prefers-reduced-motion`.
  **Motion**: scroll reveals, hover states, `prefers-reduced-motion` respected.
- **Tipografia**: una famiglia sans (`--font`) più monospace (`--mono`), `tabular-nums` per i numeri.
  **Typography**: one sans family plus monospace, `tabular-nums` for figures.
- **Bilinguismo**: `data-i18n="chiave"` per i controlli globali, oppure coppie `<span class="it">…</span><span class="en">…</span>` per i contenuti, mostrate in base a `html[lang]`.
  **Bilingual content**: `data-i18n="key"` for global controls, or `.it`/`.en` span pairs for content, switched by `html[lang]`.
- **Hero del viso**: il canvas usa `data-hero-face` e `data-scale`; `assets/hero-face.js` gestisce espressioni, sguardo e blink. Nessuna istanza diretta per pagina: evita doppi cicli di rendering.
  **Face hero**: the canvas uses `data-hero-face` and `data-scale`; `assets/hero-face.js` handles expressions, gaze, and blinking. No per-page instances: that would double the render loops.

---

## 4. Procedura di aggiornamento / Update procedure

Le statistiche si rigenerano con un comando, poi il sito si controlla:

Statistics are regenerated with one command, then the site is checked:

```
pwsh tools/site_update.ps1
py tools/check_site.py
```

`tools/site_update.ps1` calcola commit, file e righe di codice e li **scrive nell'HTML** (elementi `<b data-stat="...">`: attributo `data-count` e testo visibile). Lo standard vuole il valore reale già nel markup: lo script serve solo a ricalcolarlo. Non esiste più `site/assets/stats.js`.

`tools/site_update.ps1` computes commits, files, and lines of code and **writes them into the HTML** (`<b data-stat="...">` elements: the `data-count` attribute and the visible text). The standard requires the real value in the markup: the script only recalculates it. `site/assets/stats.js` no longer exists.

`py tools/check_site.py` deve terminare con **0 errori e 0 avvisi** (title e description univoche, canonical assoluti, OG/Twitter presenti, un solo `<h1>`, immagini con dimensioni, riferimenti interni esistenti, sitemap coerente, nessun segnaposto `{{…}}`).

`py tools/check_site.py` must finish with **0 errors and 0 warnings** (unique titles and descriptions, absolute canonicals, OG/Twitter present, exactly one `<h1>`, images with dimensions, existing internal references, coherent sitemap, no `{{…}}` placeholders).

Dopo aver modificato `assets/style.css`, `assets/site.js` o `assets/i18n.js`, ricarica la pagina con **Ctrl+Shift+R**: i browser e gli host statici possono servire gli asset dalla cache.

After editing `assets/style.css`, `assets/site.js`, or `assets/i18n.js`, reload with **Ctrl+Shift+R**: browsers and static hosts may serve cached assets.

---

## 5. Aggiungere uno screenshot / Adding a screenshot

### 5.1 Device (app sul display 368×448)

**Dal dispositivo fisico (consigliato — schermate vere):**

1. Apri l'app: `POST http://<ip-robot>/api/app/<id>?action=open`.
2. Attendi ~1 s.
3. Scarica il frame: `GET http://<ip-robot>/api/screen.bmp` (RGB565, 368×448).
4. Converti in PNG 368×448 e salva in `site/img/dev-<app>.png`.
5. Chiudi l'app (`?action=close`) e torna al launcher.

Script che cattura tutte le app: `pwsh tools/device_capture.ps1`.

**Dall'emulatore (anteprima viso/atti):**

```
robot_emu.exe --script "1:shot=site/img/dev-launcher.png; 2:tap=184,224; 3:shot=site/img/dev-music.png; 5:quit"
```

Comandi script: `expr`, `act`, `say`, `tap`, `hold`, `stroke`, `noise`, `voice`, `wake`, `hour`, `battery`, `charging`, `auto`, `states`, `info`, `shot`, `quit`.

### 5.2 Web (tab/sottotab)

Apri la web UI nel browser, visita ogni tab/sottotab, salva lo screenshot in `site/img/web-<area>-<sottotab>.png`.

Open the web UI in the browser, visit every tab/sub-tab, save the screenshot in `site/img/web-<area>-<subtab>.png`.

---

## 6. Mascheramento dati sensibili (OBBLIGATORIO) / Sensitive-data masking (REQUIRED)

Non pubblicare mai IP, SSID o MAC reali nel sito. Sostituire deterministicamente:

Never publish real IP, SSID, or MAC values on the site. Replace them deterministically:

| Reale / Real | Mascherato / Masked |
|---|---|
| Indirizzo IP locale / Local IP address | `192.168.x.x` |
| SSID della rete domestica / Home-network SSID | `MyNetwork` |
| MAC del dispositivo / Device MAC | `AA:BB:CC:DD:EE:FF` |

- Lo schermo **Info** del dispositivo mostra IP e SSID reali: oscurare l'area dei valori a destra delle righe `Wi-Fi` e `IP` prima di salvare.
  The device **Info** screen shows the real IP and SSID: mask the value area to the right of the `Wi-Fi` and `IP` rows before saving.
- **Non inserire mai l'IP del robot come link nel sito.**
  **Never insert the robot's IP as a link on the site.**
- Verificare che nessuna immagine pubblicata contenga dati sensibili.
  Verify that no published image contains sensitive data.

---

## 7. Aggiungere un nuovo tab / sottotab / pagina / Adding a tab, sub-tab, or page

1. Salva lo screenshot in `site/img/` (`dev-*.png` o `web-*.png`).
2. Aggiungi `<figure class="shot">…</figure>` nella galleria dell'area giusta (`device.html`, `webpage.html`).
3. Se è una nuova **area**, aggiungi `<section>` con `<h2>` e `.gallery`.
4. Se è una nuova **pagina**, crea il file HTML, aggiungila a `NAV_ITEMS` in `assets/site.js` e le chiavi in `assets/i18n.js`.
5. Testi bilingui: `<span class="it">…</span><span class="en">…</span>` oppure `data-i18n`.
6. Griglie reattive: `.g2`/`.g3`/`.g4`/`.g5` (una colonna sotto 900/600 px).
7. Se la pagina contiene Mermaid: usare solo sintassi supportata (niente `\n` nelle etichette, `<br/>` per le interruzioni, `|etichetta|` nelle flowchart, `:` solo negli state diagram) e verificare il rendering SVG.

---

## 8. Aggiornare l'API / Updating the API

`api.html` riporta gli handler registrati nel firmware (`sparky-amoled/src/web/WebService.cpp` e `src/apps/csi_radar/csi_webserver.cpp`, 122 handler HTTP su 98 URI + WebSocket `:81`) con metodo, percorso e descrizione bilingue. `docs/5-API-HTTP.md` e `sparky-amoled/src/web/assets/tabs/api.js` restano riferimenti secondari: in caso di divergenza, il router del firmware è la fonte canonica.

`api.html` lists the handlers registered by the firmware (`sparky-amoled/src/web/WebService.cpp` and `src/apps/csi_radar/csi_webserver.cpp`, 122 HTTP handlers across 98 URIs + WebSocket `:81`) with method, path, and bilingual description. `docs/5-API-HTTP.md` and `sparky-amoled/src/web/assets/tabs/api.js` are secondary references: when they diverge, the firmware router is the canonical source.

---

## 9. Pubblicazione / Publishing

- **GitHub Pages**: richiede un repository pubblico o un piano Pro. Il repository è **pubblico** dal 2026-12-01, quindi GitHub Pages funziona anche sul piano Free e il sito è online su `https://marcoand75.github.io/Sparky-ESP32/`. Ogni modifica al sito viene pubblicata con un push esplicito autorizzato dall'utente.
  **GitHub Pages**: it requires a public repository or a Pro plan. The repository has been **public** since 2026-12-01, so GitHub Pages also works on the Free plan and the site is online at `https://marcoand75.github.io/Sparky-ESP32/`. Every site change is published with an explicit push authorised by the user.
- **CI**: `.github/workflows/pages.yml` esegue `tools/check_site.py` a ogni push su `main` e a ogni pull request (job `check`, obbligatorio). Il job `deploy` è subordinato al repository variable `SITE_PUBLISH = "true"`: la pubblicazione è autorizzata dal 2026-12-01, quindi il deploy gira a ogni push su `main` (per disattivarlo basta rimuovere la variabile).
  **CI**: `.github/workflows/pages.yml` runs `tools/check_site.py` on every push to `main` and on every pull request (the `check` job, mandatory). The `deploy` job depends on the repository variable `SITE_PUBLISH = "true"`: publication has been authorised since 2026-12-01, so the deploy runs on every push to `main` (remove the variable to disable it).
- **`robots.txt`**: va nella radice dell'host (repository `marcoand75.github.io` o dominio proprio), non in questo repository. Il file in `{{REPO}}/robots.txt` viene ignorato da GitHub Pages.
  **`robots.txt`**: belongs at the host root (the `marcoand75.github.io` repository or a custom domain), not in this repository. The file in `{{REPO}}/robots.txt` is ignored by GitHub Pages.
- **Vercel / Netlify**: deploy statico della sola cartella `site/` (nessun build).
  **Vercel / Netlify**: static deploy of the `site/` folder alone, with no build step.

---

## 10. Checklist di ogni aggiornamento / Update checklist

Prima di ogni commit che tocca il sito:

Before every commit that touches the site:

- [ ] `pwsh tools/site_update.ps1` → contatori riscritti nell'HTML con i valori reali / counters rewritten in the HTML with the real values
- [ ] `py tools/check_site.py` → 0 errori, 0 avvisi / 0 errors, 0 warnings
- [ ] Nuovi screenshot device in `site/img/dev-*.png` / New device screenshots
- [ ] Nuovi screenshot web mascherati in `site/img/web-*.png` / New masked web screenshots
- [ ] Mascheramento verificato su ogni immagine / Masking verified on every image
- [ ] Nessun link all'IP del robot nel sito / No link to the robot IP
- [ ] Gallerie e testi IT/EN presenti e coerenti / Bilingual copy complete and consistent
- [ ] Chiavi EN presenti in `assets/i18n.js` / English keys present in `assets/i18n.js`
- [ ] Nav scritta nell'HTML di ogni pagina, con `aria-current="page"` sul link attivo / Nav written in the HTML of every page, with `aria-current="page"` on the active link
- [ ] `api.html` e `tech.html` aggiornati se sono cambiati endpoint / API pages updated when endpoints change
- [ ] Mermaid renderizzato senza errori in `tech.html` / Mermaid renders without errors
- [ ] Lightbox: il click su un'immagine apre la modale, didascalia IT/EN, navigazione ←/→, Esc e 100% funzionano / Lightbox: clicking an image opens the modal, IT/EN caption, ←/→ navigation, Esc and 100% toggle work
- [ ] Link interni verificati (`tech.html`, `docs.html`, `api.html`) / Internal links verified
- [ ] Sito aperto in browser: nessuna console error, immagini caricate, toggle lingua e tema funzionanti / Opened in the browser: no console errors, images loaded, language and theme toggles working
- [ ] Menu mobile verificato a 360–390 px / Mobile menu verified at 360–390 px
- [ ] Verifica senza JavaScript: nav, testi e contatori leggibili / No-JavaScript check: navigation, copy, and counters still readable
- [ ] Commit locale e push autorizzato (dal 2026-12-01 il sito è pubblico: ogni push su `main` pubblica il sito) / Local commit and authorised push (since 2026-12-01 the site is public: every push to `main` publishes it)

---

## 11. Revisione periodica / Periodic review

Ogni volta che il firmware aggiunge funzionalità (nuova app, nuovo tab, nuovo endpoint, nuove schermate), ripetere la procedura: cattura, aggiornamento delle pagine interessate, rigenerazione delle statistiche, verifica del mascheramento, commit.

Whenever the firmware gains a feature (new app, new tab, new endpoint, new screens), repeat the procedure: capture, update the affected pages, regenerate statistics, verify masking, commit.

---

## 12. Facts that must stay aligned / Fatti da mantenere allineati

Quando il firmware cambia, these pages and numbers must be updated together:

- **56 espressioni** in 7 gruppi emotivi e **49 atti** (Face).
- **122 handler HTTP** su **98 URI** in `WebService.cpp` + `csi_webserver.cpp`, e **WebSocket `:81 /ws/radar`** (API).
- **8 stati del Brain**: `SLEEPING`, `WAKING`, `AWAKE`, `REACTING`, `DOZING`, `SHOW`, `INFO`, `MANUAL`.
- **14 app** registrate in `AppRegistry` (3 nascoste: `launcher`, `ble`, `wifi`; 11 visibili nel launcher).
- **12 tab visibili** nel rail e dashboard standalone `/radar` nella web UI.
- **4 slot** del Notifier, WAV-only, interazione sì/no con attesa di 30 s.
- Partizione `app0` da 6 MB in singolo slot: **nessun OTA**.
- La parola di attivazione è **predisposta ma senza modello**: non promettere la wake word come funzionante.

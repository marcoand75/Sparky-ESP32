# Profilo del sito — Sparky-ESP32

Standard adottato: **2.1.0** (v2.0.0 base + hub backlink, scroll UI e `download.html`)
· Livello obiettivo: **2 (Standard)** · Ultima revisione: **2026-12-31**

Dati macchina in `site.config.json` (`standardVersion: 2.1.0`, `conformanceTarget: 2`).

---

## Scheda progetto

| Campo | Valore |
|---|---|
| Nome | Sparky-ESP32 |
| Account e repository | `marcoand75` / `Sparky-ESP32` (repository **privato**) |
| Definizione (IT) | Robot da scrivania su ESP32-S3: viso AMOLED animato 368×448, assistente vocale, streaming e console web servita dal dispositivo, senza dipendenze cloud. Pensato a chi vuole costruire o modificare un robot da tavolo con hardware accessibile e codice aperto. |
| Definizione (EN) | Desk robot on ESP32-S3: 368×448 animated AMOLED face, voice assistant, streaming, and a web console served by the device itself, with no cloud dependency. Built for anyone who wants to assemble or modify a desk robot with accessible hardware and open code. |
| Tipo | Hardware + firmware open source (ESP32-S3 / Arduino / PlatformIO), emulatore desktop, web UI servita dal dispositivo |
| Pubblico e azione principale | Sviluppatori e hobbisti: leggere come funziona, clonare il repository, compilare e flashare il firmware, aprire issue e contribuire |
| Lingue e lingua predefinita | `it` (predefinita), `en` — vedi deroga D-001 |
| URL previsto | Sito di progetto `https://marcoand75.github.io/Sparky-ESP32/` (**pubblicato** dal 2026-12-01: vedi "Stato di pubblicazione") |
| Sito esistente | Sì: sito statico preesistente in `site/`, senza build, senza framework, bilingue con toggle client-side |
| Licenza | MIT — https://github.com/marcoand75/Sparky-ESP32/blob/main/LICENSE |
| Marchio | Accento ciano `#35e0ff` (tema scuro) / `#0ea5c9` (tema chiaro), favicon `site/assets/favicon.svg`, immagine social `site/assets/og-cover.png` (1200×630) |
| Natura commerciale | Gratuito e open source; nessuna vendita, nessun SaaS, nessuna donazione integrata (link Ko-fi non inserito: URL non noto) |
| Analytics, annunci, terze parti | **Nessuno.** Nessun cookie tecnico, nessun tracker, nessun contenuto incorporato di terze parti |
| Crawler AI per l'addestramento | Nessuna preferenza dichiarata; `robots.txt` con `Allow: /` nella radice dell'host (repository `marcoand75.github.io`, si veda "Crawler AI") |
| Prove disponibili | Screenshot reali del dispositivo e della console web (`site/img/`), repository con release `v1.1.0`, documentazione firmware bilingue (14 documenti in `docs/`) |

---

## Pagine e intenti

| URL | Lingua | Domanda dell'utente | Azione |
|---|---|---|---|
| `/` | it (toggle en) | "Cos'è questo progetto e come funziona?" | Capire il robot, aprire download o repository |
| `/download.html` | it (toggle en) | "Come scarico e installo i binari?" | Scaricare kit firmware, script flash ed emulatore |
| `/device.html` | it (toggle en) | "Che hardware ha e cosa fa sul display?" | Valutare l'hardware e le 14 app del menu (incl. CSI Radar) |
| `/webpage.html` | it (toggle en) | "Cosa posso fare dalla console web?" | Configurare rete, media, file, controllo remoto |
| `/emulator.html` | it (toggle en) | "Posso provarlo senza il dispositivo?" | Scaricare e avviare l'emulatore desktop |
| `/tech.html` | it (toggle en) | "Come è fatto il firmware?" | Leggere architettura, limiti e contraddizioni aperte |
| `/api.html` | it (toggle en) | "Quali endpoint espone il robot?" | Integrare l'API HTTP del dispositivo |
| `/docs.html` | it (toggle en) | "Dove trovo la documentazione e le procedure?" | Leggere i 14 documenti firmware, aggiornare il sito, leggere la governance |
| `/404.html` | it + en (statico) | "Questa pagina esiste?" | Tornare a una pagina utile |

---

## Crawler AI

Nessuna preferenza espressa e **nessun `robots.txt` in questo repository**: il file in
`{{REPO}}/robots.txt` viene ignorato da GitHub Pages, vale solo quello alla radice dell'host.

- Stato: `robots.txt` **creato il 2026-12-01** nel repository `marcoand75.github.io` (la
  radice dell'host), con `Allow: /` e la riga
  `Sitemap: https://marcoand75.github.io/Sparky-ESP32/sitemap.xml` (Allegato A8).
- Se in futuro si vuole vietare l'addestramento, la variante con `GPTBot`, `ClaudeBot` e
  `Google-Extended` va applicata alla radice dell'host, non a questo progetto.

## Terze parti e privacy

| Servizio | Scopo | Dati | Consenso necessario |
|---|---|---|---|
| (nessuno) | Il sito non carica risorse esterne: CSS, JS, font di sistema e immagini sono locali | — | — |

- Il tema e la lingua sono salvati in `localStorage` con prefisso `sparky_` (preferenze
  tecniche, nessun dato trasmesso): dichiarato nel footer di ogni pagina.
- Il sito non usa analytics, cookie non tecnici, mappe, video o font remoti.

---

## Analisi delle lacune (sito esistente)

| ID | Regola | Stato e prova | Esito | Priorità | Intervento | Rischio |
|---|---|---|---|---|---|---|
| G-01 | §3.2 HTML completo | La nav era generata da JS (`buildNav`): senza JS non c'erano link | Risolto | alta | Nav scritta nell'HTML di tutte le 7 pagine, `aria-current="page"` sul link attivo | — |
| G-02 | §3.2 contatori reali | I numeri esistevano solo in `assets/stats.js` (script bloccante, valori 0 nell'HTML) | Risolto | alta | `tools/site_update.ps1` scrive `data-count` + testo nell'HTML; `stats.js` eliminato | — |
| G-03 | §5.3 canonical | Nessun canonical | Risolto | alta | Canonical assoluto per pagina | — |
| G-04 | §5.3 Open Graph / Twitter / JSON-LD | Nessun tag social né dati strutturati | Risolto | alta | OG + Twitter Card + JSON-LD (`SoftwareSourceCode` sulla home, `WebPage` sulle altre) | — |
| G-05 | §4.2 tema senza lampo | Il tema era applicato dopo il caricamento, con override di `prefers-color-scheme` | Risolto | media | `assets/theme-init.js` sincrono nel `<head>`, tema salvato rispettato | — |
| G-06 | §9.3 immagini | ~42 immagini senza `width`/`height`/`loading`/`decoding` | Risolto | media | Dimensioni reali (device 368×448, web 1280×900, webp 960×684) + `loading`/`decoding`; LCP in eager con `fetchpriority="high"` | — |
| G-07 | §6 404 / sitemap / llms.txt | Nessuno dei tre file | Risolto | media | Creati `404.html`, `sitemap.xml`, `llms.txt` | — |
| G-08 | §4.3 accessibilità | Nessun skip-link, controlli lingua/tema senza nome accessibile | Risolto | media | Skip-link, `aria-label`/`title`/`aria-pressed` sui controlli, `aria-current` sulla nav | — |
| G-09 | §4.1 token CSS | Token non standard (`--ink`, `--muted`), `--focus` assente | Risolto | bassa | Rinominati in `--text`/`--text-dim`, aggiunto `--focus`, `[hidden] { display: none !important }` | — |
| G-10 | §3.3 struttura del repo | Note operative (`site/UPDATE.md`) dentro la cartella pubblicata; duplicati legacy (`site/style.css`, `site/i18n.js`) | Risolto | bassa | Note spostate in `docs/SITE-UPDATE.md`, duplicati eliminati | — |
| G-11 | §10.1 no-JS | Il menu mobile e le animazioni reveal dipendevano da JS | Risolto | media | Menu e reveal governati da `html.js`; senza JS i link restano raggiungibili | — |
| G-12 | §12.2 deroghe | Toggle lingua ereditato dallo stack esistente | **Deroga D-001** | media | Registrata, da rivedere | Seconda lingua non indicizzabile separatamente |

---

## Mappa URL

Nessun URL pubblico cambia: il sito non è mai stato pubblicato, la struttura delle pagine
resta `index.html`, `device.html`, `webpage.html`, `emulator.html`, `tech.html`, `api.html`,
`docs.html`. La 404 e i file di supporto sono nuovi ma non sostituiscono URL esistenti.

---

## Deroghe

| ID | Regola | Motivo | Rischio | Revisione entro |
|---|---|---|---|---|
| D-001 | §5.1 un URL per lingua | Il sito esistente è bilingue con toggle client-side (IT predefinito, EN con il pulsante); la seconda lingua non ha URL propri, quindi niente `hreflang` e niente voce `en/` in sitemap e `llms.txt` | La versione inglese non è indicizzabile separatamente; l'utente inglese può arrivare solo dalla home italiana | 2027-05-28 (o alla prima migrazione a URL separati) |

---

## Stato di pubblicazione

- **Pubblicato** dal 2026-12-01 su `https://marcoand75.github.io/Sparky-ESP32/` (HTTPS
  enforced, build type "workflow", sorgente `main`).
- Repository **pubblico** (`marcoand75/Sparky-ESP32`, licenza MIT): GitHub Pages è
  disponibile anche sul piano Free quando il repository è pubblico, quindi il vincolo
  422 del repository privato non si applica più.
- Il workflow `.github/workflows/pages.yml` esegue il controllo automatico a ogni push e a ogni
  pull request (job `check`, obbligatorio) e pubblica con il job `deploy` (autorizzato dalla
  repository variable `SITE_PUBLISH = "true"`, impostata il 2026-12-01).
- `baseUrl`, canonical, OG, sitemap e `llms.txt` sono valorizzati con l'URL pubblico
  `https://marcoand75.github.io/Sparky-ESP32/`: se l'hosting cambiasse, aggiornare questi
  file insieme al profilo.
- `robots.txt` è nella radice dell'host (repository `marcoand75.github.io`), non in questo
  repository: vedi la sezione "Crawler AI".
- Alternativa ancora disponibile: deploy statico della sola cartella `site/` su
  Vercel/Netlify (non eseguito, richiede autorizzazione).

---

## Prestazioni e budget

| Risorsa | Budget | Stato (misura locale) |
|---|---|---|
| Peso trasferito per pagina | ≤ 1 MB | La home carica CSS + 2 script + immagini `lazy` sotto la piega: entro budget |
| JavaScript compresso | ≤ 100 KB | `site/assets/site.js` + `theme-init.js` + `i18n.js`: pochi KB |
| Immagine principale | ≤ 250 KB | `site/assets/og-cover.png` 66 KB; le schermate webp sono ottimizzate |
| Lighthouse mobile | prestazioni, accessibilità, SEO ≥ 90 | Da misurare sul sito pubblicato (Lighthouse in locale non è rappresentativo) |

## SEM

Non attivo e non previsto: nessuna campagna, nessun budget, nessuna landing.
Il canonical punta agli URL senza parametri e i link interni non usano UTM.

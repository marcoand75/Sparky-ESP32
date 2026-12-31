# Sparky-ESP32 — Guida rapida al sito (IT / EN)

Sito statico bilingue (IT/EN) in `site/`, conforme allo standard di sito v2.1.0 (`SITE_GOVERNANCE.md`)
(`docs/SITE-STANDARD.md`, copia del template `SITE_TEMPLATE_GUIDE.md`).
La procedura completa di aggiornamento, governance e revisione è in **`site/docs.html`**,
nel documento di governance **`SITE_GOVERNANCE.md`** (repo root) e nel profilo
**`docs/SITE-PROFILE.md`**. Questa pagina è un promemoria operativo.

---

## Controlli e statistiche

```
py tools/check_site.py                 # controllo automatico: deve uscire con 0 errori
pwsh tools/site_update.ps1             # riscrive i contatori con i valori reali nell'HTML
```

`tools/site_update.ps1` calcola commit, file e righe di codice e li **scrive nell'HTML**
(elementi `<b data-stat="...">`): lo standard 2.0.0 vuole il numero vero già nel markup,
lo script serve solo a ricalcolarlo. Non esiste più `site/assets/stats.js`.

Statistiche: `commits`, `files`, `srcFiles`, `webFiles`, `loc`, `locSrc`, `locWeb`.

---

## Screenshot device (app sul display 368×448)

Dal dispositivo fisico (consigliato — schermate vere):
1. `POST http://<ip-robot>/api/app/<id>?action=open` → apri l'app
2. attendi ~1 s
3. `GET http://<ip-robot>/api/screen.bmp` → salva come `site/img/dev-<app>.png` (PNG 368×448)
4. `?action=close` → torna al launcher

Script che cattura tutte le app: `pwsh tools/device_capture.ps1`.

Esempio emulatore (anteprima viso/atti, WIP per le app):
```
robot_emu.exe --script "1:shot=site/img/dev-launcher.png; 2:tap=184,224; 3:shot=site/img/dev-music.png; 5:quit"
```

Ogni immagine pubblicata deve avere `alt`, `width`, `height` reali, `loading="lazy"` e
`decoding="async"` (l'immagine LCP della home invece `loading="eager"` + `fetchpriority="high"`).

---

## Mascheramento dati sensibili (obbligatorio)

| Reale | Mascherato |
|-------|------------|
| Indirizzo IP locale | `192.168.x.x` |
| SSID della rete domestica | `MyNetwork` |
| MAC del dispositivo | `AA:BB:CC:DD:EE:FF` |

Non pubblicare mai IP/SSID/MAC reali; non inserire l'IP del robot come link nel sito.

---

## Lingua

Il sito usa **un solo URL per lingua con toggle client-side** (deroga D-001 registrata in
`docs/SITE-PROFILE.md`): la lingua predefinita è l'italiano, l'inglese si attiva con il
pulsante nell'header e la scelta resta nel browser (`localStorage`, prefisso `sparky_`).
Le pagine non hanno URL `/en/` e non c'è `hreflang`: non aggiungerli senza allineare
sitemap, canonical e `llms.txt`.

---

## Pubblicazione

Il sito è **pubblicato** dal 2026-12-01 su `https://marcoand75.github.io/Sparky-ESP32/`:
il repository è pubblico, quindi GitHub Pages funziona anche sul piano Free. Il workflow
`.github/workflows/pages.yml` esegue sempre il controllo automatico e, con la repository
variable `SITE_PUBLISH = "true"`, pubblica la cartella `site/` a ogni push su `main`
(per disattivare la pubblicazione basta rimuovere la variabile). Alternativa: deploy
statico su Vercel/Netlify della sola cartella `site/`.

Il `robots.txt` sta nella **radice dell'host** (repository `marcoand75.github.io`), non
dentro questo repository: nel progetto non esiste.

---

## Documenti di riferimento

- `site/docs.html` — procedura completa + checklist aggiornamento
- `SITE_GOVERNANCE.md` (repo root) — documento di governance del sito
- `docs/SITE-PROFILE.md` — dati del progetto, gap analysis, deroghe, stato pubblicazione
- `docs/SITE-STANDARD.md` — copia del template standard applicato
- `docs/SITE-UPDATE.md` — questa guida operativa

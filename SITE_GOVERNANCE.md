# Sparky-ESP32 — Sito web: documento di governance

Questo documento **regola la gestione nel tempo** del sito statico di presentazione di Sparky-ESP32, ospitato in `site/`. È bilingue (IT/EN), professionale, completo e aggiornabile. Ogni modifica al sito deve rispettare queste regole.

---

## 1. Obiettivo del sito

Sito statico di presentazione (nessun build, nessun framework) che espone:
- **Home** (`index.html`): presentazione, statistiche animate, link rapidi.
- **Device** (`device.html`): viso, animazioni (atti) e tutte le app del menu, con schermate reali del display 368×448.
- **Webpage** (`webpage.html`): ogni tab/sottotab dell'interfaccia web servita dal robot, con screenshot.
- **API** (`api.html`): riferimento completo degli endpoint HTTP (9 gruppi, dalla web UI e da `docs/5-API-HTTP.md`).
- **Tecnico** (`tech.html`): architettura, loop, Brain, Face, Notifier, assistenti, Wi-Fi/risparmio, flussi.
- **Emulatore** (`emulator.html`): `robot_emu.exe`, come avviarlo e catturare schermate.
- **Documentazione** (`docs.html`): procedura di aggiornamento e questa governance.

---

## 2. Struttura dei file

```
site/
  index.html          home
  device.html         device (viso + app)
  webpage.html        web UI tabs
  api.html            API reference
  tech.html           technical deep dive
  emulator.html       emulator guide
  docs.html           update procedure + governance summary
  assets/
    style.css         design system (variabili CSS, componenti)
    i18n.js           dizionario IT/EN (data-i18n + span it/en)
    site.js           nav, i18n, contatori animati, tema, reveal
    stats.js          GENERATO da tools/site_update.ps1 (non modificare a mano)
  img/
    device-face.png, device-board.webp, board-details.webp
    dev-*.png         screenshot device (14 app, catturate da dispositivo/emulatore)
    web-*.png         screenshot web UI (tutti i tab/sottotab)
tools/
  site_update.ps1     rigenera site/assets/stats.js
  device_capture.ps1  cattura tutte le app dal dispositivo fisico via API
```

Regole:
- **Non creare pagine HTML nuove senza aggiornare la nav** (`assets/site.js`, costante `NAV`) e il dizionario (`assets/i18n.js`).
- **Tutte le immagini nuove** vanno in `site/img/` con naming `dev-<app>.png` (device) o `web-<area>-<sottotab>.png` (web).
- **`stats.js` non si modifica a mano**: viene rigenerato da `tools/site_update.ps1`.
- **Le pagine sono statiche**: nessun build, nessun server-side. Caricabili su GitHub Pages (repo pubblico/Pro), Vercel o Netlify.

---

## 3. Design system (riferimento)

Il sito usa un design system proprio in `assets/style.css`, ispirato alla web UI del robot (`sparky-amoled/src/web/assets/app.css`):

- **Tema dark** con variabili CSS (`--bg`, `--surface`, `--line`, `--ink`, `--accent`…). Tema chiaro disponibile via `data-theme="light"`.
- **Componente shell**: header sticky con nav rail, brand, toggle lingua/tema.
- **Componenti**: `.panel`, `.card`, `.shot` (figura immagine), `.gallery` (griglia), `.stats` / `.stat` (contatori animati), `.kpis` / `.kpi`, `.chip`, `.pill`, `.badge`, `.method`, `pre.ex` (codice/esempio), `.note` (callout).
- **Motion**: reveal alLO scroll (`.reveal`), hover sulle card/immagini. Rispetta `prefers-reduced-motion`.
- **Tipografia**: una famiglia sans (`--font`) + monospace (`--mono`), `tabular-nums` per i numeri, line-length < 80 car.
- **Bilinguismo**: `data-i18n="chiave"` sostituito via `assets/i18n.js`, oppure coppie `<span class="it">…</span><span class="en">…</span>` nascoste/mostrate da CSS in base a `html[lang]`.

---

## 4. Procedura di aggiornamento (comando unico)

Le statistiche si rigenerano con un comando:

```
pwsh tools/site_update.ps1
```

Riscrive `site/assets/stats.js` (commit, file, righe di codice `src/web`). Ogni pagina legge `stats.js` e aggiorna i contatori (`data-key`). Non modificare `stats.js` a mano.

---

## 5. Aggiungere uno screenshot / una schermata

### 5.1 Device (app sul display 368×448)

**Dal dispositivo fisico (consigliato — schermate vere):**
1. Apri l'app: `POST http://<ip-robot>/api/app/<id>?action=open`.
2. Attendi ~1 s.
3. Scarica il frame: `GET http://<ip-robot>/api/screen.bmp` (RGB565, 368×448).
4. Converti in PNG 368×448 e salva in `site/img/dev-<app>.png`.
5. Chiudi l'app (`?action=close`) e torna al launcher.

Script che cattura tutte le app: `pwsh tools/device_capture.ps1`.

**Dall'emulatore (anteprima viso/atti, WIP per le app):**
```
robot_emu.exe --script "1:shot=site/img/dev-home.png; 2:tap=184,224; 3:shot=site/img/dev-act.png; 5:quit"
```
Comandi: `expr`, `act`, `say`, `tap=x,y`, `stroke`, `hold`, `shot=<path>`, `quit`. I `tap` usano pixel 368×448.

### 5.2 Web (tab/sottotab)

Apri la web UI nel browser, visita ogni tab/sottotab, salva lo screenshot in `site/img/web-<area>-<sottotab>.png`.

---

## 6. Mascheramento dati sensibili (OBBLIGATORIO)

Non pubblicare mai IP, SSID o MAC reali nel sito. Sostituire deterministiquement:

| Reale | Mascherato |
|-------|------------|
| IP `192.168.100.x` | `192.168.x.x` |
| SSID `MARCO` | `MyNetwork` |
| MAC `AA:BB:…` | `AA:BB:CC:DD:EE:FF` |

- Lo schermo **Info** del dispositivo mostra IP e SSID reali: oscurare l'area dei valori a destra delle righe `Wi-Fi` e `IP` prima di salvare (rettangolo pieno `#0B0F18`).
- **Non inserire mai l'IP del robot come link nel sito.**
- Verificare con OCR che nessuna immagine pubblicata contenga dati sensibili.

---

## 7. Aggiungere un nuovo tab / sottotab / pagina

1. Salva lo screenshot in `site/img/` (`dev-*.png` o `web-*.png`).
2. Aggiungi `<figure class="shot"><img src="img/…"><figcaption>…</figcaption></figure>` nella galleria dell'area giusta (`device.html`, `webpage.html`).
3. Se è una nuova **area**, aggiungi `<section>` con `<h2>` e `<div class="gallery">`.
4. Se è una nuova **pagina**, crea il file HTML, aggiungila a `NAV` in `assets/site.js` e alle chiavi in `assets/i18n.js`.
5. Testi bilingui: `<span class="it">…</span><span class="en">…</span>` oppure `data-i18n` (chiavi in `i18n.js`).
6. Griglie reattive: usare `.g2`/`.g3`/`.g4`/`.g5` (diventano 1 colonna sotto i 900/600 px).

---

## 8. Aggiornare l'API

`api.html` riporta tutti gli endpoint (metodo, percorso, descrizione), fonte canonica `docs/5-API-HTTP.md` e `sparky-amoled/src/web/assets/tabs/api.js` (GROUPS). Quando si aggiungono endpoint, aggiornare `api.html` e, se utile, il riepilogo in `tech.html`.

---

## 9. Pubblicazione

- **GitHub Pages**: richiede repo pubblico o piano Pro (repo privato Free → HTTP 422). L'utente ha scelto di **non pubblicare**: **non fare push senza esplicita autorizzazione "push"**.
- **Vercel / Netlify**: deploy statico della sola cartella `site/` (nessun build).

---

## 10. Checklist di ogni aggiornamento / revisione

Prima di ogni commit che tocca il sito:

- [ ] `pwsh tools/site_update.ps1` → `site/assets/stats.js` aggiornato
- [ ] Nuovi screenshot device in `site/img/dev-*.png`
- [ ] Nuovi screenshot web (mascherati) in `site/img/web-*.png`
- [ ] Mascheramento verificato su ogni immagine (nessun `192.168.100`, `MARCO`, MAC reale)
- [ ] Nessun link all'IP del robot nel sito
- [ ] Gallerie e testi IT/EN presenti e coerenti
- [ ] `api.html` e `tech.html` aggiornati se sono cambiati endpoint
- [ ] Chiavi EN presenti in `assets/i18n.js`
- [ ] Nav aggiornata in `assets/site.js` se è stata aggiunta una pagina
- [ ] Link interni verificati (`tech.html`, `docs.html`, `api.html`)
- [ ] Sito aperto in browser: nessuna console error, immagini caricate, toggle lingua funzionante
- [ ] Commit locale (no push senza autorizzazione "push")

---

## 11. Revisione periodica

Ogni volta che il firmware aggiunge funzionalità (nuova app, nuovo tab, nuovo endpoint), ripetere la procedura di questa sezione: cattura schermate, aggiorna le pagine interessate, rigenera le statistiche, verifica il mascheramento, commit.

---

## English summary

This document governs the long-term management of the Sparky-ESP32 static site in `site/`. Bilingual (IT/EN), no build. Regenerate stats with `pwsh tools/site_update.ps1` (writes `site/assets/stats.js`). Capture device app screenshots via the device HTTP API (`POST /api/app/<id>?action=open`, `GET /api/screen.bmp`) using `tools/device_capture.ps1`. Mask IP `192.168.100.x`→`192.168.x.x`, SSID `MARCO`→`MyNetwork`, MAC→`AA:BB:CC:DD:EE:FF` on every image; never link the robot IP. Update `api.html` when endpoints change. Publishing on hold (private Free repo → GitHub Pages 422; explicit "push" required). Follow the checklist above on every change.

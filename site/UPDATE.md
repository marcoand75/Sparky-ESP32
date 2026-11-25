# Sparky-ESP32 — Guida al sito (IT / EN) — aggiornamento e revisione

Sito statico bilingue (IT/EN) in `site/`, pronto per GitHub Pages, Vercel o Netlify.
Questa guida spiega **come aggiornare e revisionare** il sito a ogni nuova implementazione:
statistiche, screenshot device (app/UI/animazioni), screenshot web, API, testi, mascheramento dati sensibili.

---

## 1. Struttura

```
site/
  index.html      # homepage: hero (viso), aree Device / Webpage / Emulatore, funzioni, flussi, repo
  tech.html       # pagina tecnica: architettura, loop, Brain, Face, Notifier, assistenti, API (9 gruppi/~98 righe)
  style.css       # tema dark, accento verde/vetro, griglie reattive
  i18n.js         # dizionario IT/EN + toggle lingua (data-i18n / span it/en)
  stats.js        # GENERATO da tools/site_update.ps1 (non modificare a mano)
  img/            # screenshot device (dev-*.png) e web (web-*.png) + foto board
  UPDATE.md       # questa guida
tools/
  site_update.ps1 # rigenera site/stats.js (comandi: pwsh tools/site_update.ps1)
  device_capture.ps1 # cattura tutte le app dal dispositivo via HTTP API
  emu_capture.ps1    # cattura le app dall'emulatore (WIP, richiede robot_emu.exe)
```

---

## 2. Aggiornare le statistiche (un comando)

```
pwsh tools/site_update.ps1
```

Riscrive `site/stats.js` (commit, file, righe di codice src/web). La homepage legge
`stats.js` e aggiorna i contatori animati (elementi `data-key`, `<script src="stats.js">` caricato
prima dello script di count-up). Non modificare `stats.js` a mano.

Statistiche disponibili: `commits`, `files`, `srcFiles`, `webFiles`, `loc`, `locSrc`, `locWeb`.

---

## 3. Screenshot DEVICE (app sul display 368×448)

### 3a. Dal dispositivo fisico (consigliato: schermate vere di ogni app)

Il robot espone un'API HTTP su `http://<ip-del-robot>/` (non hard-codificata nel sito).
Per ogni app: aprila con `POST /api/app/<percorso>?action=open`, attendi il frame, poi scarica
`GET /api/screen.bmp` (framebuffer RGB565, 368×448) e convertilo in PNG.

Esempio (PowerShell, già incapsulato in `tools/device_capture.ps1`):

```
Invoke-WebRequest -Uri "http://192.168.100.79/api/app/music?action=open" -Method Post
# attendi ~1s
$img = Invoke-WebRequest -Uri "http://192.168.100.79/api/screen.bmp"
# converti BMP -> PNG 368x448 e salva in site/img/dev-musica.png
```

Percorsi app (`/api/app/<percorso>`): `music`, `gallery`, `gbc`, `news`, `stream`, `info`,
`settings`, `assistant`, `diag`, `bruce`, `launcher`, `ble`, `wifi`.
Tra le app, `ble` e `wifi` sono nascoste dal launcher ma apribili via API; `launcher` riporta
sulla home. Tra una cattura e l'altra chiudi l'app (`?action=close`) e torna al launcher.

Lo script `tools/device_capture.ps1` cattura **tutte** le app in `site/img/dev-*.png`.

### 3b. Dall'emulatore (solo anteprima viso/atti; WIP per le app)

L'emulatore `sparky-amoled/emulator/robot_emu.exe` esegue il firmware e supporta la modalità
script con cattura del display:

```
robot_emu.exe --script "1:shot=site/img/dev-home.png; 2:tap=184,224; 3:shot=site/img/dev-act.png; 5:quit"
```

Comandi script: `expr`, `act`, `say`, `tap=x,y`, `stroke`, `hold`, `shot=<path>`, `quit`.
I `tap` usano coordinate pixel del display 368×448. I PNG sono solo il display (nessuna cornice).
`tools/emu_capture.ps1` guida l'emulatore come un utente (launcher → cursore → app → tasto `P`).

> Nota: l'emulatore compilato non include tutte le app (news/stream/gbc dipendono da flag di
> compilazione). Per le schermate definitive delle app usare il dispositivo fisico (3a).

### 4. Mascheramento dati sensibili (obbligatorio su tutte le immagini)

Non pubblicare mai IP, SSID o MAC reali nel sito. Sostituire deterministiquement:

| Reale | Mascherato |
|-------|------------|
| IP `192.168.100.x` | `192.168.x.x` |
| SSID `MARCO` | `MyNetwork` |
| MAC `AA:BB:...` | `AA:BB:CC:DD:EE:FF` |

Sul dispositivo fisico lo schermo **Info** mostra IP e (eventualmente) SSID: prima di salvare,
oscurare l'area dei valori a destra delle righe `Wi-Fi` e `IP` (rettangolo pieno color background
`#0B0F18`). Verificare con OCR che non compaiano più `192.168.100`, `MARCO` né pattern MAC.
Non inserire mai l'IP del robot come link nel sito.

---

## 5. Screenshot WEBPAGE (tab e sottotab dell'interfaccia web)

Apri la web UI del robot nel browser, visita ogni tab/sottotab (`Info`, `Statistiche`, `Brain`,
`Informazioni`, `API`, `File`, `Impostazioni`×5, `Conversazione`×3, `Media`×3, `Streaming`×3)
e salva lo screenshot in `site/img/web-<area>-<sottotab>.png`.

**Maschera sempre** IP, SSID, MAC prima dello scatto (console DevTools: replace del testo, poi
ricarica/attendi). I file già presenti sono stati mascherati.

---

## 6. Aggiungere un nuovo screenshot / tab / sottotab

1. Salva l'immagine in `site/img/` (`dev-*.png` per il device, `web-*.png` per il web).
2. In `index.html` aggiungi `<figure class="shot"><img src="img/..."><figcaption>…</figcaption></figure>`
   nella galleria dell'area giusta.
3. Se è una nuova **area**, aggiungi `<div class="area"><h3>…</h3><div class="gallery">…`.
4. Testi bilingui: `<span class="it">…</span><span class="en">…</span>` oppure `data-i18n`
   (chiavi in `i18n.js`).
5. Se serve una nuova griglia colonne, aggiungila in `style.css` (es. `.g4`) e rendila reattiva
   (`@media(max-width:860px)` → 1 colonna).

---

## 7. App disponibili sul dispositivo (riferimento)

| App | Percorso API | Schermata | Descrizione |
|-----|--------------|-----------|-------------|
| Launcher | `launcher` | dev-launcher.png | menu app; tap apre, swipe scorre |
| MP3 player | `music` | dev-music.png | player MP3 da SD |
| Foto | `gallery` | dev-gallery.png | foto da SD con anteprima |
| Game Boy | `gbc` | dev-gbc.png | emulatore GB/GBC integrato |
| News | `news` | dev-news.png | lettore feed notizie |
| Camera | `stream` | dev-stream.png | telecamere e video live |
| Informazioni | `info` | dev-info.png | sistema, rete, batteria, uptime (mascherato) |
| Impostazioni | `settings` | dev-settings.png | volume, luminosità, suoni, PTT |
| Assistente AI | `assistant` | dev-assistant.png | stato, voce, API, modello attivo |
| Diagnostica | `diag` | dev-diag.png | verifica globale display/tocco/mic/codec |
| Strumenti di rete | `bruce` | dev-bruce.png | BLE scanner e tool di rete |
| BLE Scanner | `ble` | dev-ble.png | scansione BLE e servizi |
| Wi-Fi | `wifi` | dev-wifi.png | reti, scansione, connessione (SSID mascherato) |

---

## 8. API (pagina tecnica)

`tech.html` riporta l'elenco completo degli endpoint (come il tab API della web UI), con esempi:
9 gruppi / ~98 righe, `<details class="api-grp">` + tabella (metodo/path/descrizione +
`<pre class="ex">` richiesta/risposta). Aggiornarlo quando si aggiungono endpoint. Fonte canonica:
`sparky-amoled/src/web/assets/tabs/api.js` (GROUPS).

---

## 9. Pubblicazione (in attesa di decisione)

- **GitHub Pages**: richiede repo pubblico o piano Pro (repo privato Free → HTTP 422). L'utente
  ha scelto di **non pubblicare**: non fare push senza esplicita autorizzazione "push".
- **Vercel / Netlify**: deploy statico della cartella `site/` (nessun build).

---

## 10. Checklist di aggiornamento e revisione

- [ ] `pwsh tools/site_update.ps1` → `site/stats.js` aggiornato
- [ ] screenshot device nuovi (device_capture.ps1) in `site/img/dev-*.png`
- [ ] screenshot web nuovi (mascherati) in `site/img/web-*.png`
- [ ] mascheramento verificato su ogni immagine (nessun `192.168.100`, `MARCO`, MAC reale)
- [ ] nessun link all'IP del robot nel sito
- [ ] `index.html` gallerie aggiornate; testi IT/EN presenti
- [ ] `tech.html` API aggiornate (gruppi/righe/esempi)
- [ ] `i18n.js` chiavi EN (se usate `data-i18n`)
- [ ] link interni e a `tech.html` / `UPDATE.md` verificati
- [ ] sito aperto in browser: nessuna console error, immagini caricate, toggle lingua funzionante
- [ ] commit locale (no push senza autorizzazione)

---

## English summary

Static bilingual site in `site/`. Update stats with `pwsh tools/site_update.ps1` (writes
`site/stats.js`; homepage reads it via `data-key` counters). Device screenshots: capture each app
from the live device with `POST /api/app/<path>?action=open` then `GET /api/screen.bmp` (368×448),
convert to `site/img/dev-*.png` (`tools/device_capture.ps1` does all apps). Emulator previews via
`robot_emu.exe --script "…:shot=…; …quit"`. Mask IP `192.168.100.x`→`192.168.x.x`, SSID
`MARCO`→`MyNetwork`, MAC→`AA:BB:CC:DD:EE:FF` on every image; no robot IP link in the site.
Web screenshots in `site/img/web-*.png`, also masked. Add figures to `index.html`, keep API list
in `tech.html`, add EN strings in `i18n.js`. Publishing on hold (private Free repo → GitHub
Pages 422; use Vercel/Netlify or make the repo public/Pro only on explicit "push").

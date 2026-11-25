# Sparky-ESP32 — Guida al sito (IT / EN)

Sito statico in `site/`, bilingue (IT/EN), pubblicabile su GitHub Pages (o Vercel/Netlify).
Questa guida spiega **come aggiornarlo** a ogni nuova implementazione: statistiche, screenshot
device (app/UI/animazioni), screenshot web, API, testi.

---

## 1. Struttura

```
site/
  index.html      # homepage: hero (viso), 3 aree (Device, Webpage, Emulatore), funzioni, flussi
  tech.html       # pagina tecnica: architettura, loop, Brain, Face, Notifier, assistenti, API
  style.css       # tema (dark, accento verde, vetro)
  i18n.js         # dizionario IT/EN + toggle lingua (data-i18n)
  stats.js        # GENERATO da tools/site_update.ps1 (contatori)
  img/            # screenshot (device + web) e foto board
  UPDATE.md       # questa guida
tools/site_update.ps1   # comando di aggiornamento statistiche
```

---

## 2. Aggiornare le statistiche (un comando)

```
pwsh tools/site_update.ps1
```

Riscrive `site/stats.js` (commit, file, righe di codice src/web). La homepage legge
`stats.js` e aggiorna i contatori (elementi `data-key`). Non modificare `stats.js` a mano.

Statistiche disponibili: `commits`, `files`, `srcFiles`, `webFiles`, `loc`, `locSrc`, `locWeb`.

---

## 3. Screenshot DEVICE (app, UI, animazioni)

L'emulatore `sparky-amoled/emulator/robot_emu.exe` **esegue il firmware** e ha una modalità
script con cattura del display (368×448):

```
robot_emu.exe --script "1:shot=site/img/dev-home.png; 2:tap=184,224; 3:shot=site/img/dev-act.png; 5:quit"
```

Comandi script: `expr=<nome>`, `act=<nome>`, `say=<testo>`, `tap=x,y`, `stroke`, `shot=<path>`,
`quit`. I `tap` usano coordinate **pixel del display 368×448** (0..368, 0..448).

Tasti (modalità interattiva): `1-9` facce, `0` atto casuale, `TAB` avanti, `[` `]` atto,
`H` hola, `Y`/`U` sì/no, `A` auto, `V` talk, `S` bang, `W` wake word. Click = tap, drag = pet.

Per catturare una **app**: dal launcher (home) fai `tap` sull'icona (coordinate in pixel), poi
`shot`. Ripeti per ogni app (Assistente, Galleria, Musica, BLE Scanner, Wi-Fi, Info…).

Suggerimento: usa `--script` con più step e `shot` prima di `quit`; i PNG sono il **solo display**
(nessuna cornice), pronti per il sito.

---

## 4. Screenshot WEBPAGE (tab e sottotab)

Apri la web UI del robot nel browser, vai su ogni tab/sottotab e salva lo screenshot.
**Maschera sempre** i dati sensibili (IP, SSID, MAC) prima dello scatto: in DevTools Console
esegui un replace del testo (IP → 192.168.x.x, SSID → MyNetwork, MAC → AA:BB:CC:DD:EE:FF)
e ricarica/attendi. Nomina i file `web-<area>-<sottotab>.png` in `site/img/`.

---

## 5. Aggiungere un nuovo tab/sottotab al sito

1. Aggiungi lo screenshot in `site/img/` (device o web).
2. In `index.html` aggiungi un `<figure class="shot">` nella galleria dell'area giusta.
3. Se è una nuova **area**, aggiungi un `<div class="area"><h3>…</h3><div class="gallery">…`.
4. Testi bilingui: usa `<span class="it">…</span><span class="en">…</span>` oppure `data-i18n`
   (chiavi in `i18n.js`).

---

## 6. Specifiche APP / UI su device (riferimento)

- **Launcher**: menu iniziale con icone app; tap apre, swipe scorre.
- **Assistente**: schermata vocale (stato, chiave API, rete Wi-Fi); push-to-talk; risposte
  testuali e vocali; profilo attivo (Gemini o alternativi).
- **Galleria**: foto da SD, anteprima.
- **Musica**: player MP3 da SD (play/stop, volume).
- **BLE Scanner**: scansione 5 s, elenco dispositivi, servizi.
- **Wi-Fi**: reti salvate, scansione, connessione.
- **Info/Stato**: sistema, rete, pila, metriche.
- **Animazioni (atti)**: espressioni e reazioni con durata; `Say` = fumetto con typewriter e,
  se interattivo, pulsanti ✓/✗.
- **Interazioni**: tap (apri/avanti), stroking (coccole), hold (push-to-talk), swipe su/giù (menu),
  pulsante laterale (boot/pwr).
- **Menu**: launcher + submenu (es. “Strumenti di rete”); back = chiudi app.

> Nota: l'emulatore non emula ancora tutte le app (WIP). Le app mancanti vanno catturate da
> emulatore completato o da foto reali del dispositivo.

---

## 7. API (pagina tecnica)

`tech.html` riporta l'elenco completo degli endpoint (come il tab API della web UI), con esempi.
Aggiornalo quando aggiungi endpoint: gruppo `<details class="api-grp">` + tabella
(metodo/path/descrizione + `<pre class="ex">` per richiesta/risposta).

---

## 8. Pubblicazione

- **GitHub Pages**: repo pubblico (o Pro) → Settings → Pages → Source “GitHub Actions”.
  Il workflow `.github/workflows/pages.yml` pubblica `site/` dai push su `main`.
- **Vercel/Netlify**: deploy statico della cartella `site/` (nessun build).

---

## 9. Checklist update

- [ ] `pwsh tools/site_update.ps1` (stats.js)
- [ ] screenshot device nuovi (emulatore `--script` + `shot`)
- [ ] screenshot web nuovi (mascherati)
- [ ] `index.html` gallerie aggiornate
- [ ] `tech.html` API aggiornate
- [ ] `i18n.js` chiavi EN
- [ ] commit + (se vuoi) push

---

## English summary

Static bilingual site in `site/`. Update stats with `pwsh tools/site_update.ps1` (writes
`site/stats.js`). Device screenshots: the emulator runs the firmware and supports
`--script "1:shot=...; 2:tap=x,y; ...; quit"` (tap in 368×448 pixels). Web screenshots: capture
each tab/sub-tab and mask IP/SSID/MAC. Add new figures to `index.html`; update the API list in
`tech.html`; add EN strings in `i18n.js`. Publish via GitHub Pages (public repo or Pro) or
Vercel/Netlify. The emulator is a WIP (not all device apps emulated yet).
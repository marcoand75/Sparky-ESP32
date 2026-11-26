# Sparky-ESP32 — Guida rapida al sito (IT / EN)

Sito statico bilingue (IT/EN) in `site/`, pronto per GitHub Pages, Vercel o Netlify.
La procedura completa di aggiornamento, governance e revisione è in **`site/docs.html`** e nel documento di governance **`SITE_GOVERNANCE.md`** (repo root). Questa pagina è un promemoria operativo.

---

## Comando unico — statistiche

```
pwsh tools/site_update.ps1
```

Rigenera `site/assets/stats.js` (commit, file, righe di codice `src/web`). Ogni pagina lo legge e aggiorna i contatori animati (`data-key`). Non modificare `stats.js` a mano.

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

---

## Mascheramento dati sensibili (obbligatorio)

| Reale | Mascherato |
|-------|------------|
| Indirizzo IP locale | `192.168.x.x` |
| SSID della rete domestica | `MyNetwork` |
| MAC del dispositivo | `AA:BB:CC:DD:EE:FF` |

Non pubblicare mai IP/SSID/MAC reali; non inserire l'IP del robot come link nel sito.

---

## Pubblicazione

Repo privato + Free plan → GitHub Pages non disponibile (HTTP 422). L'utente ha scelto di **non pubblicare**: non fare push senza esplicita autorizzazione "push". Alternativa: deploy statico su Vercel/Netlify della sola cartella `site/`.

---

## Documenti di riferimento

- `site/docs.html` — procedura completa + checklist aggiornamento
- `SITE_GOVERNANCE.md` (repo root) — documento di governance del sito

# Changelog

Tutte le modifiche rilevanti a **Sparky-ESP32** sono documentate in questo file.
Il formato segue [Keep a Changelog](https://keepachangelog.com/it/1.1.0/) e il progetto
adotta il [Semantic Versioning](https://semver.org/lang/it/).

## [1.2.0] — 2026-12-31

### Aggiunto

- **Sparky-CSI Radar (app #14):** sensing Wi-Fi CSI multi-piano (`SOL` / `P1` / `PT`),
  stima presenza/movimento e frequenza respiratoria (filtro Butterworth ordine 4 +
  FFT 512 punti), interfaccia AMOLED a 3 schermate (`csi_ui_amoled`), dashboard web
  dedicata `/radar`, tab integrato nella console e stream WebSocket su porta `:81`
  (`/ws/radar`) con allocation sicura in PSRAM e lazy WebSocket init (`feb48e3`,
  `5f6b6c4`).
- **Scoperta automatica mDNS (`_ailocalvoice._tcp`):** lookup unicast dei server locali
  AiLocalVoiceServer dalla scheda Assistente e in background (`ca85b05`, `48b45b0`,
  `0a1f5c4`, `4968cbc`).
- **Paletta AMOLED modernizzata e dock bar:** card con bordi, badge stato header,
  barra dock touch inferiore e coerenza swipe/G_HOLD (`40911ac`, `a98f93d`, `1c24907`,
  `f2e38a1`).
- **Asset Web compressi in Gzip a compile-time:** generazione automatica in PROGMEM +
  ETag / `304 Not Modified` + endpoint leggero `/api/version` (`43f77da`, `48e61f6`).
- **Anteprima vettoriale atti:** rendering degli accessori/props nella vista live della
  scheda Brain con `actTime`, `actDur` e `actText` (`5beabb3`).
- **Web UI — Controllo aggiornamenti GitHub & Crediti visibili:** badge versione e link
  autore/repository `marcoand75 / Sparky-ESP32` nella topbar; pannello **Aggiornamenti
  GitHub** in `Informazioni` con confronto versioni, note di rilascio, download diretto
  degli asset e istruzioni chiare di flash USB.
- **Web UI — Impostazioni semplificate:** profili rapidi con 1 clic (`Scrivania`,
  `Silenzioso`, `Risparmio`, `Notte`) e raggruppamento delle opzioni tecniche avanzate.
- **Localizzazione bilingue IT/EN estesa:** traduzione completa via `I18n.h` anche per
  `InfoScreen`, `DiagnosticsScreen`, `BruceAppsScreen`, `BleScanner` e `CsiUiAmoled`
  (zero heap extra); copertura EN estesa a tutte le schede Web UI (`i18n.js`) e
  selettore `IT / EN` nativo nella dashboard `/radar`.
- **Rilasci, CI/CD e Flash Kit:** script unificati `tools/build_release.ps1` e
  `tools/flash/{flash.bat,flash.ps1,flash.sh}`, immagine unica `-merged.bin`, checksum
  `SHA256SUMS.txt`, workflow GitHub `.github/workflows/{ci.yml,release.yml}`, template
  issue/PR, test offline (`tests/`) e documentazione di governance (`THIRD-PARTY-NOTICES.txt`,
  `CONTRIBUTING.md`, `CODE_OF_CONDUCT.md`, `SECURITY.md`, `docs/RELEASE.md`).
- **Sito di progetto (`site/`) allineato a `SITE_STANDARD` v2.1:** link Hub obbligatorio
  verso `https://marcoand75.github.io/`, pagina dedicata `download.html` con lettura live
  dell'ultima GitHub Release, pagina API/Docs/Tech aggiornate a 14 app e CSI Radar.

### Corretto

- Fix emulatore desktop (pressione breve tasto laterale al rilascio `< 0,5 s`, typo log
  `ready`, rimozione percorsi locali hardcodati in `emu_build.ps1` e `Makefile`, download
  automatico opzionale `raylib` 6.2) (`a365665`).
- Rimozione di warning di compilazione C++ (`WebService.cpp`, `main.cpp`) e
  sanitizzazione IP privati/porte locali in esempi, script `tools/` e `testdata/`.
- `sparky-amoled/build.ps1` aggiornato da `arduino-cli` a PlatformIO (`pio run`).

---

## [1.1.0] — 2026-11-28

### Aggiunto

- **Game Boy emulator on-device e via Web UI (`gbc`):** supporto ROM `.gb` / `.gbc` su
  scheda SD con libreria ROM, salvataggi su LittleFS, controlli touch + joypad web e
  anteprima dal vivo (`ff265f9`, `83f94b9`).
- **Emulatore desktop (`robot_emu`):** mount virtuale di SD e LittleFS, cattura frame e
  scripting automatico via `--script` (`e827dc5`).
- **Integrazione AiLocalVoiceServer:** chat LLM locale, sintesi TTS e STT senza servizi
  cloud a pagamento (`b988c29`, `f02ea78`).
- **Sito statico bilingue IT/EN (`site/`) conforme a `SITE_STANDARD` v2.0.0** e deploy
  automatico su GitHub Pages (`98e1168`, `4f639f1`, `23ecf39`).

---

## [1.0.0] — 2026-11-24

### Aggiunto

- Prima release pubblica di **Sparky-ESP32** su **Waveshare ESP32-S3-Touch-AMOLED-1.8**:
  motore espressivo vettoriale del viso, assistente vocale Gemini / OpenAI-compatible,
  push-to-talk, lettore MP3, galleria fotografica, feed RSS, stream MJPEG/PCM, BLE
  Scanner, diagnostica hardware e console Web UI servita localmente dal dispositivo
  (`7a90031`, `37ab244`, `07c8e15`, `ccd5830`).

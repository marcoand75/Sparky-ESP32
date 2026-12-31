# Sparky-ESP32

[Italiano](README.md) · [English](README.en.md)

[![Release](https://img.shields.io/github/v/release/marcoand75/Sparky-ESP32?style=flat-square&color=00875a)](https://github.com/marcoand75/Sparky-ESP32/releases/latest)
[![CI](https://img.shields.io/github/actions/workflow/status/marcoand75/Sparky-ESP32/ci.yml?branch=main&style=flat-square&label=CI)](https://github.com/marcoand75/Sparky-ESP32/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue?style=flat-square)](LICENSE)
[![Platform](https://img.shields.io/badge/ESP32--S3-AMOLED%20368%C3%97448-0ea5e9?style=flat-square)](#hardware-e-toolchain)
[![Website](https://img.shields.io/badge/docs-marcoand75.github.io-7c3aed?style=flat-square)](https://marcoand75.github.io/Sparky-ESP32/)

**Desktop robot open-source su ESP32-S3 con display touch AMOLED 368×448, volto espressivo vettoriale, assistente vocale offline/cloud, Sparky-CSI Radar multi-piano e console Web locale senza cloud obbligatorio.**

Sviluppato da **[Marco Andreacchio](https://marcoand75.github.io/)** ([@marcoand75](https://github.com/marcoand75)) · **[Sito del progetto & Download](https://marcoand75.github.io/Sparky-ESP32/)** · **[Pacchetti Release](https://github.com/marcoand75/Sparky-ESP32/releases/latest)**

---

## Funzionalità principali

- **Volto animato vettoriale (56 espressioni, 49 atti, 6 mood):** rendering diretto QSPI a 80 MHz in PSRAM, reazioni autonome a voce, tatto e accelerometro IMU, sincronia del fumetto testuale con l'audio parlato.
- **14 app integrate sul display AMOLED:** Launcher, MP3 player (SD), Galleria foto, Emulatore Game Boy (`Peanut-GB` + audio `minigb_apu`), News RSS, Camera Stream (MJPEG), Informazioni, Impostazioni, Assistente AI, Verifica globale, Strumenti di rete, BLE Scanner, **Sparky-CSI Radar** e Wi-Fi Setup.
- **Sparky-CSI Radar (app #14):** sensing Wi-Fi CSI multi-piano (`SOL` / `P1` / `PT`) con rilevamento presenza/movimento e stima della frequenza respiratoria (filtro Butterworth ordine 4 + FFT 512 punti), interfaccia touch AMOLED a 3 schermate e dashboard `/radar` in tempo reale via WebSocket (`:81`).
- **Assistente vocale locale o cloud:** push-to-talk (PTT), wake word *"Hi ESP"*, chat e sintesi vocale via **[AiLocalVoiceServer](https://github.com/marcoand75/AiLocalVoiceServer)** con **auto-discovery mDNS (`_ailocalvoice._tcp`)** o qualsiasi endpoint OpenAI-compatible / Google Gemini.
- **Console Web servita dal dispositivo:** asset compressi in Gzip a compile-time con caching `ETag` (`304`), controllo remoto dal vivo (`/control`), grafico Brain, gestore SD, API Console interattiva, **Profili rapidi (1 clic)** nelle Impostazioni (`Scrivania`, `Silenzioso`, `Risparmio`, `Notte`) e **controllo aggiornamenti su GitHub Releases** nella scheda Informazioni.
- **Multilingue completo IT / EN:** lingua del display (`lang`) e lingua della console web (`webLang` + toggle su `/radar`) indipendenti, con zero consumo aggiuntivo di RAM sul microcontrollore.
- **Emulatore desktop Windows (`robot_emu.exe`):** compila e avvia il firmware reale su PC tramite `raylib` con SD e LittleFS virtuali e cattura automatica screenshot (`--script`).

---

## Download e installazione rapida

> **Aggiornamenti firmware (USB):** lo schema partizioni singolo `app0` (6 MB) non usa partizioni OTA wireless. Puoi verificare la disponibilità di nuove versioni direttamente dalla Web UI (**Informazioni → Aggiornamenti GitHub**) o da [`site/download.html`](https://marcoand75.github.io/Sparky-ESP32/download.html), scaricare il pacchetto e aggiornare via USB-C.

### 1. Da pacchetto Release precompilato (consigliato)

Scarica da **[GitHub Releases](https://github.com/marcoand75/Sparky-ESP32/releases/latest)**:

- `Sparky-ESP32-<ver>-firmware-kit.zip` — contiene l'immagine unica `-merged.bin` (`0x0`), i binari separati (`bootloader.bin`, `partitions.bin`, `firmware.bin`), gli script `flash.bat` / `flash.ps1` / `flash.sh` e `THIRD-PARTY-NOTICES.txt`.
- `Sparky-ESP32-<ver>-emulator-win64.zip` — emulatore desktop standalone per Windows x64 (`robot_emu.exe`).
- `SHA256SUMS.txt` — impronte SHA-256 per verificare ogni download.

```powershell
# Windows: collega Sparky via USB-C nella cartella estratta del Firmware Kit
.\flash.bat
# oppure in PowerShell specificando la porta:
.\flash.ps1 -Port COM3
```

```bash
# Linux / macOS
chmod +x flash.sh && ./flash.sh /dev/ttyACM0
```

### 2. Compilazione da sorgenti (PlatformIO)

```powershell
git clone https://github.com/marcoand75/Sparky-ESP32.git
cd Sparky-ESP32\sparky-amoled
pio run -e sparky_amoled
pio run -e sparky_amoled -t upload --upload-port <COM_PORT>
pio device monitor --port <COM_PORT> --baud 115200
```

Per generare in locale tutti gli artefatti di rilascio (`dist/` e `release/`):

```powershell
pwsh tools\build_release.ps1 -BuildEmulator
```

Per compilare l'emulatore desktop con MinGW-w64 e auto-download di `raylib` 6.2:

```powershell
pwsh sparky-amoled\tools\emu_build.ps1 -FetchRaylib
```

---

## Hardware e toolchain

- **Scheda:** Waveshare ESP32-S3-Touch-AMOLED-1.8 V2 (ESP32-S3 N16R8: 16 MB Flash, 8 MB PSRAM OPI)
- **Display & Touch:** SH8601/CO5300 AMOLED 368×448 QSPI @ 80 MHz · CST816S/CST820 I²C
- **Audio, IMU, Alimentazione:** Codec ES8311 + microfono singolo I²S 16 kHz, IMU QMI8658, PMU AXP2101, RTC PCF85063A, microSD 1-bit
- **Framework:** PlatformIO `espressif32@8.0.0` (`arduino`, C++17), ESP-SR, ArduinoJson 7, Arduino_GFX, NimBLE-Arduino, WebSockets, Peanut-GB, `raylib` 6.2 (solo emulatore).

Dettagli completi dei pin in [`docs/2-Hardware.md`](docs/2-Hardware.md) e [`sparky-amoled/Config.h`](sparky-amoled/Config.h).

---

## Struttura del repository

```text
Sparky-ESP32/
├── VERSION                         # Versione SemVer canonica (es. 1.2.0)
├── CHANGELOG.md                    # Storico modifiche (Keep a Changelog)
├── LICENSE                         # Licenza MIT
├── THIRD-PARTY-NOTICES.txt         # Attribuzioni e licenze di terze parti
├── CONTRIBUTING.md                 # Guida per contribuire (IT/EN)
├── CODE_OF_CONDUCT.md              # Codice di condotta (Contributor Covenant 2.1)
├── SECURITY.md                     # Politica di sicurezza e segnalazioni
├── sparky-amoled/                  # Firmware ESP32-S3 (PlatformIO) + emulator/
│   ├── src/                        # Codice C++, face engine, apps (CSI Radar), web/assets/
│   └── emulator/                   # Emulatore desktop Windows (raylib)
├── docs/                           # Documentazione tecnica completa (12+ guide & specs)
├── site/                           # Sito GitHub Pages (SITE_STANDARD v2.1)
├── tools/                          # Script flash USB, release packager, capture & check_site.py
└── tests/                          # Test offline (consistenza repo, sintassi Web UI & i18n)
```

---

## Verifica e test

```powershell
# Verifiche offline (eseguite anche in GitHub Actions CI)
py tests/test_repo_consistency.py
node tests/test_web_assets.mjs
py tools/check_site.py --config site.config.json

# Smoke test su hardware fisico connesso in LAN
py tools/boot_test.py 3 10
py tools/api_sweep.py <SPARKY_IP>
```

---

## Documentazione

- Indice completo: [`docs/README.md`](docs/README.md)
- Architettura & ciclo frame: [`docs/1-Architettura.md`](docs/1-Architettura.md)
- API HTTP (`122` handler su `98` URI + WebSocket `:81`): [`docs/5-API-HTTP.md`](docs/5-API-HTTP.md)
- Sparky-CSI Radar Spec: [`docs/sparky_csi_radar_spec.md`](docs/sparky_csi_radar_spec.md)
- Assistente vocale locale offline: [`docs/10-Sintesi-vocale-locale.md`](docs/10-Sintesi-vocale-locale.md)
- Processo di rilascio: [`docs/RELEASE.md`](docs/RELEASE.md) e [`docs/RELEASE_NOTES/1.2.0.md`](docs/RELEASE_NOTES/1.2.0.md)

---

## Licenza, attribuzioni e autore

- **Autore / Author:** **Marco Andreacchio** ([@marcoand75](https://github.com/marcoand75)) · [marcoand75.github.io](https://marcoand75.github.io/) · `marcoand75@gmail.com`
- **Licenza:** [MIT License](LICENSE) — Copyright © 2026 Marco Andreacchio (marcoand75)
- **Terze parti:** tutte le librerie open-source integrate e le relative licenze sono elencate in [`THIRD-PARTY-NOTICES.txt`](THIRD-PARTY-NOTICES.txt).

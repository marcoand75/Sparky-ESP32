# Sparky-ESP32

[Italiano](README.md) · [English](README.en.md)

[![Release](https://img.shields.io/github/v/release/marcoand75/Sparky-ESP32?style=flat-square&color=00875a)](https://github.com/marcoand75/Sparky-ESP32/releases/latest)
[![CI](https://img.shields.io/github/actions/workflow/status/marcoand75/Sparky-ESP32/ci.yml?branch=main&style=flat-square&label=CI)](https://github.com/marcoand75/Sparky-ESP32/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue?style=flat-square)](LICENSE)
[![Platform](https://img.shields.io/badge/ESP32--S3-AMOLED%20368%C3%97448-0ea5e9?style=flat-square)](#hardware--toolchain)
[![Website](https://img.shields.io/badge/docs-marcoand75.github.io-7c3aed?style=flat-square)](https://marcoand75.github.io/Sparky-ESP32/)

**Open-source ESP32-S3 desk robot with a 368×448 AMOLED touchscreen, reactive vector face, local/cloud voice assistant, multi-floor Sparky-CSI Radar, and a local web console served directly from the device with zero mandatory cloud dependency.**

Created by **[Marco Andreacchio](https://marcoand75.github.io/)** ([@marcoand75](https://github.com/marcoand75)) · **[Project Website & Downloads](https://marcoand75.github.io/Sparky-ESP32/)** · **[Latest Release](https://github.com/marcoand75/Sparky-ESP32/releases/latest)**

---

## Key Features

- **Reactive Vector Face (56 expressions, 49 acts, 6 moods):** 80 MHz QSPI rendering via PSRAM, autonomous IMU/sound/touch reactions, and speech-synchronized text balloons.
- **14 Built-in AMOLED Apps:** Launcher, SD MP3 player, Photo Gallery, Game Boy emulator (`Peanut-GB` + `minigb_apu`), RSS News, MJPEG Camera Stream, Info, Settings, AI Assistant, Global Diagnostics, Network Tools, BLE Scanner, **Sparky-CSI Radar**, and Wi-Fi Setup.
- **Sparky-CSI Radar (App #14):** multi-floor Wi-Fi CSI RF sensing (`SOL` / `P1` / `PT`) with motion/presence detection and breathing rate estimation (4th-order Butterworth + 512-pt FFT), 3-screen AMOLED touch UI, and live WebSocket dashboard (`/radar`, port `:81`).
- **Offline or Cloud Voice Assistant:** push-to-talk (PTT), *"Hi ESP"* wake word, LLM chat & TTS via **[AiLocalVoiceServer](https://github.com/marcoand75/AiLocalVoiceServer)** with **mDNS auto-discovery (`_ailocalvoice._tcp`)**, OpenAI-compatible servers, or Google Gemini.
- **On-device Web Console:** compile-time Gzip + `ETag` (`304`) static delivery, live remote control (`/control`), Brain inspector, SD file manager, interactive HTTP API console, **1-click Settings Quick Profiles** (*Desk*, *Quiet*, *Eco*, *Night*), and **client-side GitHub Release update checker** under *About*.
- **Full IT / EN Bilingual UI:** independent device (`lang`) and web UI (`webLang` + native `/radar` switch) localization at zero extra internal heap cost.
- **Windows Desktop Emulator (`robot_emu.exe`):** compiles the real firmware UI against `raylib` 6.2 stubs with virtual SD/LittleFS and automated `--script` frame capture.

---

## Download & Quick Start

> **Firmware updates via USB:** Sparky's single-slot 6 MB `app0` partition table disables wireless OTA. The Web UI checks **GitHub Releases** automatically (**About → GitHub Updates**) and provides release notes, direct binary links, and USB flash guidance.

### 1. Prebuilt Release Packages (Recommended)

Download from **[GitHub Releases](https://github.com/marcoand75/Sparky-ESP32/releases/latest)**:

- `Sparky-ESP32-<ver>-firmware-kit.zip` — unified `-merged.bin` (`0x0`), individual `bootloader.bin` / `partitions.bin` / `firmware.bin`, interactive `flash.bat` / `flash.ps1` / `flash.sh` scripts, and `THIRD-PARTY-NOTICES.txt`.
- `Sparky-ESP32-<ver>-emulator-win64.zip` — standalone Windows x64 desktop emulator (`robot_emu.exe`).
- `SHA256SUMS.txt` — cryptographic SHA-256 verification checksums.

```powershell
# Windows: connect Sparky via USB-C inside the extracted Firmware Kit folder
.\flash.bat
# or specify a port in PowerShell:
.\flash.ps1 -Port COM3
```

```bash
# Linux / macOS
chmod +x flash.sh && ./flash.sh /dev/ttyACM0
```

### 2. Build from Source (PlatformIO)

```powershell
git clone https://github.com/marcoand75/Sparky-ESP32.git
cd Sparky-ESP32\sparky-amoled
pio run -e sparky_amoled
pio run -e sparky_amoled -t upload --upload-port <COM_PORT>
pio device monitor --port <COM_PORT> --baud 115200
```

Build full local release bundles (`dist/` & `release/`) or the Windows emulator:

```powershell
pwsh tools\build_release.ps1 -BuildEmulator
pwsh sparky-amoled\tools\emu_build.ps1 -FetchRaylib
```

---

## Hardware & Toolchain

- **Board:** Waveshare ESP32-S3-Touch-AMOLED-1.8 V2 (ESP32-S3 N16R8: 16 MB Flash, 8 MB OPI PSRAM)
- **Display & Touch:** CO5300/SH8601 368×448 QSPI AMOLED @ 80 MHz · CST816S/CST820 I²C touch
- **Audio, IMU & Power:** ES8311 DAC/ADC + single I²S 16 kHz mic, QMI8658 IMU, AXP2101 PMU, PCF85063A RTC, 1-bit microSD
- **Stack:** PlatformIO `espressif32@8.0.0` (Arduino, C++17), ESP-SR, ArduinoJson 7, Arduino_GFX, NimBLE-Arduino, WebSockets, Peanut-GB, `raylib` 6.2 (desktop emulator only).

---

## Verification & Offline Tests

```powershell
py tests/test_repo_consistency.py
node tests/test_web_assets.mjs
py tools/check_site.py --config site.config.json

# Physical device smoke tests over LAN
py tools/boot_test.py 3 10
py tools/api_sweep.py <SPARKY_IP>
```

---

## Documentation

- Complete index: [`docs/README.md`](docs/README.md) (Italian technical docs + English site pages at `https://marcoand75.github.io/Sparky-ESP32/`)
- HTTP API (`122` route handlers across `98` URIs + WebSocket `:81`): [`docs/5-API-HTTP.md`](docs/5-API-HTTP.md)
- Sparky-CSI Radar Specification: [`docs/sparky_csi_radar_spec.md`](docs/sparky_csi_radar_spec.md)
- Release workflow & notes: [`docs/RELEASE.md`](docs/RELEASE.md) & [`docs/RELEASE_NOTES/1.2.0.md`](docs/RELEASE_NOTES/1.2.0.md)

---

## Author, License & Attributions

- **Author:** **Marco Andreacchio** ([@marcoand75](https://github.com/marcoand75)) · [marcoand75.github.io](https://marcoand75.github.io/) · `marcoand75@gmail.com`
- **License:** [MIT License](LICENSE) — Copyright © 2026 Marco Andreacchio (marcoand75)
- **Third-Party Components:** full attributions and upstream licenses are documented in [`THIRD-PARTY-NOTICES.txt`](THIRD-PARTY-NOTICES.txt).

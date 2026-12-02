# Sparky-ESP32 — the desktop robot

[![CI](https://github.com/marcoand75/Sparky-ESP32/actions/workflows/pages.yml/badge.svg)](https://github.com/marcoand75/Sparky-ESP32/actions/workflows/pages.yml)
[![Release](https://img.shields.io/github/v/release/marcoand75/Sparky-ESP32?label=release)](https://github.com/marcoand75/Sparky-ESP32/releases/latest)
[![License](https://img.shields.io/github/license/marcoand75/Sparky-ESP32)](https://github.com/marcoand75/Sparky-ESP32/blob/main/LICENSE)
[![ESP32-S3](https://img.shields.io/badge/ESP32--S3-512BD4)](https://www.espressif.com/en/products/socs/esp32-s3)

A small desktop companion built on an **ESP32-S3** with a round AMOLED touch screen: it has a
face that changes expression, a voice assistant, a push-to-talk, music from the SD, a photo
gallery, RSS news, a BLE scanner and a full web interface served by the robot itself.

Everything runs on the device: the firmware is the product, the web page is just a remote
control. No cloud is required (the assistant can use a local OpenAI-compatible server or
Gemini).

> **Italian version:** [`README.md`](README.md) · **Website:** [marcoand75.github.io/Sparky-ESP32](https://marcoand75.github.io/Sparky-ESP32/) · **Docs:** [`docs/`](docs/) · **Firmware and checksums:** [release v1.1.0](https://github.com/marcoand75/Sparky-ESP32/releases/tag/v1.1.0)

<p align="center">
  <img src="site/img/device-face.png" alt="The robot face on the AMOLED display" width="300">
</p>

## Features

### The face

- **56 expressions** organised in a transition graph: the face does not "jump" from one state
  to another, it gets there through the transitions of the firmware.
- Blinking, gaze, small ambient life motions (hearts, tears, sighs, stars) and complete acts
  (yes, no, scanning, sneeze, eye roll, peek).
- Speech balloon with typewriter text to write and page through, plus a notification queue.
- The face engine (`FaceEngine`) is the firmware's own one: the site in `site/` is a faithful
  port of it, so the homepage shows the real eye shapes and the real motions of the robot.

### Assistant and voice

- **Gemini** or any **OpenAI-compatible** server (local or remote): chat, STT, TTS and voice
  chat.
- **Local voice server**: [AiLocalVoiceServer](https://github.com/marcoand75/AiLocalVoiceServer)
  — self-hosted, Android capable: chat, STT and TTS **offline, no subscription**
  ([guide](docs/10-Sintesi-vocale-locale.md)).
- **Automatic discovery (mDNS)**: the robot finds the voice server on the network on its
  own (`_ailocalvoice._tcp`); the saved profiles come first, the discovered server takes
  over when they do not answer.
- Multiple profiles with personality, memory and skills ("Bruce" is the robot's local profile).
- Push-to-talk on the glass with a configurable maximum duration and an on-screen indicator.
- Glass language and web language are independent: Italian and English.

### Audio, media and entertainment

- **MP3/WAV** player from the SD with cover art and controls, I2S codec, volume, 16 kHz mono
  decode.
- **Photo gallery** from the filesystem, **RSS news** cached on the SD, **Game Boy emulator**
  with saves on LittleFS.
- Video and audio streaming from the device to the network (MJPEG and PCM).

### The apps on the glass

Launcher, Info, Wi-Fi, Settings, network tools, BLE scanner, Music, Gallery, News, Streaming,
Diagnostics, Game Boy emulator and the assistant: all on the display, all controllable from the
browser too.

### Connectivity, API and streaming

- **Wi-Fi**: networks saved on the SD, forced join, automatic radio shutdown, timeout and
  reconnection with exponential backoff.
- **BLE**: advertise, scan, GATT (`FFE0`/`FFE1`), off by default.
- **113 HTTP routes** on the ESP32 (info, net, Wi-Fi, apps, screen, input, config, settings,
  notifications, media, assistant, voice, streaming, file system, BLE, face, push notifications).
- Video stream from the device and push notifications over the API.

### Energy and battery

- Idle dimming, real **display-off** of the AMOLED panel, Wi-Fi radio shutdown, CPU at 80 MHz,
  battery ETA learned from the real discharge.

### Notifications

A notification queue on the balloon with categories (Wi-Fi, battery, errors, info), optional TTS
and a dedicated API (`/api/notify`).

### Web UI and documentation site

- **Web interface served by the robot**: no build step, a shell and one file per tab, with a
  Swagger-like API page.
- **Static documentation site** in [`site/`](site/): bilingual IT/EN, with the port of the
  firmware face, the architecture diagrams and the synthesis of the technical documents.
- The screenshots of the site open **enlarged in a lightbox**: bilingual captions, keyboard
  navigation (`←`/`→`, `Esc`) and a click-to-100% toggle on the image itself.
- Extended technical documentation in [`docs/`](docs/README.md).

## Gallery

### The device

| | |
|---|---|
| ![Device launcher](site/img/dev-launcher.png) <br> The launcher on the glass: MP3, Photo, Game Boy, News, Camera. | ![Assistant on the device](site/img/dev-assistant.png) <br> The assistant on the glass: profile, microphone and Gemini engine. |
| ![The Bruce profile](site/img/dev-bruce.png) <br> "Bruce", the robot's local intelligence. | ![Music player](site/img/dev-music.png) <br> The MP3 player with cover art and progress. |
| ![Photo gallery](site/img/dev-gallery.png) <br> The gallery of the photos on the SD. | ![RSS news](site/img/dev-news.png) <br> The RSS news cached on the SD. |
| ![Game Boy emulator](site/img/dev-gbc.png) <br> The Game Boy emulator with the ROMs. | ![BLE scanner](site/img/dev-ble.png) <br> The BLE scanner with the RSSI of the devices. |
| ![Settings](site/img/dev-settings.png) <br> The settings: volume, brightness, timeout, PTT. | ![Wi-Fi](site/img/dev-wifi.png) <br> The Wi-Fi page: saved networks and forced join. |

### The web interface

| | |
|---|---|
| ![Device information](site/img/web-info.png) <br> The Info page: state, network, levels, memory. | ![Statistics](site/img/web-statistiche.png) <br> The statistics: CPU, RAM, storage, temperatures. |
| ![HTTP API](site/img/web-api.png) <br> The API page: every endpoint, with a "Try it" button. | ![The brain of the robot](site/img/web-brain.png) <br> The "brain": personality, memory and skills. |
| ![Assistant conversation](site/img/web-conversazione-assistente.png) <br> The conversation with the assistant and its answers. | ![Chat](site/img/web-conversazione-chat.png) <br> The chat log, read-only. |
| ![Notifications](site/img/web-conversazione-notifiche.png) <br> The push notifications, with optional TTS. | ![Streaming and cameras](site/img/web-streaming-telecamere.png) <br> Video streaming and IP cameras. |
| ![Audio library](site/img/web-media-mp3.png) <br> The audio library with size and duration of the files. | ![Device files](site/img/web-file.png) <br> The file system of the device, browsable from the browser. |

## Hardware

| | |
|---|---|
| ![The board](site/img/device-board.webp) <br> The board with the called-out components. | ![Pinout](site/img/board-details.webp) <br> The full pinout of the board. |

- Waveshare **ESP32-S3-Touch-AMOLED-1.8 V2** (ESP32-S3-WROOM-1-N16R16VA: 16 MB flash,
  8 MB PSRAM).
- AXP2101 PMU, QMI8658 IMU, CST816S touch, ES8311 codec, CO5300 AMOLED (368×448).
- A micro SD card (config, music, photos, logs) and a small speaker.

## Usage

### Build and flash

Requirements: **PlatformIO** (Core CLI or the IDE extension) and a USB cable.

```bash
cd sparky-amoled
pio run -e sparky_amoled                                     # build
pio run -e sparky_amoled -t upload --upload-port COM10        # flash (Windows)
# on Linux/macOS: --upload-port /dev/ttyACM0
```

The firmware is `sparky-amoled/.pio/build/sparky_amoled/firmware.bin`.

### First boot

The robot creates `/sparky` on the SD with `system.json`, `wifi.json` and `feeds.json`. Wi-Fi can
be configured from the glass (Wi-Fi page) or the web; the assistant key is entered in the web
(Assistant tab) or the glass.

### Configuration

- Glass: **Settings** (volume, brightness, voice, power saving, status bar, language,
  notifications) and **Wi-Fi**.
- Web: `http://<robot-ip>/` — the same settings plus the API page.
- Files on the SD: `/sparky/system.json` (settings), `/sparky/wifi.json` (networks),
  `/sparky/feeds.json` (news), `/sparky/music` (audio), `/sparky/photos`.

### Daily use

1. Power the robot on and join its network.
2. On the glass pick an app (music, photos, news, Game Boy, streaming) or hold the button for
   push-to-talk and talk to the assistant.
3. From the browser open `http://<robot-ip>/` for the full remote control, the API page and the
   statistics.

### Working on the site

The site in `site/` is static and has no build step:

```bash
python3 -m http.server 8765 --directory site     # Linux/macOS
py -m http.server 8765 --directory site           # Windows
```

The repository statistics (commits, files, lines of code) are regenerated with
`pwsh tools/site_update.ps1`, which writes the real values directly into the HTML; the
conformance check against site standard v2.0.0 runs with `py tools/check_site.py` (it must
finish with 0 errors and 0 warnings).

The full update procedure is described in [`docs/SITE-UPDATE.md`](docs/SITE-UPDATE.md),
in [`SITE_GOVERNANCE.md`](SITE_GOVERNANCE.md), and in [`docs/SITE-PROFILE.md`](docs/SITE-PROFILE.md);
the standard in force is [`docs/SITE-STANDARD.md`](docs/SITE-STANDARD.md).

## Documentation

The full technical documentation is in [`docs/`](docs/README.md):

1. [Architecture](docs/1-Architettura.md)
2. [Hardware](docs/2-Hardware.md)
3. [Build and flash](docs/3-Compilazione-e-flash.md)
4. [Development standards](docs/4-Standard-di-sviluppo.md)
5. [HTTP API](docs/5-API-HTTP.md)
6. [Network](docs/6-Rete.md)
7. [Testing](docs/7-Testing.md)
8. [Limits and open work](docs/8-Limiti-e-aperto.md)
9. [Languages](docs/9-Lingua.md)
10. [The local voice server](docs/10-Sintesi-vocale-locale.md)

The same documentation is synthesised, in Italian and English, on the
[Firmware documentation](site/docs.html) page of the site.

## OTA

OTA is **not active** on this board: the partition table has a single 6 MB application slot
(`app0`) plus the SPIFFS/model partitions, so there is no second slot to write the new image
while the old one runs. See [docs/8](docs/8-Limiti-e-aperto.md#ota) for the layout that would
enable it. Updates are flashed over USB.

## License

MIT — see [LICENSE](LICENSE). The firmware and the web UI are original work; third-party
libraries keep their own licenses (Arduino-GFX, NimBLE, ArduinoJson, ESP32-audioI2S,
Chart.js, the Game Boy emulator).

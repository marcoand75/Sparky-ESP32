# Sparky-ESP32 — the desktop robot

A small desktop companion built on an **ESP32-S3** with a round AMOLED touch screen: it
has a face that changes expression, a voice assistant, a push-to-talk, music from the SD,
a photo gallery, RSS news, a BLE scanner and a full web interface served by the robot
itself.

Everything runs on the device: the firmware is the product, the web page is just a
remote control. No cloud is required (the assistant can use a local OpenAI-compatible
server or Gemini).

## Features

- **Face**: 56 expressions, blinking, gaze, ambient life (hearts, tears), acts and a
  speech balloon with typewriter text and pages.
- **Assistant**: Gemini or any OpenAI-compatible server (chat, STT, TTS, voice chat),
  push-to-talk on the glass, multi-profile configuration.
- **Audio**: MP3/WAV player from the SD, I2S codec, volume, 16 kHz mono decode.
- **Screens**: info, Wi-Fi, settings, network tools, BLE scanner, music, gallery, news,
  stream, diagnostics, Game Boy emulator.
- **Connectivity**: Wi-Fi (saved networks, forced join, radio-off timeout), BLE
  (advertise/scan/GATT), HTTP API, MJPEG stream.
- **Power saving**: idle dim, screen off with real panel display-off, Wi-Fi radio off,
  CPU 80 MHz, battery ETA learned from the real discharge.
- **Notifications**: a queue on the balloon with categories (Wi-Fi, battery, errors,
  info), optional TTS, and an HTTP API (`/api/notify`).
- **Languages**: Italian and English, independent for the glass and the web.
- **Web UI**: no build step, served from the device (shell + one file per tab), with a
  Swagger-like API page.

## Hardware

- Waveshare **ESP32-S3-Touch-AMOLED-1.8 V2** (ESP32-S3-WROOM-1-N16R16VA: 16 MB flash,
  8 MB PSRAM).
- AXP2101 PMU, QMI8658 IMU, CST816S touch, ES8311 codec, CO5300 AMOLED (368×448).
- A micro SD card (config, music, photos, logs) and a small speaker.

## Build and flash

Requirements: **PlatformIO** (Core CLI or the IDE extension) and a USB cable.

```bash
cd sparky-amoled
pio run -e sparky_amoled              # build
pio run -e sparky_amoled -t upload --upload-port COM10   # flash (Windows)
# on Linux/macOS: --upload-port /dev/ttyACM0
```

The firmware is `sparky-amoled/.pio/build/sparky_amoled/firmware.bin`.

First boot: the robot creates `/sparky` on the SD with `system.json`, `wifi.json`,
`feeds.json`. Wi-Fi can be configured from the glass (Wi-Fi page) or the web; the
assistant key is entered in the web (Assistant tab) or the glass.

## Configuration

- Glass: **Settings** (volume, brightness, voice, power saving, status bar, language,
  notifications) and **Wi-Fi**.
- Web: `http://<robot-ip>/` — the same settings plus the API page.
- Files on the SD: `/sparky/system.json` (settings), `/sparky/wifi.json` (networks),
  `/sparky/feeds.json` (news), `/sparky/music` (audio), `/sparky/photos`.

## Documentation

The full documentation is in [`docs/`](docs/README.md):

1. [Architecture](docs/1-Architettura.md)
2. [Hardware](docs/2-Hardware.md)
3. [Build and flash](docs/3-Compilazione-e-flash.md)
4. [Development standards](docs/4-Standard-di-sviluppo.md)
5. [HTTP API](docs/5-API-HTTP.md)
6. [Network](docs/6-Rete.md)
7. [Testing](docs/7-Testing.md)
8. [Limits and open work](docs/8-Limiti-e-aperto.md)
9. [Languages](docs/9-Lingua.md)

## OTA

OTA is **not active** on this board: the partition table has a single 6 MB application
slot (`app0`) plus the SPIFFS/model partitions, so there is no second slot to write the
new image while the old one runs. See [docs/8](docs/8-Limiti-e-aperto.md#ota) for the
layout that would enable it. Updates are flashed over USB.

## License

MIT — see [LICENSE](LICENSE). The firmware and the web UI are original work; third-party
libraries keep their own licenses (Arduino-GFX, NimBLE, ArduinoJson, ESP32-audioI2S,
Chart.js, the Game Boy emulator).
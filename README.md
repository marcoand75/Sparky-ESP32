# Sparky-ESP32 — il robot da scrivania

[![CI](https://github.com/marcoand75/Sparky-ESP32/actions/workflows/pages.yml/badge.svg)](https://github.com/marcoand75/Sparky-ESP32/actions/workflows/pages.yml)
[![Release](https://img.shields.io/github/v/release/marcoand75/Sparky-ESP32?label=release)](https://github.com/marcoand75/Sparky-ESP32/releases/latest)
[![License](https://img.shields.io/github/license/marcoand75/Sparky-ESP32)](https://github.com/marcoand75/Sparky-ESP32/blob/main/LICENSE)
[![ESP32-S3](https://img.shields.io/badge/ESP32--S3-512BD4)](https://www.espressif.com/en/products/socs/esp32-s3)

Un piccolo companion da scrivania costruito su un **ESP32-S3** con touch AMOLED rotondo: ha un
viso che cambia espressione, un assistente vocale, il push-to-talk, la musica dall'SD, una
galleria foto, le notizie RSS, uno scanner BLE e un'interfaccia web completa servita dal
robot stesso.

Tutto gira sul dispositivo: il firmware è il prodotto, la pagina web è solo un telecomando.
Nessun cloud obbligatorio (l'assistente può usare un server OpenAI-compatible locale oppure
Gemini).

> **Versione inglese:** [`README.en.md`](README.en.md) · **Sito web:** [marcoand75.github.io/Sparky-ESP32](https://marcoand75.github.io/Sparky-ESP32/) · **Documenti:** [`docs/`](docs/) · **Firmware e checksum:** [release v1.1.0](https://github.com/marcoand75/Sparky-ESP32/releases/tag/v1.1.0)

<p align="center">
  <img src="site/img/device-face.png" alt="Il viso del robot sul display AMOLED" width="300">
</p>

## Funzionalità

### Il viso

- **56 espressioni** organizzate in un grafo di transizioni: il viso non "salta" da uno stato
  all'altro, ci arriva percorrendo le transizioni del firmware.
- Blinking, sguardo, micro-movimenti di vita ambientale (cuori, lacrime, sospiri, stelle) e
  atti completi (sì, no, scansione, starnuto, rotazione degli occhi, nascondino).
- Fumetto con testo a macchina da scrivere e da sfogliare, con code di notifiche.
- Il motore del viso (`FaceEngine`) è lo stesso del firmware: il sito in `site/` ne fa un port
  fedele, quindi la homepage mostra le vere forme d'occhio e le vere mosse del robot.

### Assistente e voce

- **Gemini** o qualunque server **OpenAI-compatible** (locale o remoto): chat, STT, TTS e
  voice chat.
- **Server vocale locale**: [AiLocalVoiceServer](https://github.com/marcoand75/AiLocalVoiceServer)
  — self-hosted, anche su Android: chat, STT e TTS **offline, senza abbonamenti**
  ([guida](docs/10-Sintesi-vocale-locale.md)).
- **Scoperta automatica (mDNS)**: il robot trova da solo il server voce sulla rete
  (`_ailocalvoiceserver._tcp`); i profili salvati hanno la precedenza, il server scoperto
  subentra quando non rispondono.
- Profili multipli con personalità, memoria e skill ("Bruce" è il profilo locale del robot).
- Push-to-talk sul vetro con durata massima configurabile e segnalazione sullo schermo.
- Lingue del vetro e del web indipendenti: italiano e inglese.

### Audio, media e intrattenimento

- Player **MP3/WAV** dall'SD con copertina e controlli, codec I2S, volume, decode 16 kHz mono.
- **Galleria foto** dal filesystem, **notizie RSS** con cache su SD, **emulatore Game Boy**
  con salvataggi su LittleFS.
- Streaming video e audio dal dispositivo verso la rete (MJPEG e PCM).

### Le app sul vetro

Launcher, Informazioni, Wi-Fi, Impostazioni, Strumenti di rete, Scanner BLE, Musica, Galleria,
Notizie, Streaming, Diagnostica, Emulatore Game Boy e l'assistente: tutto sul display, tutto
controllabile anche dal browser.

### Connettività, API e streaming

- **Wi-Fi**: reti salvate su SD, join forzato a una rete, disattivazione automatica della radio,
  timeout e riconnessione con backoff esponenziale.
- **BLE**: advertise, scansione, GATT (`FFE0`/`FFE1`), disattivato di default.
- **113 route HTTP** sull'ESP32 (info, rete, Wi-Fi, app, schermo, input, config, settings,
  notifiche, media, assistente, voice, streaming, file system, BLE, viso, notifiche push).
- Stream video dal dispositivo e notifiche push via API.

### Energia e batteria

- Dimer per inattività, **display-off reale** del pannello AMOLED, disattivazione della radio
  Wi-Fi, CPU a 80 MHz, stima dell'autonomia (ETA) imparata dalla discesa reale della batteria.

### Notifiche

Coda di notifiche sul fumetto con categorie (Wi-Fi, batteria, errori, info), lettura opzionale
con TTS e API dedicata (`/api/notify`).

### Web UI e sito di documentazione

- **Interfaccia web servita dal robot**: nessun build step, una shell e un file per ogni scheda,
  con pagina API in stile Swagger.
- **Sito di documentazione statico** in [`site/`](site/): bilingue IT/EN, con il port del viso
  del firmware, i diagrammi dell'architettura e la sintesi dei documenti tecnici.
- Le schermate del sito si aprono **ingrandite in un lightbox**: didascalia bilingue, navigazione
  da tastiera (`←`/`→`, `Esc`) e passaggio al 100% con un clic sull'immagine.
- Documentazione tecnica estesa in [`docs/`](docs/README.md).

## Galleria

### Il dispositivo

| | |
|---|---|
| ![Launcher del dispositivo](site/img/dev-launcher.png) <br> Il launcher sul vetro: MP3, Photo, Game Boy, News, Camera. | ![Assistente sul dispositivo](site/img/dev-assistant.png) <br> L'assistente sul vetro: profilo, microfono e motore Gemini. |
| ![Il profilo Bruce](site/img/dev-bruce.png) <br> "Bruce", l'intelligenza locale del robot. | ![Player musicale](site/img/dev-music.png) <br> Il player MP3 con copertina e progressione. |
| ![Galleria foto](site/img/dev-gallery.png) <br> La galleria delle foto sulla SD. | ![Notizie RSS](site/img/dev-news.png) <br> Le notizie RSS con cache su SD. |
| ![Emulatore Game Boy](site/img/dev-gbc.png) <br> L'emulatore Game Boy con le ROM. | ![Scanner BLE](site/img/dev-ble.png) <br> Lo scanner BLE con RSSI dei dispositivi. |
| ![Impostazioni](site/img/dev-settings.png) <br> Le impostazioni: volume, luminosità, timeout, PTT. | ![Wi-Fi](site/img/dev-wifi.png) <br> La pagina Wi-Fi: reti salvate e join forzato. |

### L'interfaccia web

| | |
|---|---|
| ![Informazioni del dispositivo](site/img/web-info.png) <br> La pagina Info: stato, rete, livelli, memoria. | ![Statistiche](site/img/web-statistiche.png) <br> Le statistiche: CPU, RAM, storage, temperature. |
| ![API HTTP](site/img/web-api.png) <br> La pagina API: tutti gli endpoint, con esecuzione "Prova". | ![Il cervello del robot](site/img/web-brain.png) <br> Il "cervello": personalità, memoria e skill. |
| ![Conversazione con l'assistente](site/img/web-conversazione-assistente.png) <br> La conversazione con l'assistente e le sue risposte. | ![Chat](site/img/web-conversazione-chat.png) <br> Il log della chat, in sola lettura. |
| ![Notifiche](site/img/web-conversazione-notifiche.png) <br> Le notifiche push, con TTS opzionale. | ![Streaming e telecamere](site/img/web-streaming-telecamere.png) <br> Streaming video e telecamere IP. |
| ![Libreria audio](site/img/web-media-mp3.png) <br> La libreria audio con dimensione e durata dei file. | ![File del dispositivo](site/img/web-file.png) <br> Il file system del dispositivo, navigabile dal browser. |

## Hardware

| | |
|---|---|
| ![La board](site/img/device-board.webp) <br> La board con i componenti chiamati. | ![Pinout](site/img/board-details.webp) <br> Il pinout completo della board. |

- Waveshare **ESP32-S3-Touch-AMOLED-1.8 V2** (ESP32-S3-WROOM-1-N16R16VA: 16 MB flash,
  8 MB PSRAM).
- AXP2101 PMU, QMI8658 IMU, CST816S touch, ES8311 codec, CO5300 AMOLED (368×448).
- Una micro SD (configurazione, musica, foto, log) e un piccolo altoparlante.

## Uso

### Compilare e flashare

Servono **PlatformIO** (Core CLI o l'estensione IDE) e un cavo USB.

```bash
cd sparky-amoled
pio run -e sparky_amoled                                     # build
pio run -e sparky_amoled -t upload --upload-port COM10        # flash (Windows)
# su Linux/macOS: --upload-port /dev/ttyACM0
```

Il firmware è `sparky-amoled/.pio/build/sparky_amoled/firmware.bin`.

### Primo avvio

Il robot crea `/sparky` sulla SD con `system.json`, `wifi.json` e `feeds.json`. Il Wi-Fi si
configura dal vetro (pagina Wi-Fi) o dal web; la chiave dell'assistente si inserisce dal web
(scheda Assistente) o dal vetro.

### Configurazione

- Dal vetro: **Impostazioni** (volume, luminosità, voce, risparmio energetico, barra di stato,
  lingua, notifiche) e **Wi-Fi**.
- Dal web: `http://<ip-del-robot>/` — le stesse impostazioni più la pagina API.
- Sulla SD: `/sparky/system.json` (impostazioni), `/sparky/wifi.json` (reti),
  `/sparky/feeds.json` (notizie), `/sparky/music` (audio), `/sparky/photos`.

### Uso quotidiano

1. Accendi il robot e collegati alla sua rete.
2. Dal vetro scegli l'app (musica, foto, notizie, Game Boy, streaming) oppure tieni premuto per
   il push-to-talk e parla con l'assistente.
3. Dal browser apri `http://<ip-del-robot>/` per il telecomando completo, la pagina API e le
   statistiche.

### Sviluppo del sito

Il sito in `site/` è statico e non ha build step:

```bash
python3 -m http.server 8765 --directory site     # Linux/macOS
py -m http.server 8765 --directory site           # Windows
```

Le statistiche del repository (commit, file, righe di codice) si rigenerano con
`pwsh tools/site_update.ps1`, che scrive i valori reali direttamente nell'HTML; il controllo
di conformità allo standard di sito v2.0.0 si esegue con `py tools/check_site.py` (deve
uscire con 0 errori e 0 avvisi).

La procedura completa di aggiornamento è descritta in [`docs/SITE-UPDATE.md`](docs/SITE-UPDATE.md),
in [`SITE_GOVERNANCE.md`](SITE_GOVERNANCE.md) e in [`docs/SITE-PROFILE.md`](docs/SITE-PROFILE.md);
lo standard applicato è in [`docs/SITE-STANDARD.md`](docs/SITE-STANDARD.md).

## Documentazione

La documentazione tecnica completa è in [`docs/`](docs/README.md):

1. [Architettura](docs/1-Architettura.md)
2. [Hardware](docs/2-Hardware.md)
3. [Compilazione e flash](docs/3-Compilazione-e-flash.md)
4. [Standard di sviluppo](docs/4-Standard-di-sviluppo.md)
5. [API HTTP](docs/5-API-HTTP.md)
6. [Rete](docs/6-Rete.md)
7. [Testing](docs/7-Testing.md)
8. [Limiti e lavoro aperto](docs/8-Limiti-e-aperto.md)
9. [Lingua](docs/9-Lingua.md)
10. [La sintesi vocale locale](docs/10-Sintesi-vocale-locale.md)

La stessa documentazione è sintetizzata, in italiano e inglese, nella pagina
[Documentazione firmware](site/docs.html) del sito.

## OTA

L'OTA **non è attivo** su questa board: la tabella delle partizioni ha un solo slot applicativo
da 6 MB (`app0`) oltre alle partizioni SPIFFS/modello, quindi non esiste uno slot secondario in
cui scrivere la nuova immagine mentre la vecchia gira. Vedi
[docs/8](docs/8-Limiti-e-aperto.md#ota) per il layout che lo abiliterebbe. Gli aggiornamenti
si flashano via USB.

## Licenza

MIT — vedi [LICENSE](LICENSE). Firmware e web UI sono lavoro originale; le librerie di terze
parti mantengono le proprie licenze (Arduino-GFX, NimBLE, ArduinoJson, ESP32-audioI2S,
Chart.js, l'emulatore Game Boy).

# Sparky — firmware `sparky-amoled`

Firmware per **Waveshare ESP32-S3-Touch-AMOLED-1.8 V2**: una faccia robotica espressiva
con display AMOLED, audio, rete, applicazioni e un emulatore Game Boy integrato.

La documentazione tecnica completa è in [`../docs/`](../docs/README.md).

## Hardware

| Componente | Modello / interfaccia |
|---|---|
| MCU | ESP32-S3 Xtensa LX7 dual-core, 240 MHz |
| Display | AMOLED 1,8" 368×448, controller CO5300, QSPI 80 MHz |
| Touch | **CST816S** (rilevato a runtime, fallback CST820), I²C 0x15 |
| Codec | ES8311 DAC + ADC, I²S + I²C 0x18 |
| Microfono | mono single-ended sull'ingresso I²S RX dell'ES8311 |
| IMU | QMI8658, I²C 0x6B |
| PMU | AXP2101, I²C 0x34 |
| RTC | PCF85063A, I²C 0x51 |
| Memoria | flash 16 MB, PSRAM OPI 8 MB |
| SD | microSD in SDMMC 1-bit |

La scheda non ha due microfoni ES7210 né un bus TDM: `AudioIo` usa TX stereo e RX mono
sull'ES8311.

### Pin principali

```c
// Display CO5300
LCD_CS=12, LCD_SCLK=11, LCD_SDIO0=4, LCD_SDIO1=5, LCD_SDIO2=6, LCD_SDIO3=7

// Touch CST816S/CST820
I2C_SDA=15, I2C_SCL=14, TOUCH_INT=21

// Audio ES8311
I2S_MCLK=16, I2S_BCLK=9, I2S_WS=45, I2S_DOUT=8, I2S_DIN=10, PA_EN=46

// SD
SD_CLK=2, SD_CMD=1, SD_D0=3

// BOOT
BOOT=0
```

## Funzionalità

- **Faccia espressiva**: 56 espressioni e 49 atti in 6 mood (Normal, Happy, Sad, Angry,
  Alert, Sleepy), rendering vettoriale e motion.
- **14 app** oltre alla faccia: launcher, musica, galleria, Game Boy, news, camera, info,
  impostazioni, assistente, diagnostica, strumenti di rete, scanner BLE, **CSI Radar** e Wi-Fi.
- **Web server e API**: interfaccia completa su porta 80, screenshot del display, input
  remoto, streaming MJPEG e gestione typed di Wi-Fi, feed, stream e impostazioni.
- **Audio**: microfono 16 kHz mono, player MP3, clip WAV, sintesi e chat REST.
- **Gemini/OpenAI-compatible**: profili, modelli e chiave API configurabili dalla pagina
  Assistente. Il WebSocket Gemini Live non è considerato affidabile sulla RAM frammentata
  di questa board; il PTT usa la catena REST `POST /v1/voice/chat`.
- **Emulatore Game Boy**: Peanut-GB integrato, ROM su SD e save su LittleFS.
- **Diagnostica**: stato heap/PSRAM, performance, PMU, file system, task e test di boot.

## Toolchain

Il firmware usa PlatformIO; non Arduino CLI e non un file `secrets.h` obbligatorio.

| Componente | Versione |
|---|---|
| PlatformIO | `espressif32@8.0.0` |
| Board | `waveshare_esp32_s3_touch_amoled_18` |
| Arduino-ESP32 package | `4.30312.261024` |
| Toolchain Xtensa | `14.2.0+20260121` |
| ArduinoJson | 7.4.x |
| PNGdec | 1.1.6 |
| JPEGDEC | 1.8.4 |
| NimBLE-Arduino | 2.5.2 |
| WebSockets | 2.7.3 |
| GFX Library | 1.6.9 |

## Build e upload

I comandi partono dalla directory `sparky-amoled`, dove si trova `platformio.ini`.

```powershell
pio run -e sparky_amoled
pio run -e sparky_amoled -t upload --upload-port <COM_PORT>
pio device monitor --port <COM_PORT> --baud 115200
```

Oppure usa `.\build.ps1 [-Upload] [-Monitor] [-Port <COM_PORT>]`.
`extra_script.py` genera `src/BuildVersion.h` (da `VERSION` + git hash) e cuoce
`src/web/assets/` compressi in Gzip dentro `src/web/WebAssets.h` e `data/radar/index.html.gz`.
La tabella partizioni è `partitions.csv`.

## Verifica

Dalla root del repository:

```powershell
# check offline (consistency, web UI JS, site check)
py tests/test_repo_consistency.py
node tests/test_web_assets.mjs
py tools/check_site.py --config site.config.json

# boot puliti, panic/ready verificati (opzionale SPARKY_PORT=COMx)
py tools\boot_test.py 3 10

# superficie HTTP e stato delle app (IP reale o env SPARKY_IP)
py tools\api_sweep.py <SPARKY_IP>

# screenshot BMP del display
py tools\shot.py launcher launcher
```

L'IP è DHCP. La pagina Informazioni, `/api/info` o il log seriale riportano l'indirizzo
corrente.

## Configurazione su SD

La configurazione canonica è divisa in quattro file:

| File | Contenuto |
|---|---|
| `/system.json` | volume, luminosità, voce, timeout, timer e switch |
| `/wifi.json` | reti salvate e ultima rete usata |
| `/feeds.json` | sorgenti news |
| `/streams.json` | stream camera con URL e credenziali |

Ogni gruppo viene scritto in `<file>.tmp` e poi rinominato; se il VFS FAT non supporta la
rinomina, il file temporaneo viene copiato sulla destinazione. I vecchi `/config.json` e
`/config.bin` vengono migrati e conservati come `.old`.

`GET /api/config` è un export read-only. `POST /api/config` è deliberatamente disabilitato
(HTTP 410): le scritture passano da `/api/settings`, `/api/wifi/*`, `/api/news/sources` e
`/api/streams/*`.

## Game Boy

1. Montare la SD FAT32.
2. Copiare le ROM `.gb`, `.gbc` o `.rom` in `/sparky/gbc`.
3. Aprire l'app dal launcher oppure:

```powershell
Invoke-RestMethod "http://<SPARKY_IP>/api/app/gbc?action=open" -Method Post
```

I save state sono scritti in `/sparky/gbc/<title>.sav` su LittleFS. I controlli touch
usano un D-pad laterale/centrale, A e B in basso, START e SELECT in alto. BOOT breve è A,
PWR breve è B; una pressione lunga di almeno 1 s torna alla home.

## Emulatore desktop

`emulator/` contiene una build desktop con Raylib che compila il codice reale del firmware
contro stub hardware (`robot_emu.exe`).

```powershell
pwsh sparky-amoled\tools\emu_build.ps1 -FetchRaylib
```

Richiede `g++` / `mingw32-make` (MinGW-w64) nel `PATH`: lo script scarica
automaticamente `raylib-6.2_win64_mingw-w64` nella cache locale e genera `robot_emu.exe`
(pacchettizzabile anche via `pwsh tools\build_release.ps1 -BuildEmulator`).

## Struttura

```text
sparky-amoled/
├── Config.h                  # pin, timing e soglie hardware
├── partitions.csv
├── platformio.ini
├── extra_script.py           # versione e asset web
├── src/
│   ├── app/                  # registro app, input e configurazione
│   ├── audio/                # codec, player, listener, wake word
│   ├── brain/                # sensori, comportamento e info
│   ├── core/                 # canvas e rendering
│   ├── emulator/             # Peanut-GB
│   ├── face/                 # espressioni, atti e transizioni
│   ├── hw/                   # display, touch, IMU, PMU, RTC
│   ├── net/                  # servizio rete
│   ├── ui/                   # pagine e controlli
│   ├── voice/                # chat e assistente
│   └── web/                  # server HTTP e asset
└── emulator/                 # build desktop Raylib
```

## Riferimenti

- [Architettura](../docs/1-Architettura.md)
- [Hardware](../docs/2-Hardware.md)
- [Compilazione e flash](../docs/3-Compilazione-e-flash.md)
- [Standard di sviluppo](../docs/4-Standard-di-sviluppo.md)
- [API HTTP](../docs/5-API-HTTP.md)
- [Rete](../docs/6-Rete.md)
- [Testing](../docs/7-Testing.md)
- [Limiti e lavoro aperto](../docs/8-Limiti-e-aperto.md)

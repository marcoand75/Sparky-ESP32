# 3. Compilazione, flash e configurazione

## 3.1 Toolchain

| Cosa | Dove |
|---|---|
| PlatformIO | `C:\Users\marco\.platformio\penv\Scripts\pio.exe` |
| Firmware | `E:\PWA\AIesp32\vocat-eyes-amoled` |
| Env | `vocat_amoled` (board `esp32-s3-devkitc-1`) |
| Framework | arduino-esp32 (core 3.x) |
| Librerie | `bblanchon/ArduinoJson@7.4.3`, `bitbank2/JPEGDEC@1.1.3`, `h2zero/NimBLE-Arduino@2.5.2` |
| Monitor | 115200, USB CDC |

**Il comando si lancia da `vocat-eyes-amoled`**: `platformio.ini` è lì, dalla root di
`AIesp32` non viene trovato.

```powershell
cd E:\PWA\AIesp32\vocat-eyes-amoled
& "C:\Users\marco\.platformio\penv\Scripts\pio.exe" run -e vocat_amoled
& "C:\Users\marco\.platformio\penv\Scripts\pio.exe" run -e vocat_amoled -t upload --upload-port COM10
```

Build di riferimento (2026-11-15): **RAM 45,4% (148.656 B), Flash 37,3% (2.346.786 B)**.

## 3.2 `Config.h`

`vocat-eyes-amoled/Config.h` (non in `src/`, incluso da `main.cpp` come `"../Config.h"`)
contiene **pin, frequenze e soglie**. Non va in `src/` perché è la "scheda", non il firmware.

Cosa contiene: display (QSPI 80 MHz, offset X 16), tocco (I2C 400 kHz, 0x15), audio (ES8311,
16 kHz), IMU, PMU, RTC, SD (1 bit), tasti (BOOT/PWR/EXIO4), frame (30 fps nominali, 33 ms),
soglie di tocco, comportamento, suoni, modello Gemini, `WEB_POLL_MS`.

## 3.3 Partizioni e `extra_script.py`

`partitions.csv` e `firmware.elf` sono **generati/patchati** da `extra_script.py`: il
risultato è fragile ma funzionante. `platformio.ini` viene riscritto da `pio pkg install`
(i commenti si perdono): **ripristinarlo da git** e integrare a mano.

`.gitignore` copre `src/BuildVersion.h` (riscritto a ogni build), `.locomotive/`, `data/`.

## 3.4 Flash e primo avvio

1. `pio run -t upload --upload-port COM10` (USB CDC, il reset lo fa esptool).
2. La prima volta: formattare la SD in FAT32, creare `/sparky/music`, `/sparky/photos`.
3. La config: `/config.json` in root (creato dal firmware al primo salvataggio) con sezioni
   `net`, `audio`, `display`, `assistant`, `apps`; la cache dei valori critici resta in NVS.

## 3.5 Il monitor seriale

```powershell
# 12 s di log (reset incluso)
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\serial_log.py log 12
# reset + log
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\serial_log.py reset 10
# un comando alla console
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\serial_log.py send "perf" 3
```

**Regola d'oro**: il seriale non deve mai bloccare il robot. Con la USB CDC la scrittura
aspetta che l'host legga: senza monitor il loop si fermava per 1,4–4 s (misurato). Per
questo `setup()` fa `Serial.setTxTimeoutMs(0)`: una scrittura non può più fermare il frame,
al massimo si perde una riga.

Comandi della console (`runCommand` in `main.cpp`):

| comando | effetto |
|---|---|
| `help` | l'elenco |
| `apps` | il registro (id, titolo, api, icona, hidden) |
| `keys` | lo standard dei tasti (nome → significato) |
| `key <nome>` | quale tasto risolve un nome ("next", "vol+", "back") |
| `mem` | heap interno/PSRAM liberi |
| `perf` | la riga delle prestazioni |
| `tasks` | i task con stack e CPU |
| `net` | diagnostica DNS/TLS/Gemini |
| `launcher` / `home` | apre/chiude |
| `info` | la pagina info |

## 3.6 Il file `data/` e il web

`platformio.ini` non ha `board_build.filesystem`, quindi **`data/` non viene flashato**.
La pagina però non è più dentro `WebService.cpp`: vive in `src/web/assets/` (shell, CSS,
nucleo, una scheda per file, il viso in `face/face.js`) e `extra_script.py` la cuoce a ogni
build in `src/web/WebAssets.h` (stringhe `PROGMEM` + tabella delle route). Chart.js resta
in `src/web/ChartJs.h` (`kChartJs`), servito su `/app/chart.umd.min.js`.
`data/app/chart.umd.min.js` è la sorgente da cui quel file è stato ricavato.

## 3.7 Aggiornare il device da remoto

Il web ha `/api/reboot` (riavvio) e `/api/fs/upload` (file sulla SD). Non c'è OTA: si
ricompila e si carica via USB.

## 3.8 Commit

```powershell
cd E:\PWA\AIesp32
git add vocat-eyes-amoled/src
git -c user.name=marco -c user.email=marco@local commit -m "tipo(scope): soggetto" -m "corpo: cosa e perché, con le misure"
```

Stile: `fix(ui): …`, `perf(net): …`, `docs: …`. Il corpo dice **cosa** e **perché**, con i
numeri quando c'è una misura (es. "push 27 → 21 ms").
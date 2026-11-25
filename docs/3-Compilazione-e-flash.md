# 3. Compilazione, flash e configurazione

## 3.1 Toolchain

| Cosa | Dove / versione |
|---|---|
| PlatformIO | `C:\Users\marco\.platformio\penv\Scripts\pio.exe` |
| Firmware | `E:\PWA\Sparky-ESP32\sparky-amoled` |
| Env | `sparky_amoled` |
| Board | `waveshare_esp32_s3_touch_amoled_18` |
| Platform | `espressif32@8.0.0` |
| Framework | Arduino-ESP32 `framework-arduinoespressif32@4.30312.261024` |
| Toolchain | `toolchain-xtensa-esp-elf@14.2.0+20260121` |
| Flash / PSRAM | 16 MB / OPI 8 MB |
| Librerie | ArduinoJson 7.4.x, PNGdec 1.1.6, JPEGDEC 1.8.4, NimBLE-Arduino 2.5.2, WebSockets 2.7.3, GFX Library 1.6.9 |
| Monitor | 115200, USB CDC |

**Il comando si lancia da `sparky-amoled`**: `platformio.ini` è lì, dalla root di
`Sparky-ESP32` non viene trovato.

```powershell
cd E:\PWA\Sparky-ESP32\sparky-amoled
& "C:\Users\marco\.platformio\penv\Scripts\pio.exe" run -e sparky_amoled
& "C:\Users\marco\.platformio\penv\Scripts\pio.exe" run -e sparky_amoled -t upload --upload-port COM10
```

Build di riferimento (2026-11-20): **RAM 47,2% (154.736 B), Flash 42,7% (2.688.458 B
su 6.291.456 B)**. La flash fisica è 16 MB; il limite applicativo dipende dalla tabella
partizioni custom.

## 3.2 `Config.h`

`sparky-amoled/Config.h` (non in `src/`, incluso da `main.cpp` come `"../Config.h"`)
contiene **pin, frequenze e soglie**. Non va in `src/` perché è la "scheda", non il firmware.

Cosa contiene: display (QSPI 80 MHz, offset X 16), touch (CST816S con fallback CST820,
I2C 400 kHz, 0x15), audio (ES8311, 16 kHz mono), IMU, PMU, RTC, SD (1 bit), tasti
(BOOT/PWR/EXIO4), frame (30 fps nominali, 33 ms), soglie di tocco, comportamento, suoni,
modello Gemini e `WEB_POLL_MS`.

## 3.3 Partizioni e `extra_script.py`

`platformio.ini` seleziona la tabella custom `partitions.csv`. `extra_script.py` genera
`src/BuildVersion.h` con l'hash Git e cuoce `src/web/assets/` in `src/web/WebAssets.h`; non
modifica `platformio.ini` e non patcha `firmware.elf`.

`.gitignore` copre i file generati `src/BuildVersion.h` e `src/web/WebAssets.h`, oltre a
`.locomotive/` e `data/`. Le versioni delle librerie restano nel manifest: non usare
`pio pkg install --save` per allinearle, perché cambierebbe il lockfile effettivo.

## 3.4 Flash e primo avvio

1. `pio run -e sparky_amoled -t upload --upload-port COM10` (USB CDC, il reset lo fa esptool).
2. La prima volta: formattare la SD in FAT32. Il firmware crea `/sparky` e le directory
   necessarie; per le ROM Game Boy preparare `/sparky/gbc` e copiare dentro file `.gb`,
   `.gbc` o `.rom`.
3. La configurazione canonica è composta da `/system.json`, `/wifi.json`, `/feeds.json` e
   `/streams.json` sulla SD. I file vengono creati quando una pagina salva il proprio
   gruppo; NVS contiene soltanto dati di migrazione e altri stati non coperti dalla SD.
4. I save Game Boy sono su LittleFS in `/sparky/gbc/<title>.sav`; la directory
   `/sparky/saves` viene letta come fallback dei save preesistenti.

## 3.5 Il monitor seriale

```powershell
# 12 s di log (reset incluso)
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\Sparky-ESP32\tools\serial_log.py log 12
# reset + log
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\Sparky-ESP32\tools\serial_log.py reset 10
# un comando alla console
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\Sparky-ESP32\tools\serial_log.py send "perf" 3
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
| `screen` | stato del vetro: on/off, pannello, low power, MHz, luminosità, secondi di inattività, soglie |
| `screen off` / `screen on` | spegne/accende il pannello (le stesse transizioni di tasto, timeout e web) |
| `wifi` | stato radio: SSID, on/off, stato, IP, minuti di spegnimento |
| `wifi off` / `wifi on` | spegne/riaccende la radio (come il timeout) |
| `wifi join <ssid>` | connette una rete già salvata |
| `wifi timeout <min>` | imposta i minuti di radio spenta dopo lo schermo (0 = mai) |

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

## 3.8 L'emulatore host

La directory `emulator/` contiene una build desktop separata dal firmware, con Makefile e
stub di hardware. Richiede un toolchain C/C++ (`make`, compilatore e `g++`).

```powershell
make -C E:\PWA\Sparky-ESP32\sparky-amoled\emulator
```

La build completa dell'emulatore non era disponibile nell'ambiente Windows usato per il
rilascio del 2026-11-20 (`make`/`g++` non erano nel PATH). Il file modificato
`emulator/EmuStubs.cpp` è stato comunque controllato con il compiler Xtensa del firmware;
prima di considerare l'emulatore utilizzabile va completata una build host reale.

## 3.9 Commit

```powershell
cd E:\PWA\Sparky-ESP32
git add sparky-amoled/src
git -c user.name=marco -c user.email=marco@local commit -m "tipo(scope): soggetto" -m "corpo: cosa e perché, con le misure"
```

Stile: `fix(ui): …`, `perf(net): …`, `docs: …`. Il corpo dice **cosa** e **perché**, con i
numeri quando c'è una misura (es. "push 27 → 21 ms").
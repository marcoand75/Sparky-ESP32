# Handoff — ESP32 "vocat-eyes-amoled": stabilità I2C, player MP3, UI reattiva

> **Snapshot storico — superseded (2026-11-20).** Questo handoff conserva lo stato della
> passata del 12/11/2026. Per l'architettura, l'hardware, le API, la configurazione e i
> limiti correnti usare [`../1-Architettura.md`](../1-Architettura.md),
> [`../2-Hardware.md`](../2-Hardware.md), [`../5-API-HTTP.md`](../5-API-HTTP.md) e
> [`../8-Limiti-e-aperto.md`](../8-Limiti-e-aperto.md).

## Goal
L'utente vuole (in ordine di priorità):
1. **Nessun crash / boot stabile** del firmware Waveshare ESP32-S3-Touch-AMOLED-1.8 V2.
2. **MP3 player** affidabile e reattivo: play/pausa, brano precedente/successivo, modalità lineare/casuale, cover o icona, barra di stato/progresso/volume; **dal web il play deve aprire il player on-glass** sul brano scelto.
3. **UI veloce**: il vetro deve rispondere subito al tocco e ai tasti; launcher e app senza ritardi percepibili.
4. **Profilazione** dei tempi (loop, disegno, avvio app) per capire dove si perde tempo.
5. Logging CSV su SD **disattivabile** (preferibilmente off di default) per non rallentare l'SD.

 vincoli di lavoro dati dall'utente: **committare dopo ogni modifica**; **non toccare codice non collegato**; **procedere per fasi con riepilogo**; proporre default sensati e segnalarli.

## Status

**Funziona e verificato**
- Audio MP3: play/pausa/next/prev/stop, durata, cover (l'utente: "ora mp3 si sente perfettamente").
- Decoder: task a **priorità 1** (a 0 la UI lo affamava: decode 70-100 ms → ora 4 ms; sdread 85-222 ms → 5 ms).
- Profilazione: `perf` (serial) stampa ogni 5 s i µs di `sensors, brain, face, web, ui, push, decode, draw, sdread`.
- `tasks` (serial): dump task FreeRTOS (nome, prio, stato, stack high-water, CPU%).
- Draw parziale: launcher/settings/diag/assistente/player ridisegnano solo al cambiamento (draw 33 ms → 0.4-1.4 ms).
- Player: `next()`/`prev()` rispettano la pausa (in pausa spostano solo la selezione).
- CSV: resta attivo durante il boot (per non cambiare la temporizzazione I2C) e si spegne subito dopo (`csv` lo riattiva).
- Cache copertina `.thumb` (6 KB) scritta dalla **schermata**, non dal task audio.

**Risolto (12/11/2026, commit 262ba1e)**
- **Boot stabile**: il panic `Interrupt wdt timeout on CPU1` **non era il touch**. Era `Metrics::record()` che usciva con `return` da **dentro** `portENTER_CRITICAL(&mux_)` quando il CSV era spento: il primo `log()` dopo il boot lasciava il portMUX preso e gli interrupt disabilitati sul core, il tick si fermava e l'Interrupt WDT scattava 300 ms dopo **in qualunque punto si trovasse il loop** (transazione I2C, push QSPI, ...). Per questo il backtrace cambiava (prima `Touch::read`, poi `Imu::read`, poi `spi_device_polling_end`) e per questo il colpevole sembrava l'I2C.
- Il rimosso `battery.read()` e le scritture al PMU non c'entravano: la regressione è `c84118e` per la sola riga `Metrics::setEnabled(false)` a fine setup.
- Verifica: **8/8 boot puliti**, run di 70 s con `csv` on/off 4 volte, WiFi + NTP ok.

**Ancora aperto**
- **UI percepita lenta col tocco** (in modalità automatica/col seriale è veloce): ipotesi I2C condiviso (touch + TCA9554 + PMU/IMU/RTC). Da misurare ora che il boot è stabile: `perf` mostra `sensors` ~2.3 ms e `push` 14-17 ms, quindi il collo di bottiglia è il **push** (QSPI), non l'I2C.

**Non iniziato**
- App Foto: alcune immagini non si vedono (cartella `/photos` con JPEG + MP4; i PNG non sono decodificabili da JPEGDEC).
- Integrazione "verifica globale"/launcher con i nuovi tempi.

## Decisions
- **Decoder a priorità 1**: a 0 la UI lo affamava (misurato: decode 70-100 ms di wall time). L'anello da 1,5 s assorbe la UI, non il contrario.
- **Cover fuori dal task audio**: `writeCoverThumb()` leggeva e decodificava tutto il JPEG (fino a 512 KB) **dentro il task di decodifica** → audio a scatti. Ora decodifica la **schermata** (come a `91a909c`) e poi scrive il `.thumb`.
- **Stack decoder 56 KB** (poi 44 KB): `xTaskCreatePinnedToCore` in ESP-IDF vuole **byte**, non word; 16384 erano 16 KB e minimp3 (~15 KB di scratch) sfondava il canary.
- **Draw parziale**: il canvas persiste tra i frame, quindi si ridisegna solo ciò che cambia (furniture 1 volta, progresso ogni frame). È il motivo del frame player 128 → 66 ms.
- **SD a `SDMMC_FREQ_DEFAULT`** (HIGHSPEED provato: read 222 → 69 ms ma più rischioso su 1 bit; poi revertito).
- **CSV**: `Metrics::setEnabled()` + comando `csv`; resta on durante il boot e off dopo. **Scartata** l'idea di un campo `Settings.csvLog` (l'ingrandimento della struct sembrava legato al boot instabile).
- **PMU rimosso**: `hwPmuBegin()` non scrive più 0x80/0x81 (l'AXP2101 non risponde); `Sensors::poll()` non legge più la batteria (5 transazioni I2C per frame per un "none").
- **TCA9554 (pulsante PWR) in cache a 40 ms**: era letto a ogni frame, una delle cause di traffico I2C.
- **Tasti on-screen**: 3 (sinistra/centro/destra), larghezza = 1/3 del video, altezza = metà larghezza, **area di tocco = tutto il terzo** (non solo l'icona).
- **Microfono home**: solo capsula, senza sfondo/bordo, al posto del tasto centrale (che sulla home non esiste).
- **Regola next/prev**: se in play parte il brano successivo; se in pausa/fermo si sposta solo la selezione.

## Dead ends
- **Il panic "Interrupt wdt" NON era l'I2C** (né il touch, né il PMU, né il rate delle transazioni): era `Metrics::record()` che non usciva dalla critical section con il CSV spento. Non riprovare gating INT / driver I2C alternativo / rate limit per questo panic: sono stati tutti misurati inutili (il panic restava, cambiava solo il punto del backtrace).
- **9 impulsi di bus recovery (`i2cBusRecovery`) + `Wire.setTimeOut(40)`**: non solo inutili, hanno **introdotto** il boot loop (commit `cc5603f`, poi revertito in `66daee4`). **Non riprovare** senza un test serio.
- **Ritardo 40 ms in `Touch::begin()`**: non risolve.
- **I2C a 100 kHz** (`I2C_HZ`): non risolve (riprovare a 400 kHz).
- **Stack decoder 8-16 KB**: overflow del canary.
- **`inBuf` 32 KB**: l'heap non ha più un blocco da 56 KB → il task non parte (`404` su `/api/music/play`).
- **`writeCoverThumb` nel task audio**: eliminata (era la causa dei "scatti").
- **PMU/IMU/RTC letti a boot**: il PMU non c'è; IMU/RTC presenti ma le letture extra aggravano il bus.

## Files
- `vocat-eyes-amoled/src/main.cpp` — loop, ctx, 3 tasti, `pushFrame`, comandi seriali (`perf`, `tasks`, `csv`, `launcher`, `music`, `mtoggle`, `mnext`, `gallery`, `home`, `diag`, `assistant`, `settings`, `apps`).
- `vocat-eyes-amoled/src/web/WebService.cpp` — task `musicTask` (decode, priorità 1, stack 56 KB), `musicPlay/Stop/Pause/Progress/Ended`, libreria SD (`musScan` TTL 10 s), migrunta SD senza handle aperti.
- `vocat-eyes-amoled/src/brain/Perf.cpp/.h` — profiler (`S_DRAW` e `S_SDREAD` hanno ordine/etichette da verificare: enum `S_DRAW` prima di `S_SDREAD`).
- `vocat-eyes-amoled/src/hw/Touch.cpp/.h` — `hitButton` (3 aree rettangolari), `read()` (lettura I2C del CST816S).
- `vocat-eyes-amoled/src/hw/BoardInit.cpp` — `hwI2cBegin` (400 kHz), `hwPmuBegin` (nessuna scrittura), `hwPwrButtonPressed` (cache 40 ms).
- `vocat-eyes-amoled/src/hw/AmoledLcd.cpp/.h` — `decodeThumb` (JPEG/PNG, letterbox), `drawJpg`.
- `vocat-eyes-amoled/src/core/Canvas.cpp/.h` — `blit565`, `blit565Region`, `roundRect`.
- `vocat-eyes-amoled/src/ui/MusicScreen.cpp/.h` — player con redraw parziale, skip, cache `.thumb`.
- `vocat-eyes-amoled/src/ui/Launcher.cpp/.h`, `Settings.cpp`, `Diagnostics.cpp`, `AssistantScreen.cpp`, `GalleryScreen.cpp`, `UiKit.*`, `UiTheme.h`.
- `vocat-eyes-amoled/src/brain/Sensors.cpp` — `begin()` (touch), `poll()` (niente batteria).
- `vocat-eyes-amoled/Config.h` — `BTN_*`, `I2C_HZ`, `LAUNCHER_LONG_MS`.
- `vocat-eyes-amoled/platformio.ini` — `bitbank2/PNGdec@^1.1.6`, `-I$PROJECT_DIR/include`, `-DPNG_MAX_BUFFERED_PIXELS=8192`, `NO_SIMD`.

## Verification
Comandi (PowerShell + pyserial):

```
cd E:\PWA\AIesp32\vocat-eyes-amoled
& "C:\Users\marco\.platformio\penv\Scripts\pio.exe" run -t upload --upload-port COM10
# se il boot è in loop, l'upload pio fallisce: usare esptool
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" "C:\Users\marco\.platformio\packages\tool-esptoolpy\esptool.py" --chip esp32s3 --port COM10 --baud 460800 --before default_reset --after hard_reset --connect-attempts 15 write_flash -z 0x10000 .pio\build\vocat_amoled\firmware.bin
```

Serial 115200: `perf`, `tasks`, `csv`, `status`, `mem`, `net`, `apps`, `launcher`, `music`, `mtoggle`, `mnext`, `gallery`, `home`, `diag`, `assistant`, `settings`.
Web: `POST /api/music/play {"path":"/sparky/music/<file>.mp3","volume":40}`, `/api/music/status`, `/api/diag` (attenzione: `/api/audio/diag` **non esiste**, restituisce HTML).

Ultimi risultati noti:
- `perf` player: frame 66 ms (15 fps), draw 1.3 ms, push 21-27 ms.
- `perf` launcher: 42 ms (23 fps), draw 0.44 ms.
- Decoder: decode 4 ms, sdread 5 ms, `playing=1`.
- **Boot: 8 tentativi su 8 puliti** dopo il fix di `Metrics::record()` (commit 262ba1e). Prima del fix: 4 su 4 con panic.
- `perf` launcher: frame ~40 ms (23-26 fps), sensors 2.3 ms, face 17-21 ms, push 14-16 ms.

## Next steps
1. **Il boot è risolto** (root cause: `return` dentro `portENTER_CRITICAL` in `Metrics::record()`); non serve più il gating su `PIN_TOUCH_INT` né il driver I2C alternativo.
2. **UI reattiva**: il costo è il **push** (14-17 ms) e il **face** (17-21 ms), non l'I2C (2.3 ms). Da valutare: redraw parziale del face (solo la zona del volto), 20 fps in home, e `draw` già a 0.4 ms.
3. Aggiungere a `Perf` un contatore per `MusicScreen::draw` e per `FaceEngine::render` separato da `push`, per quantificare i 20-23 ms del face.
4. Alleggerire il face render (è il 50% del frame) e valutare 20 fps in home.
5. App Foto: gli MP4 in `/photos` vanno esclusi esplicitamente; i PNG richiedono `PNGdec` (già incluso) o vanno segnalati come non supportati.
6. `Settings.csvLog` (campo + riga) solo dopo che il boot è stabile: serve per rendere il CSV off **di default** in modo permanente.

## Open questions
- Il **tap rapido** (<25 ms) viene perso dal polling I2C: va bene o serve una lettura interrupt-driven?
- Il tasto centrale deve restare attivo anche fuori dal launcher (ora è attivo in tutte le schermate tranne la home)? L'utente aveva chiesto "solo nel launcher".
- I tasti laterali in home devono continuare a fare "avvia conversazione" (destra) e "ferma" (sinistra)?
- Il PMU/IMU/RTC: l'utente vuole il dato batteria/temperatura (richiede PMU/IMU) o si può rinunciare?
- `next` in pausa deve solo selezionare (richiesta esplicita): confermato, ma va aggiunto anche il caso "fermo da fine brano".
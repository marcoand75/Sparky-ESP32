# Sparky — documentazione

Firmware del robot **Sparky**: ESP32-S3, pannello AMOLED 1.8" 368×448, voce (Gemini o
LM Studio), lettore MP3, galleria foto, emulatore Game Boy, assistente e diagnostica. Una
faccia (gli occhi) come schermata a riposo e una sola app alla volta sopra.

Questa cartella è la documentazione "vera": ogni numero è stato misurato sul device o letto
dal codice, non ricavato a memoria.

| Documento | Cosa contiene |
|---|---|
| [1-Architettura.md](1-Architettura.md) | il modello a guscio/app/servizi, il contratto `App`, il frame, i task, la RAM |
| [2-Hardware.md](2-Hardware.md) | la scheda, i pin, i periferici, l'alimentazione, i limiti elettrici |
| [3-Compilazione-e-flash.md](3-Compilazione-e-flash.md) | toolchain, build, upload, partizioni, monitor seriale, `Config.h` |
| [4-Standard-di-sviluppo.md](4-Standard-di-sviluppo.md) | convenzioni del codice, ciclo di vita, errori da non ripetere |
| [5-API-HTTP.md](5-API-HTTP.md) | tutte le route, i parametri, le risposte, il protocollo dello stream |
| [6-Rete.md](6-Rete.md) | il servizio `Net`, gli stati, il badge, il web server, i servizi di rete |
| [7-Testing.md](7-Testing.md) | boot test, `/api/perf`, screenshot e analisi framebuffer, sweep API, checklist per app |
| [8-Limiti-e-aperto.md](8-Limiti-e-aperto.md) | i limiti noti, le decisioni prese e cosa resta aperto |

## Avvio rapido

L'IP è **DHCP**: i comandi qui sotto usano `192.168.100.79`, ma l'indirizzo può cambiare
(è successo: `.59` → `.73`). Si legge dalla pagina **Informazioni**, dal comando seriale
`net` (`net: connected ssid '…' ip …`) o dalla risposta di `/api/info`. Per un indirizzo
stabile conviene una prenotazione DHCP sul router.

```powershell
# build + upload (dalla cartella del firmware: dalla root di AIesp32 non trova platformio.ini)
cd E:\PWA\AIesp32\vocat-eyes-amoled
& "C:\Users\marco\.platformio\penv\Scripts\pio.exe" run -e vocat_amoled -t upload --upload-port COM10

# 3 boot di fila, con panic/ready verificati
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\boot_test.py 3 10

# prestazioni e heap senza aprire il monitor seriale
Invoke-RestMethod http://192.168.100.79/api/perf

# tutte le API in una volta (l'IP è un argomento)
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\api_sweep.py 192.168.100.79
```

## Controllo remoto dal browser

`http://<ip>/control` (pagina servita dal firmware, in PROGMEM): anteprima del vetro a
bassa qualità (~1,3–1,8 fps con `step=4`, 92×112), tap sull'immagine che diventa un tocco
reale, i tre tasti di vetro, i due tasti fisici (brevi e lunghi) e il pannello con
uptime/heap/rete/ora. Parte **disconnessa**: niente viene interrogato finché non si preme
**Start**, e **Stop** ferma tutto. Dettagli in `7-Testing.md` e `5-API-HTTP.md`.

## Quattro file di configurazione

La configurazione canonica è sulla SD e divisa per gruppo: `/system.json` (volumi,
luminosità, voce e switch), `/wifi.json` (reti salvate), `/feeds.json` (news) e
`/streams.json` (camera). Ogni pagina scrive solo il proprio file; il vecchio
`/config.json` viene migrato al primo avvio utile e non è più la copia canonica.
`vocat_settings.ini` del vecchio firmware non esiste più. Formato e limiti in
`1-Architettura.md` §1.10.

La connessione Wi-Fi usa la **rete usata per ultima** e, se non risponde, prova le altre in
ciclo finché una si connette.


## I cinque fatti che spiegano il firmware

1. **Il guscio non è un'app.** La faccia possiede framebuffer, loop, input, launcher, HUD e
   il servizio vocale; le app sono pagine che entrano ed escono sopra.
2. **Una sola app per volta**, con `onOpen`/`onClose` espliciti: la risorsa si prende
   all'apertura e si rilascia alla chiusura (il player libera 8 KB di stack, la galleria
   322 KB di PSRAM, Game Boy ROM e buffer).
3. **Il framebuffer è in PSRAM** (368×448×2 = 322 KB), la RAM interna (327 KB) è per gli
   stack, il Wi‑Fi e il TLS: ogni KB conta e si misura.
4. **Il vetro si scrive a tile**: 16×19 tile da 24 px, il push manda solo le righe sporche.
   Il modello è "toccato in questo frame o nel precedente" — il diff parziale (XOR) è stato
   provato e tolto perché lasciava scie.
5. **Il seriale non deve mai fermare il robot**: `Serial.setTxTimeoutMs(0)`.

## Dove mettere le mani

| Voglio… | File |
|---|---|
| aggiungere un'app | `src/app/AppId.h`, il tavolo `kApps[]` in `src/main.cpp`, una classe in `src/ui/` |
| cambiare un colore o una misura | `src/ui/UiTheme.h` |
| aggiungere una pagina o un widget | `src/ui/UiKit.{h,cpp}` |
| una route HTTP | `src/web/WebService.cpp` (registrazione in `WebService::begin`) |
| la pagina di controllo remoto | `kControlPage` in fondo a `src/web/WebService.cpp` |
| la rete | `src/net/Net.{h,cpp}` |
| l'audio | `src/audio/Player.*`, `src/web/WebService.cpp` (il task `music`) |
| l'emulatore Game Boy | `src/ui/GbcScreen.*`, `src/emulator/peanut_gb.h` |
| i pin | `vocat-eyes-amoled/Config.h` (non in `src/`) |
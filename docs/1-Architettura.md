# 1. Architettura

## 1.1 Il modello

```
┌──────────────────────────────────────────────────────────────┐
│ GUSCIO (main.cpp, FaceEngine, Brain, Sensors, Canvas, Lcd)   │
│  • possiede framebuffer, loop, input, launcher, HUD, badge   │
│  • una sola app per volta (AppRegistry)                      │
│  • il servizio vocale (Talk) gira dietro ogni schermata      │
└───────────────┬──────────────────────────────────────────────┘
                │ contratto App (onOpen/onClose/onUpdate/onDraw/onKey)
   ┌────────────┼────────────┬────────────┬───────────┐
   ▼            ▼            ▼            ▼           ▼
 launcher     music       gallery      settings    info …
   │            │            │            │           │
   └────────────┴────────────┴────────────┴───────────┘
                │
        ┌───────┴────────┐
        ▼                ▼
   WebService        Net / VideoStream / Ble
   (sempre attivo)   (servizi, lazy dove costa)
```

**Perché**: prima le pagine erano funzioni dentro `main.cpp` con stati propri e ogni
aggiunta moltiplicava i rami. Ora il guscio conosce solo il contratto: `App` è una riga di
dati con sei funzioni, il registro la interroga, il loop la esegue.

## 1.2 Il contratto `App` (`src/app/App.h`)

```cpp
struct App {
  AppId id;                 // indice stabile (non un puntatore)
  const char *title;        // "MP3 player"
  const char *apiPath;      // "music": /api/app/music
  int icon;                 // UiKit::ICON_*
  bool hidden;              // non nel launcher (wifi: si apre dalle impostazioni)
  bool overFace;            // la faccia resta sotto (info, wifi)
  bool playerBar;           // la barra in basso è il trasporto (la galleria ha la sua modalità)
  uint16_t frameMs;         // 0 = a ogni frame; 40 = 25 fps; 33 = 30 fps
  bool (*isActive)();       // lo stato, letto dal guscio ogni frame
  void (*onOpen)();         // prende le risorse
  void (*onClose)();        // le rilascia
  void (*onUpdate)(const SensorState &, uint32_t nowMs);
  void (*onDraw)(Canvas &, uint32_t nowMs);
  bool (*onKey)(AppKey);    // true = tasto usato, false = passa al guscio
};
```

Regole:

- **`onClose` libera sempre** quello che `onOpen` ha preso. È il motivo per cui il player
  libera 22 KB di stack e la galleria 322 KB di PSRAM.
- **`onKey` restituisce true solo se ha usato il tasto**: il guscio applica il default
  (sulla faccia i tre settori sono la conversazione, dentro un'app il destro è l'assistente).
- **`onDraw` non deve ridisegnare se non è cambiato nulla**: le pagine tengono una propria
  copia "dirty" (`drawn_`, `dIndex_`, `dZoom_`…). Il canvas non ha un alpha-layer: se
  `beginPage()` non viene chiamato, i pixel disegnati restano.
- **`frameMs` è il tetto della pagina**, non un obiettivo: 0 = "più veloce possibile".

## 1.3 Le app (`kApps[]` in `src/main.cpp`)

| id | api | titolo | icona | hidden | overFace | barra | frameMs |
|---|---|---|---|---|---|---|---|
| `launcher` | `launcher` | App | android | **sì** | – | menu | 0 |
| `music` | `music` | MP3 player | music | – | – | trasporto | 40 |
| `gallery` | `gallery` | Foto | photo | – | – | slide ▶/■ | 33 |
| `gbc` | `gbc` | Game Boy | game | – | – | – | 0 |
| `news` | `news` | News | news | – | – | menu | 0 |
| `stream` | `stream` | Camera | camera | – | – | – | 0 |
| `info` | `info` | Informazioni | info | – | sì | menu | 0 |
| `settings` | `settings` | Impostazioni | settings | – | sì | menu | 0 |
| `assistant` | `assistant` | Assistente AI | assistant | – | – | menu | 0 |
| `diag` | `diag` | Verifica globale | check | – | – | menu | 0 |
| `bruce` | `bruce` | Strumenti di rete | network | – | – | menu | 0 |
| `ble` | `ble` | BLE Scanner | network | – | – | menu | 0 |
| `radar` | `radar` | CSI Radar | radar | – | – | – | 55 |
| `wifi` | `wifi` | Wi-Fi | network | **sì** | sì | menu | 0 |

Il registro contiene **14 app** oltre alla faccia. Launcher e Wi-Fi sono nascosti (`wifi`
è comunque accessibile da `Impostazioni` e `Strumenti di rete`); con le feature attive
restano 12 voci navigabili: player, foto, Game Boy, news, camera, info, impostazioni,
assistente, diagnostica, strumenti di rete, scanner BLE e **CSI Radar** (vedi
[sparky_csi_radar_spec.md](sparky_csi_radar_spec.md)). Il launcher è una
porta nascosta e non una riga uselesse: prima apriva la pagina già visibile.

La pagina `ble` è l'unica app che cambia una **modalità di boot** (non solo una pagina): la
riga "Bluetooth" salva `bleEnabled` e, se la radio non entra accanto al web, chiede il
riavvio (`AppRegistry::requestRestart`, esguìto dal loop). È lo stesso hook che userebbe
qualsiasi app per "riavviare in un'altra configurazione": le app non possono riavviare da
sole, lo chiedono al guscio.


La barra in basso ha tre modalità (`drawTouchButtons(c, hot, visible, mode, on)`): **menu**
(frecce + ✓), **trasporto** del player (|◀ ⏯ ▶|) e **galleria** (frecce + ▶/■ dello
slideshow). Nel fullscreen della galleria la barra sparisce del tutto (`bar=false`), e con
essa anche badge e attività (`pushFrame(canvas, chrome=false)`): resta solo la foto.

## 1.4 Il frame (una iterazione del loop)

```
sensors.update()          → stato: tocco, gesture, IMU, PMU, RTC (→ S_SENSORS)
brain.update()            → la faccia decide (S_BRAIN)
face.update(now)          → animazione
if (app) {
  app->onUpdate(s, now)   → logica della pagina
  app->onDraw(canvas, now)→ disegno (S_DRAW)
  drawTouchButtons(...)   → i tre settori, con la modalità della pagina
} else {
  face.render(canvas)     → gli occhi (S_FACE)
  drawVoiceHud / MicIcon  → lo stato vocale
}
pushFrame(canvas, chrome) → NetBadge + NetActivity + lcd.push (S_PUSH)
updateBacklight(s)
talk.update(now)          → la conversazione continua dietro ogni schermata
Net::poll(now)            → la rete (stato macchina, mai bloccante)
Mdns::poll(now)           → la scoperta del server voce (solo il lifecycle: la query è in un task)
```

Misure reali (2026-11-15, `/api/perf` e seriale, pagina faccia):

| stadio | media | max |
|---|---|---|
| sensors | 2,4 ms | 3,7 ms |
| brain | 0,06 ms | 0,2 ms |
| face | 21,2 ms | 28,4 ms |
| web | 1,2 ms | 6,9 ms |
| push | 22,0 ms | 27,6 ms |
| **frame** | **50 ms (19–23 fps)** | 72 ms |

Il frame oscilla con l'animazione della faccia (14–22 ms) e con il push (22–30 ms); sul
launcher il draw scende e si arriva a 24 fps.

## 1.5 I task

| nome | stack | core | prio | quando |
|---|---|---|---|---|
| `loop` (setup/loop) | 16384 | 1 | 1 | sempre |
| `player` (I2S) | 4096 | 1 | 6 | sempre (audio) |
| `listener` (microfono) | 6144 | 0 | 7 | sempre |
| `music` (decoder MP3) | 8192 | 1 | 1 | al primo play, rilasciato alla fine |
| `news` (feed RSS/Atom) | 12288 | 1 | 1 | solo durante un aggiornamento (task one-shot) |
| `camera` (stream MJPEG) | 12288 | 1 | 1 | mentre la camera è attiva |
| `voice` (TTS + LLM) | 24576 | 1 | 1 | su richiesta, rilasciato al termine |
| `chat` | 24576 | 1 | 1 | su richiesta |
| `gemini` (Live) | 24576 | 0 | 3 | su richiesta |
| `mp3conv` (conversione audio) | 32768 | 1 | 3 | conversione temporanea |
| `ble_scan` / `ble_insp` | 6144 / 8192 | 0 | 2 | BLE attivo |
| `mdns` (scoperta del server voce) | 6144 | 1 | 3 | solo con la scoperta automatica accesa |

Il loop Arduino usa 16 KB perché il firmware sovrascrive la funzione weak
`getArduinoLoopTaskStackSize()`; gli 8 KB del core fanno scattare il canary quando status
bar e pagina sono insieme. **Il decoder è una risorsa del player**: `mp3dec_t` (6,7 KB) è
statico, i buffer sono in PSRAM e `MUSIC_STACK` è ora 8192 byte. Il task viene creato al
primo play e cancellato quando la riproduzione termina, restituendo la memoria al heap.


## 1.6 La RAM

| Dove | Cosa | Quanto |
|---|---|---|
| PSRAM | framebuffer (Canvas) | 322 KB |
| PSRAM | buffer del decoder (inBuf/pcm/mono/outBuf) | 16 KB |
| PSRAM | buffer MJPEG (frame + jpeg + JPEGDEC) | ~700 KB |
| PSRAM | anteprime galleria (184×224×2 per foto) | ~80 KB |
| PSRAM | ROM GBC caricata in memoria | 32 KB–8 MB |
| PSRAM | framebuffer GBC (160×144×2) + cart RAM | ~78 KB |
| interna | stack dei task | variabile; il loop usa 16 KB |
| interna | Wi‑Fi/lwIP, TLS, web server | ~40 KB |
| interna | NVS, codecvt, backup cart RAM GBC, stack vari | il resto |


`CONFIG_SPIRAM_USE_MALLOC=1`, `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096`,
`CONFIG_SPIRAM_IGNORE_NOTFOUND=1`: il framebuffer e i buffer grandi vanno in PSRAM,
le strutture piccole restano in interna.

## 1.7 Il canvas e il push

- `Canvas` è un framebuffer in PSRAM con **tile da 24 px** (16×19).
- Ogni primitiva marca le righe che tocca (`markRow`); `changedTiles(ty)` dice al pannello
  quali tile rispedire.
- `AmoledLcd::push` manda le righe sporche come **bande** (una DMA burst per banda, sorgente
  contigua nel framebuffer: nessun pixel dalla riga sbagliata).
- `AmoledLcd::pushStream` salta il canvas: il video decodifica in un buffer proprio e il
  pannello è il video (una banda da 32 righe).

**Il diff parziale XOR non si usa** (due tentativi, vedi `8-Limiti-e-aperto.md`): il vetro
non deve mai mostrare un frame non disegnato.

## 1.8 Il pannello: unità

Il vetro è in **face unit (FU)**: 1 FU = 2,875 px (128 FU di larghezza, 155,8 di altezza).

- `Canvas::toPxX/toPxY` passano da FU a px (origine X a 0 px, origine Y a 129 px).
- `Canvas::fromPxX/fromPxY` tornano indietro.
- Le gesture (`SensorState::gestureX/Y`) sono in **FU**; il tocco grezzo (`touchX/Y`) è in FU
  e `Touch::hitButton` vuole i **px**: il guscio converte (`toPxX(s.touchX)`).
- `/api/input/tap?x=&y=` si aspetta **FU** (l'API lo inietta come gesto), `/api/input/button`
  prende `boot|pwr` + `short|long`.

Questa distinzione è costata un bug (lo spettro disegnato 129 px sopra la banda che aveva
appena pulito): ogni volta che si converte, si scrive **quale** unità si aspetta.

## 1.9 Tempo e orologio (SNTP → RTC → vetro)

```
Wi-Fi connesso
   └─ setenv("TZ","CET-1CEST,M3.5.0,M10.5.0/3") + tzset()
      configTime(0,0, pool.ntp.org, time.cloudflare.com, it.pool.ntp.org)
         └─ SNTP scrive l'ora UTC nel clock di sistema (localtime_r usa il TZ)
            └─ quando l'anno è ≥ 2024 l'ora viene copiata nell'RTC PCF85063A (una volta)
               └─ l'RTC tiene l'ora fra i riavvii e la pagina Informazioni la legge
```

Il primo tentativo avviene appena `Net::connected()` è vero; se dopo 30 s l'ora è ancora
1970 si richiama `configTime()` finché l'RTC non è stato scritto (`gRtcWritten`). Senza
questo passaggio il clock di sistema resta al 1970, l'RTC (uscito di fabbrica al
2000-01-01) non viene mai scritto e l'orologio mostra `--:--` per sempre.

## 1.10 Quattro file JSON di configurazione

La configurazione canonica è sulla SD e divisa per gruppo, così una pagina modifica solo
il file che le compete:

| File | Contenuto | Uso |
|---|---|---|
| `/system.json` | scalari e switch di sistema | sempre in RAM (~40 B utili) |
| `/wifi.json` | `networks[]` e `wifiLast` | caricato dal servizio `Net` |
| `/feeds.json` | `feeds[]` | caricato quando la pagina News viene aperta |
| `/streams.json` | `streams[]` | caricato quando serve la pagina Camera |

Esempi:

```json
// /system.json
{"volume":25,"brightness":75,"voice":0,"talkEnd":2,"pttMax":0,
 "mp3Volume":30,"idleDim":3,"idleOff":0,"wakeWord":true,"sounds":true,
 "autonomous":true,"imuEnabled":false,"audioEnabled":false,"csvLog":true,
 "bleEnabled":false,"statusBattery":true,"statusNet":true,"statusActivity":true,
 "statusPower":true,"micAlways":false,"eco":false,"wifiSleep":false}

// /wifi.json
{"wifiLast":"MARCO","networks":[{"ssid":"MARCO","pass":"…"}]}

// /feeds.json
{"feeds":[{"name":"Hacker News","url":"https://hnrss.org/frontpage"}]}

// /streams.json
{"streams":[{"name":"Camera","url":"http://…","user":"","pass":""}]}
```

- `src/app/Config.cpp` è l'unico posto che conosce i nomi delle chiavi e i limiti dei
  campi. Ogni file viene scritto in `<file>.tmp` e poi rinominato; se il VFS FAT non
  supporta la rinomina, il temporaneo viene copiato sulla destinazione.
- NVS non è più la copia canonica: viene letta solo per migrare i vecchi formati
  (`/config.bin`, il vecchio `/config.json` e la chiave NVS `cfg/json`). Al primo avvio
  utile la migrazione scrive i quattro file e conserva il sorgente legacy.
- `GET /api/config` restituisce un export dei valori correnti; la scrittura di un
  documento monolitico via `POST /api/config` è disabilitata e risponde HTTP 410.
- Un vecchio `settings.ini` era l'avanzo del firmware precedente e non viene più letto.

## 1.11 Status bar, risparmio e batteria

**Status bar** (`src/ui/StatusBar.*`): una sola zona, un solo gestore. La barra occupa la
banda dell'header (`TOP..TOP+16`) e dispone gli elementi da destra verso sinistra (fan di
rete, impulsi wifi/chip, foglia del risparmio) e la pila a sinistra. Ogni voce si accende
o si spegne da Settings → **Statusbar** (`statusBattery`, `statusNet`, `statusActivity`,
`statusPower`) più `micAlways` per il microfono sempre visibile in home. La pila usa
`Battery` (AXP2101) e i colori sono volutamente trasparenti (alpha 0.62): informazione,
non allarme. Sulle pagine la barra disegna solo il cluster di destra (a sinistra c'è il
titolo), e nello schermo intero della galleria non disegna nulla (`pushFrame(chrome=false)`).
Accanto alla percentuale, **solo con la batteria e solo a USB scollegato**, c'è il tempo
stimato rimasto (`2h15`, `45m`, da `batteryEtaMin()` in `Battery.cpp`: la stessa stima che
`/api/info` dà come `battEtaMin` e che il web mostra nella barra in alto).

**Risparmio** (`main.cpp`): dopo `idleDim` minuti senza tocchi o tasti il robot entra in
**low power** — CPU a 80 MHz e luminosità al 45% di quella impostata (mai sotto 14) — senza
spegnere nessun servizio. Il primo input riporta 240 MHz e la luminosità standard. Dopo
`idleOff` minuti lo schermo si spegne (e solo un tasto fisico, una scossa o un tocco tenuto
≥ 500 ms lo riaccendono). Le due soglie sono in Settings → Sistema (`Risparmio`,
`Schermo off`, 0 = mai).

La radio Wi-Fi può essere spenta per risparmio: `wifiOff` (Settings → Rete, o il selettore
nella pagina Connettività) conta i minuti **dallo spegnimento dello schermo**; allo scadere
`Net::radioOff()` fa disconnect + WIFI_OFF (i buffer tornano all'heap, ~24 KB) e sospende la
macchina a stati. Al risveglio `Net::radioOn()` riparte da SCANNING; se il link non c'è e la radio
era accesa, il risveglio lancia anche un `Net::retry()`. Se è già connesso non fa nulla.
Non taglia una conversazione in corso né la musica. Dettagli in **6-Rete.md**.

Lo spegnimento è **reale sul pannello**, non solo luminosità 0: `AmoledLcd::setPanelPower`
manda display-off + sleep-in al CO5300 (la scansione si ferma, `push()` non trasmette più
nulla) e al risveglio display-on + sleep-out con `first_ = true` per ridisegnare ogni tile.
La CPU scende a 80 MHz anche a schermo spento, e il loop salta sensori→cervello→viso→push
(restano vivi rete, audio, PTT e conversazione).

I tre risvegli: **tasto** (BOOT o PWR brevi; sulla faccia entrambi spengono, sulle pagine i
brevi restano navigazione e PWR tenuto 1.5 s spegne ovunque), **movimento** (accelerometro:
`|g − 1| > 0,6`, l'IMU riporta m/s² e la soglia è in g) e **tocco tenuto 500 ms**. Il
rilascio di quel tocco è consumato: accende il vetro e non preme nessuna riga. Un tocco
corto a schermo spento non fa nulla.

**Batteria** (`src/hw/Battery.cpp`): l'AXP2101 riporta tensione a 0x34/0x35 (14 bit, 1 mV),
corrente a 0x32/0x33 (13 bit, 0.5 mA) e percentuale a 0x18. Stato di carica e USB sono in
**0x01** (bits 7:5: 1 = in carica, 2 = in scarica; bit3 = VBUS *non* inserito), e il VBUS è
davvero alimentato solo se **0x00 bit5** (VBUS good) è 1 — 0x00 bit3 è "batteria presente" e
non va usato per capire se il cavo c'è. La percentuale usa il gauge se è coerente con la
curva Li-ion (scarto < 25 punti), altrimenti la curva dalla tensione: il gauge di una pila
nuova non ha imparato. La stima dell'autonomia **non può usare la corrente** (l'ADC del
PMU risponde 0 mA su questa scheda): `Battery.cpp` misura la **pendenza di scarica** del
device stesso — un campione di percentuale ogni 4 minuti, regressione ai minimi quadrati
su 8 campioni (32 min), pendenza in %/h, media esponenziale (60/40) — e la salva in
Settings come `battRate` (`/api/info` la mostra), così dopo un riavvio la stima è subito
realistica. Finché non ha imparato usa `BATTERY_CAPACITY_MAH` / `BATTERY_AVG_MA`
(Config.h: 260 mA, misurati ~30 %/h con schermo e Wi-Fi accesi). Sotto il 3 % o 3450 mV
la stima viene limitata a 15 minuti: nella "ginocchia" della Li-ion ogni modello lineare
è ottimista.

## 1.12 Il notificatore (la porta verso l'utente)

`Notifier` (src/core/Notifier.*) è l'unico punto di uscita verso l'utente: una coda fissa di
4 messaggi in PSRAM (testo fino a 512 caratteri, ~4 KB totali, zero heap), ognuno con
testo, eventuale TTS/audio e priorità. Il vetro mostra il messaggio corrente nel
fumetto (l'atto `Say`, che pagina i testi lunghi); l'audio è opzionale: TTS dal server
(`/v1/audio/speech` del profilo attivo) o WAV da file/URL/base64. Un tocco (o
`POST /api/notify/cancel`) annulla il corrente e la coda prosegue. I messaggi di
sistema (Wi-Fi, batteria, errori) passano di qui, con **categorie** (rete, batteria, errori, info) e
un anti-flood di 20 s per categoria. Le opzioni `notifySys` (attiva/disattiva i messaggi di
sistema), `notifyMask` (quali categorie) e `notifyTts` (voce sì/no) sono in Settings → Sistema
e nel web; se il TTS è attivo ma il server non risponde, resta il testo. Dettagli in
**5-API-HTTP.md**.

## 1.13 Lingua

Due lingue indipendenti: il vetro (`settings.lang`) e la pagina (`settings.webLang`).
Il vetro usa `T(Str)` da tabelle in flash, una per lingua (`src/core/lang/it.cpp`,
`en.cpp`), zero heap; la pagina usa `i18n.js` con un dizionario per lingua applicato al
DOM e un `MutationObserver` per il contenuto ridisegnato. Dettagli, regole e ricetta per
aggiungere una lingua in **9-Lingua.md**.

## 1.14 Camera e stream (URL in configurazione)

`src/media/CameraStream.*` apre un flusso in un task proprio (12 KB): legge l'header, poi
due strade — `multipart/x-mixed-replace` (MJPEG: cerca SOI/EOI frame per frame) oppure un
JPEG singolo (`current.jpg`) ri-scaricato ogni ~350 ms. Il JPEG viene decodificato in un
buffer PSRAM 368×448 (RGB565) e la pagina `Camera` (`src/ui/StreamScreen.*`) lo blitta a
schermo intero: nessun chrome, e un tocco o un tasto fermano lo stream.
Gli URL stanno in `streams: [{name, url, user, pass}]` dentro `/streams.json`; la pagina web

**Stream** li gestisce (aggiungi/modifica/elimina) e `POST /api/stream/play?i=N` li avvia
sul vetro. `WiFiClient`/`WiFiClientSecure` sono oggetti statici: costruirli sullo stack del
task lo faceva traboccare (canary e riavvio del robot).

## 1.15 Eco, sleep radio e stack del loop

- `eco`: il frame passa da 30 a 15 fps (`nextFrame += 2*FRAME_MS`). Il costo vero è il
  push e la retroilluminazione; metà push è metà traffico SPI e metà CPU per l'animazione.
- `wifiSleep`: `WiFi.setSleep(true)` dopo `WiFi.mode(WIFI_STA)`. Il web risponde lo stesso,
  con qualche decina di ms in più sul primo pacchetto.
- **Stack del loop**: `getArduinoLoopTaskStackSize()` è `weak` nel core; il firmware lo
  ridefinisce a 16 KB. Con gli 8 KB di default la catena status bar + disegno pagina faceva
  scattare il canary ~1 s dopo il boot (`Stack canary watchpoint triggered (loopTask)`).

## 1.16 L'emulatore Game Boy

`GbcScreen` (`src/ui/GbcScreen.*`) incorpora Peanut-GB e non usa un task separato:
l'emulatore viene aggiornato e disegnato nel loop, con le ROM e i buffer in PSRAM.

- ROM: SD FAT, `/sparky/gbc/*.gb`, `.gbc`, `.rom`; dimensione ammessa 32 KB–8 MB.
- Save: LittleFS, `/sparky/gbc/<title>.sav`; in caricamento è accettato anche il percorso
  legacy `/sparky/saves/<title>.sav`.
- Stato API: `state=closed` quando l'app non è aperta, `state=browsing` quando è
  aperta sul picker delle ROM e `state=playing` quando un gioco è in esecuzione.
  I campi dell'app (`gameTitle`, `sel`, `count`, `roms[]`, `apu`, `audio*`) arrivano
  **solo con la pagina aperta**: a pagina chiusa il device risponde `state=closed` e basta.
- Apertura: `POST /api/app/gbc?action=open`; stato: `GET /api/app/gbc`.
- Controlli esterni: `POST /api/input/tap?x=&y=` e
  `POST /api/input/button?btn=boot|pwr&kind=short|long`; quest'ultima via è pensata per
  test e automazione, non sostituisce la lettura dei tasti fisici.

### I comandi dal web

La shell (`WebService::handleApiAppCommand`) risponde prima alle sue quattro parole
(`open`, `close`, `back`, `home`) e solo dopo chiama l'hook della pagina
(`appCommandHook`). È una precedenza deliberata: `back` e `home` sono azioni della shell
(chiudere la pagina, tornare alla home), non della pagina.

Per questo la pagina Game Boy ha dei comandi propri, che la shell non conosce:

| Comando | Effetto |
|---|---|
| `load` (con `arg` = indice) | carica e avvia la ROM scelta |
| `library` | torna al picker delle ROM (la pressione lunga di SELECT sul vetro) |
| `rescan` | rilegge la scheda (le ROM arrivate dopo l'ultima scansione); **non** interrompe un gioco in corso |
| `open` | porta la pagina sul vetro, **senza** resettare il gioco in corso |
| `speed` (1/3/6) | la velocità per 2 s |
| `a`, `b`, `start`, `select`, `up`, `down`, `left`, `right` | i pulsanti del joypad |

`library` non può essere un semplice richiamo dal web: il comando arriva dal thread del
server HTTP, mentre la pagina vive nel loop. `GbcScreen::requestBack()` mette un flag
(`backRequested_`) e il loop lo consuma al giro dopo → `backToLibrary()`. Così il web non
tocca mai l'emulatore fuori dal suo thread.

`GbcScreen::open()` è idempotente: se la pagina è già aperta non resetta niente. Senza
questa guardia il comando `open` (che arriva dalla shell quando si torna sul vetro)
avrebbe scaricato il gioco in corso, perdendo la partita.

### Il sonno e la sveglia

Il Game Boy ha una caratteristica che le altre pagine non hanno: **il vetro si spegne
quando il robot è fermo**. Senza unaccordo, la pagina web diventerebbe inutile: il
comando arriverebbe a un device "addormentato" e sembrerebbe non fare nulla.

Tre punti risolvono il problema, tutti nel firmware:

- **Il comando web sveglia il vetro.** Nell'hook dei comandi (`appCommandHook`) ogni
  comando Game Boy chiama `screenMgr.wake(millis(), "web gbc")` prima di aprire la
  pagina: `wake()` accende il display e riattiva la radio Wi-Fi (`Net::radioOn()`),
  diversamente da `noteActivity()` che azzera solo il timer di inattività.
- **La lettura dello stato è attività.** `GET /api/app/gbc` chiama `noteActivity()`:
  una scheda Game Boy aperta nel browser tiene viva la radio con la semplice
  lettura periodica dello stato, senza richieste aggiuntive. Per questo il client
  web **non** manda più un keep-alive `POST /api/screen {"on":true}`: quella richiesta
  aveva già fatto fallire il frame HTTP dell'endpoint `/api/screen`.
- **Un gioco in corso tiene il vetro acceso.** Mentre l'emulatore gira, il loop chiama
  `noteActivity()` a ogni frame (`gbcScreen.running()`): il display non va in standby
  durante la partita e la radio resta disponibile per i comandi.

Verifica sul device: con la pagina aperta e un gioco avviato, dopo 515 s di uptime
(oltre la soglia di 300 s di inattività) `/api/info` risponde ancora `screenOn:true`,
`lowPower:false`, `netOk:true`.

### Il costo dell'emulatore

Il core gira nel loop, quindi un gioco veloce mangia il frame del robot. Misure sul device:
~284 ms per frame dell'emulatore (12 frame emulati per frame del robot, ~23.7 ms ciascuno)
e loop a 2–3 fps con il gioco in esecuzione, contro i 15 fps a riposo. Il backlog è limitato
a 12 frame emulati: oltre, il gioco rallenta invece di far accumulare il ritardo.

I tasti touch sono divisi in zone: D-pad laterale per LEFT/RIGHT e centrale per UP/DOWN,
A e B in basso, START e SELECT in alto. Il D-pad mantiene lo stato premuto finché il
dito resta sul vetro; START e SELECT generano invece un pulse. I due tasti fisici
corrispondono ad A e B con pressione breve; una pressione lunga (1 s) torna alla home.

### L'audio (APU)

Il suono non è un task: è l'APU MiniGB (`src/emulator/minigb_apu.*`, MIT, da Peanut-GB)
renderizzata dentro il loop dell'emulatore.

- Peanut-GB chiama `audio_read()`/`audio_write()` sui registri 0xFF10–0xFF3F: la callback
  gira in `GbcScreen`, non nel core.
- I campioni sono stereo a 16 kHz; lo speaker del robot è mono, quindi i due canali sono
  mediati e il risultato finisce nella coda condivisa del `Player` (`push16k`): **un solo
  writer I2S**, nessun secondo percorso audio.
- Il rendering segue il tempo reale: il buffer è calcolato sul `dt` effettivo (max 250 ms)
  e accodato a pezzi da 320 campioni. In fast-forward (3x/6x) l'audio resta a velocità
  reale: nessun backlog, nessun ritardo accumulato.
- Diagnostica: `GET /api/app/gbc` espone `apu` (bit 7 di NR52), `audioFrames` (campioni
  resi), `audioNonZeroFrames` (campioni non nulli) e `audioPeak` (ampiezza massima).
  Con `apu:true`, `audioNonZeroFrames>0` e `audioPeak>0` il gioco sta suonando;
  `GET /api/diag` dice se i campioni sono usciti (`pPushed`, `i2sWritten`, `i2sTimeouts`,
  `codecOk`).
- Differenze rispetto all'APU MiniGB originale: il volume della wave è 1/32 (upstream
  1/64) e il nibble viene firmsato *prima* dello shift, così i tre livelli sono 100/50/25%
  come sull'hardware reale (upstream sposta il nibble unsigned e sottrae 8, introducendo
  un offset DC). Ci sono inoltre guard di divisione per zero sul length counter e di
  indice sui registri NR50/NR51.

## 1.17 Il percorso di un tocco

```
CST816S Up / fingers=0 / watchdog 5 s
       ↓
Touch::read() → rilascio conservando l'ultima coordinata
       ↓
Sensors::update() → gesture G_TAP, G_HOLD, swipe o nessuno
       ↓
guscio / app corrente
```

Il rilascio è un evento, non una posizione: azzerare X/Y nel frame di lift-off trasformerebbe
ogni tap in uno swipe da `(0,0)`. CST816S e CST820 condividono l'indirizzo I2C ma hanno mappe
di registri diverse; il driver identifica il controller al boot e seleziona il layout. I
dettagli elettrici e i fallback sono in `2-Hardware.md` §2.2.

## 1.18 La voce vive su un server

Il firmware non contiene modelli linguistici né motori di sintesi: i task `voice` e `chat`
(§1.5) sono client HTTP. Tutta la catena passa dall'**URL del profilo attivo**:

| Cosa | Endpoint del server |
|---|---|
| chat | `POST /v1/chat/completions` |
| sintesi (pagina Voce) | `POST /generate` con `{text, profileId, language}` (audio in base64, streaming) |
| trascrizione | `POST /transcribe` (multipart) |
| push-to-talk | `POST /v1/voice/chat` (multipart: STT + LLM + TTS in una chiamata) |
| TTS delle notifiche | `POST /v1/audio/speech` |
| catalogo modelli / voci | `GET /v1/models` · `GET /profiles` |

Il server può essere un provider cloud (serve una chiave) oppure un **server locale**: la
scelta documentata è [AiLocalVoiceServer](https://github.com/marcoand75/AiLocalVoiceServer),
un server multimodale self-hosted in C#/.NET 10 con la stessa superficie API e una app
Android nativa che lo esegue sul telefono — percorso **offline, senza abbonamenti e senza
servizi a pagamento**. Configurazione, verifica e limiti sono in
**10-Sintesi-vocale-locale.md**; le route del robot sono in `5-API-HTTP.md` §5.7.

La conseguenza architetturale: le spese di memoria e CPU del device restano quelle di
oggi (il task `voice` è 24 KB e one-shot), mentre **il costo, la privacy e la disponibilità
del servizio voce dipendono da chi risponde sulla porta 17500**. Se quel server è spento o
irraggiungibile, il robot degrada: la notifica resta testo, la chat scrive l'errore, il
firmware non si blocca.

### 1.18.1 La scoperta del server (mDNS)

L'URL del profilo è un indirizzo: se il telefono cambia IP o il PC si spegne, il link si
spezza. Per questo il firmware sa **cercare** il server sulla rete: `src/net/Mdns.cpp`
interroga il servizio DNS-SD `_ailocalvoice._tcp` (il nome che annuncia
AiLocalVoiceServer, con il record TXT `name`, `port`, `ip`, `version`, `platform`, `api`).

Il nome del servizio è `_ailocalvoice._tcp` e non `_ailocalvoiceserver._tcp`: l'etichetta
di un tipo DNS-SD può essere lunga al massimo 15 byte ("ailocalvoice" è 13,
"ailocalvoiceserver" è 18) e ogni publisher vero (NsdManager, zeroconf, Avahi)
rifiuta un nome più lungo. Il TXT viaggia in **un solo record** con una stringa
"chiave=valore" per chiave (la forma standard): l'ESP-IDF ricava un item per ogni
stringa del record, mentre un record per chiave viene troncato al primo. Il TXT che
accompagna l'annuncio è già nella risposta del browse: la query TXT dedicata (unicast)
serve solo quando il server non lo manda. Il server che risponde alla query lo fa in
unicast (bit QU): è la via affidabile, l'annuncio periodico è la seconda.

| Decisione | Come |
|---|---|
| **Quando** | la query gira in un task dedicato (`mdns`, 6 KB): blocca fino a 10 s e non deve fermare il vetro. Il browser della rete parte e finisce con il link Wi-Fi (`Net::connected()`) |
| **Ogni quanto** | in continuazione: una query ogni 10 s (più la breve pausa tra due query), più la ricerca forzata dal web (`POST /api/assistant/discover`) |
| **Chi risponde** | prima i **profili configurati** (se sono attivi e rispondono restano loro), altrimenti il **server scoperto**: il robot prova in ordine i server trovati e usa il primo che accetta la connessione (una prova TCP di 300 ms, cache 12 s) |
| **Dove si inserisce** | `activeChatProfile()` (chat), `voiceProfile()` (voce, STT, PTT) e `Notifier::ttsProfile()` (notifiche): il server scoperto parla lo stesso contratto di un profilo, quindi basta la base (`http://<ip>:<porta>`) |
| **L'interruttore** | NVS `assist/discover`, mostrato nella pagina Assistente (pannello **Auto discovery (mDNS)**) |

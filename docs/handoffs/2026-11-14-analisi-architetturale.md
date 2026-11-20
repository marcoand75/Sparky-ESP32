# Analisi architetturale e piano di ristrutturazione

> **Snapshot storico — superseded (2026-11-20).** Il piano descrive lo stato del
> 14/11/2026 e non è il contratto vigente del firmware. La documentazione corrente è in
> [`../1-Architettura.md`](../1-Architettura.md), [`../5-API-HTTP.md`](../5-API-HTTP.md) e
> [`../8-Limiti-e-aperto.md`](../8-Limiti-e-aperto.md).


Data: 2026-11-14
Commit di partenza: `f00c7d6` (build OK — RAM 48.9% / 160280 B, Flash 36.9% / 2322394 B)
Target: Waveshare ESP32-S3-Touch-AMOLED-1.8 (ESP32-S3, 368×448 CO5300 QSPI, CST820, ES8311, QMI8658, AXP2101, PCF85063A)

---

## 0. Verdetto in una riga

Il progetto **non ha un difetto di funzionalità**: ha un difetto di **confine**. Oggi `main.cpp` è il loop, l'host delle app, il router dell'input, il compositore della faccia e il client dell'assistente; `WebService.cpp` è il server HTTP, il motore MP3, la libreria musicale, il motore vocale, il file manager e il generatore di statistiche. Ogni app è un oggetto statico sempre in RAM che si limita a *disegnare*, mentre le risorse vere (buffer, task, handle SD) appartengono a singleton globali. Il risultato è che "una app alla volta" è vero per il *disegno* ma falso per la *memoria*.

La ristrutturazione consiste nel rendere esplicito quel confine, non nel riscrivere le funzionalità.

---

## 1. Inventario frontend (vetro)

| Schermata | File | Stato | Risorse proprie |
|---|---|---|---|
| Faccia (espressioni, atti, umore) | `face/FaceEngine.*`, `face/Acts*.cpp` | sempre attiva | nessuno heap: solo membri statici (~700 B) + tavole in flash |
- Launcher | `ui/Launcher.*` | app | nessuna |
- Info | `brain/InfoScreen.*` | app (overlay) | nessuna |
- Settings | `ui/Settings.*` + `ui/SettingsScreen` in `ui/Settings.cpp` | app | nessuna |
- Assistant | `ui/AssistantScreen.*` | app | nessuna |
- Music | `ui/MusicScreen.*` | app | `gB` 67 KB PSRAM, **mai liberato** |
- Gallery | `ui/GalleryScreen.*` | app | `buf_` 322 KB PSRAM, **mai liberato** |
- Diagnostics | `ui/Diagnostics.*` | app | nessuna |
- Wifi | `ui/WifiSetup.*` | app (hidden) | nessuna |

**Costanti verificati**: `FRAME_MS 33`, `TILE_PX 24`, framebuffer 368×448×2 = 322 KB (PSRAM, `malloc` con `CONFIG_SPIRAM_USE_MALLOC=1`), `BOOT_LEN 700 ms`, `LAUNCHER_LONG_MS 500`.

**Costo CPU**: la faccia costa ~28 ms/frame di *push* (tile dirty) + ~2 ms di render; le app costano 20-38 ms di draw. Il frame limiter è a 33 ms.

### 1.1 Problemi frontend

| # | Problema | Evidenza |
|---|---|---|
| F1 | `MusicScreen` include `../web/WebService.h` e chiama `WebService::musicPlayIndex/musicStop/isMusicPlaying` | `ui/MusicScreen.cpp:8,531,551,564` — la UI dipende dal server HTTP |
- F2 | `GalleryScreen` include `../web/WebService.h` (`photos/show`) | `ui/GalleryScreen.cpp:10` |
- F3 | `Settings` struct vive in `ui/Settings.h` ma è la configurazione di tutto il sistema | `ui/Settings.h:13` |
- F4 | `InfoScreen` è in `brain/` ma è una schermata | `brain/InfoScreen.h` |
- F5 | `DiagnosticsScreen` in `ui/` ma legge `AudioDiag` da `audio/` | `ui/Diagnostics.h:9` |
- F6 | 6 rami di input quasi identici in `main.cpp` | `main.cpp:1130-1236` |
- F7 | `drawTouchButtons` disegnata 9 volte nel loop | `main.cpp` 1132,1140,1163,1174,1185,1197,1209,1221,1236,1458 |
6. **F8: `face.update(now)` chiamato in 3 soli rami** (settings, launcher, wifi) — in music/gallery/diag/assistant il cervello si ferma | `main.cpp` 1155, 1224, 1246
6. **F9: `face.render` disegnato sotto ogni pagina** (`pushFrame` → `face.render`) e poi l'app ridisegna sopra | `main.cpp:746-760, 1453`

**Nota su F8/F9**: sono *volute* per il risparmio di CPU, ma il commento in `Settings.cpp:1153` dice "the robot keeps breathing behind the menu" e non è vero per music/gallery/diag. È un'incoerenza documentale, non un crash.

### 1.2 Cosa invece è già a posto
- `UiKit` fornisce header/footer/listRow/statusRow/bar/icon: lo stile è già condiviso.
- `UiTheme` centralizza colori e dimensioni.
- Il launcher è già dichiarativo (registry di 6 voci) e la mappa `AppId → schermata` è in `main.cpp`.

---

## 2. Inventario backend

| Modulo | File | Righe | Responsabilità |
|---|---|---|---|
| HTTP + HTML | `web/WebService.cpp` | 3806 | server, 49 route, pagina 33 KB, JS |
| MP3 library + decoder | `web/WebService.cpp` | (dentro) | `musScan`, `musPlay`, `mp3ConvTask` 64 KB, ID3, cover |
- Chat | `web/WebService.cpp` | (dentro) | `chatTask` 24 KB, `chatAsk`, `/api/chat` |
- TTS/STT | `web/WebService.cpp` | (dentro) | `voiceTtsTask` 20 KB, `/api/voice/*` |
- Impostazioni | `ui/Settings.cpp` + `web/WebService.cpp` (`readSettings/writeNvs`) | | **due implementazioni** |
- Rete | `voice/GeminiLive.cpp` (`ensureWifi`) | | WiFi dentro il trasporto AI |
- Metrics | `brain/Metrics.*` | 419 | ring + CSV + `/metrics` |
- Face/Brain | `face/*`, `brain/Brain.*` | | sempre attivi |

**Task sempre residenti al boot**: `loopTask` (64 KB stack), `listener` (6 KB), `player` (4 KB), `gemini` (24 KB), `mp3conv` (64 KB, creato al boot? no: creato su upload). Totale ~98 KB di stack interno.

**Task on-demand**: `music` (34 KB), `voice` (20 KB), `chat` (24 KB).

**Non c'è alcun mutex** su `SD_MMC` (grep `SemaphoreHandle|portMUX` → solo Metrics). Il lettore MP3 (`musicTask`), il loop (cover, gallery) e il web (fs, upload) leggono la SD in concorrenza.

### 2.1 Problemi backend

| # | Problema | Evidenza |
|---|---|---|
| B1 | `WebService.cpp` 3806 righe, 49 route, 182 static: 6 responsabilità in un file | `wc -l`, `grep -c '^static'` |
- B2 | Il **motore MP3 vive nel web server**: `musScan`, `musPlayIndex`, `mp3ConvTask`, `MUS_MAX 64`, `musNames`/`musPaths` (String array) | `web/WebService.cpp:1518+` |
- B3 | **Settings duplicato**: `Settings::load/save` (NVS) + `readSettings/writeNvs` (WebService) | `ui/Settings.cpp:31-38` vs `web/WebService.cpp` |
- B4 | **WiFi dentro GeminiLive**: `ensureWifi()`/`ensureWifi()` e `WiFi.begin` nel task del trasporto | `voice/GeminiLive.cpp` |
- B5 | Nessuna serializzazione SD | grep `portMUX` |
- B6 | `Settings::load()` non azzera i default prima di sovrascrivere | `ui/Settings.cpp:31` |
- B7 | `Config.h` contiene 90 `#define` di comportamento (non solo pin) → ogni modifica richiede rebuild | `Config.h` |
- B8 | `emulator/` non compila `../src/main.cpp` ( elenco SRC senza di esso) → l'emulatore non linka `setup()/loop()` | `emulator/Makefile:9-37` |
8. **B9: `BuildVersion.h` committato** ma generato da `extra_script.py` a ogni build | `git ls-files` + `extra_script.py`
8. **B10: `docs/handoffs/` e `vocat-eyes-amoled/data/` untracked** | `git status`
8. **B11: `data/app/chart.umd.min.js` (200 KB) duplicato di `src/web/ChartJs.h`** (PROGMEM) → doppio binario | `git status`, `ChartJs.h` 200 KB

---

## 3. Risposte alle due domande

### 3.1 La faccia (espressioni, brain) è un'app?

**No. È il guscio (shell/compositor), non un'app.**

Motivi, verificati nel codice:

- **Possiede l'unico framebuffer** (`Canvas::fb_`, 322 KB) e l'unico orologio di frame (`FRAME_MS`, `nextFrame`). Se la faccia fosse un'app, "nessuna app aperta" = schermo nero: esattamente ciò che non si vuole.
- **È il livello base del compositing**: `pushFrame()` disegna la faccia *sempre*, poi l'app ridisegna sopra (`main.cpp:1453-1456`). Le app sono *surface* sopra il guscio.
- **Il Brain è la macchina a stati** che decide l'umore e i timer (boredom 2 min, alone 10 min, sleep 45 min): deve girare anche quando un'app è aperta, altrimenti il robot "si spegne" dietro il menu.
- **Costo RAM trascurabile**: `FaceEngine` non ha heap (solo ~69 membri float/uint8), le espressioni e gli atti sono tabelle `const` in flash (Acts*.cpp ~105 KB di codice). Non c'è nulla da "rilasciare".
- **È l'interfaccia dell'assistente**: `brain.say()`, `MicIcon`, HUD, balloon sono disegnati dal guscio.

Quindi: **il face/brain è il runtime, non un'app.** Ciò che invece va reso esplicito è il *contratto*: `App::onOpen/onClose/onUpdate/onDraw/onKey` (già presente) e la regola "il guscio disegna sempre il face sotto, l'app sopra".

**Unica eccezione utile**: quando un'app copre tutto lo schermo in modo opaco (gallery, diag), si può *saltare* il render della faccia per risparmiare ~28 ms/frame. È un'ottimizzazione, non un cambio di modello.

**Alternativa considerata e scartata**: rendere la faccia un'app caricabile. Scartata perché: (a) serve comunque un guscio che possieda il framebuffer; (b) il Brain dovrebbe comunque girare in background; (c) si aggiungerebbe un cambio di stato senza guadagno di RAM (la faccia non ha heap).

**Alternativa B (parziale, da valutare)**: separare `FaceRenderer` (pure draw functions) da `FaceEngine` (stato). È già così: `FaceRenderer` è pure, `FaceEngine` ha lo stato. Non serve altro.

**Cosa invece va fatto**: spostare `Brain` e `FaceEngine` fuori da `main.cpp` in un `Shell` che possiede il loop, così `main.cpp` diventa setup+loop e il guscio è testabile.

**Q2: l'assistente vocale è un'app a parte?**

**No, è un servizio + una vista.** Tre pezzi distinti:

| Pezzo | Cosa | Dove |
|---|---|---|
| `VoiceService` | sessione Gemini Live (WS/TLS), profilo, retry | `voice/GeminiLive.*` + `voice/Talk.*` |
- `VoicePipeline` | catena REST: record → STT → chat → TTS → audio | **oggi dentro `WebService.cpp`** |
- `AssistantScreen` | la pagina di stato/config | `ui/AssistantScreen.*` |

Motivi:
- Il **PTT** (tasto destro) e la **wake word** devono funzionare *mentre un'altra app è in primo piano*: non possono essere un'app che si apre e chiude.
- Il **microfono e l'altoparlante sono risorse esclusive**: la pipeline è un servizio con un arbitro (`listener_->setMuted`), non una schermata.
- La **faccia è l'interfaccia dell'assistente** (balloon, HUD, mic icon, espressioni listening/speaking) — esattamente come l'utente ha chiesto ("integrata con face per le interfacce").

Quindi: **assistente = servizio (headless) + vista (la faccia) + app di configurazione (AssistantScreen)**. La catena REST va spostata fuori da WebService in `voice/VoicePipeline` e riusata sia dal web sia dal PTT.

**Q3: come organizzare tutto?**

Vedi §4.

---

## 4. Architettura proposta

```
src/
  main.cpp              ~120 righe: setup() + loop() → Shell
  kernel/
    Shell.{h,cpp}       loop, frame clock, ctx, app switch, backlight, push
    Input.{h,cpp}       tasti frontali/laterali → KeyEvent (una sola mappa)
    Config.{h,cpp}      struct Config + load/save (NVS + /config.json)
    Log.{h,cpp}         printf su seriale + ring (sostituisce i Serial sparsi)
  services/
    Net.{h,cpp}         WiFi: 4 stati, retry con backoff, IP, RSSI, badge state
    Audio.{h,cpp}       Player + Listener + Spectrum + Codec (già esistente, da spostare)
    Assistant.{h,cpp}   GeminiLive + Talk + VoicePipeline (record→STT→chat→TTS)
    Library.{h,cpp}     MusicLibrary (scan, ID3, cover) + decode task
    Metrics             (esistente)
  ui/
    UiKit, UiTheme      (esistenti)
    Launcher, Settings, Gallery, Music, Info, Assistant, Diag, Wifi
  web/
    HttpServer.{h,cpp}  server + routing (49 → 12 route, un handler per dominio)
    Api/{system,fs,music,assistant,voice,photos,diag,config}.cpp
    Page.{h,cpp}        HTML (33 KB, in un file separato)
  face/  (esistente, invariato)
  hw/    (esistente, invariato)
```

**Regola d'oro**: `services/` non conosce `ui/`; `ui/` conosce solo `services/` (per stato) e `shell` (per il ciclo); `web/` conosce solo `services/` e `shell`. `main.cpp` conosce tutti (composition root).

**Perché non un vero "processo per app"**: su ESP32 non c'è MMU/processi; l'isolamento è a livello di *ownership* (chi alloca libera) e di *task* (una coda di eventi per app). Un task per app costerebbe 6-34 KB di stack ciascuno (oggi 4 task = 98 KB): con 9 app non ci sta.

**Perché non "app come librerie caricate da SD"**: il codice sta in flash (XIP), non in RAM; caricarlo da SD non fa risparmiare RAM, solo flash. Il risparmio vero è **liberare i buffer PSRAM** (322 KB gallery, 128 KB rec, 67 KB music, 176 KB gemini) — che è già il modello giusto, va solo reso esplicito e completo.

**API per app** (come chiesto): `/api/app/{id}` (GET stato, POST comando). Già esiste; va esteso a tutte le app con uno schema uniforme:
```json
GET /api/app/music  -> {"id":"music","state":"playing","track":"...","pos":12,"dur":210,"vol":35}
POST /api/app/music {"cmd":"play|pause|next|prev|stop|volume","arg":...}
```

**Config su SD**: `/config.json` con sezioni `net`, `audio`, `display`, `assistant`, `apps`, `logging`. Scrittura atomica (tmp+rename), fallback NVS. Un solo `ConfigStore::get/set`.

**Tasti standardizzati**: una sola `enum Key { LEFT, OK, RIGHT, BACK, HOME }` e una tabella `AppKeyMap[appId][key] → azione`. Oggi ogni ramo ha la sua switch.

**Rete sempre attiva**: `Net` con 4 stati e retry 6 tentativi/backoff, poi FAILED. Badge in alto a destra su ogni pagina (già fatto).

---

## 5. Piano per passi

Ogni passo: build OK + boot test 5× + una verifica funzionale documentata.

| Passo | Contenuto | File | Verifica |
|---|---|---|---|
| 0 | **Pulizia**: `BuildVersion.h` untracked + `.gitignore`, `data/` ignorato, `docs/handoffs` committato | `.gitignore`, `docs/` | `git status` pulito |
4. **P1 — Contratto App**: `src/app/App.h` (`AppId`, `AppKey`, `AppCtx`, `App`), `src/app/Registry.{h,cpp}`. Le 6 app esistenti restano classi, ma il dispatch passa dal registry | `src/app/*`, `main.cpp` | `apps` seriale elenca 6 app; ogni app apre/chiude |
5. **P2 — Rilascio risorse**: `MusicScreen::release()` libera `gB`, `GalleryScreen::release()` libera `buf_`; `onClose` di ogni app; `stopMusicTask` elimina il task | `ui/MusicScreen.*`, `ui/GalleryScreen.*`, `web/WebService.cpp` | `heap` prima/dopo open/close di ogni app: `largest` torna al valore di riposo |
6. **P3 — Config**: `src/core/Config.{h,cpp}` con `/config.json` (SD) + NVS cache; `Settings` → `Config`; `readSettings/writeNvs` di WebService rimossi | `src/core/Config.*`, `ui/Settings.*`, `web/WebService.cpp` | `GET /api/config` + modifica JSON da PC + reboot mantiene i valori |
7. **P4 — Net**: `src/net/Net.{h,cpp}` 4 stati + retry 6/backoff + `NetBadge` in alto a destra su ogni pagina; `GeminiLive` non gestisce più WiFi | `src/net/*`, `voice/GeminiLive.*`, `ui/NetBadge.*` | `/api/net` 4 stati; `net` seriale; badge su ogni app |
5. **P5 — Tasti/UI**: `Key` enum + `KeyMap` per app; footer comune (`UiKit::footer`) su ogni app; header comune | `src/app/InputMap.*`, `ui/UiKit.*` | ogni app risponde a LEFT/RIGHT/OK/BACK allo stesso modo |
6. **P6 — API per app**: `/api/app/<id>` GET/POST con schema uniforme; `/api/apps` lista | `web/Api*.cpp` | `curl /api/app/music`, `curl -X POST /api/app/music -d '{"cmd":"play"}'` |
7. **P7 — Split WebService**: `web/HttpServer` (transport), `web/Api/{system,fs,music,assistant,voice,photos}.cpp`, `web/Page.h`; `MusicLibrary` e `VoicePipeline` estratti | `src/web/*`, `src/services/*` | build OK; tutte le 49 route rispondono come prima |
8. **P8 — Boot minimale**: `setup()` inizializza solo display+touch+PMU+SD+config; audio/net/gemini/web lazy dopo la prima frame | `main.cpp` | boot < 1.2 s; `heap` a riposo ≥ 100 KB |
12. **P9 — Emulatore**: aggiungere `../src/main.cpp`, `UiKit`, `Launcher`, `MusicScreen`, `GalleryScreen`, `AssistantScreen`, `Diagnostics`, `NetBadge`, `Perf`, `Metrics` al Makefile; stub per WiFi/SD | `emulator/Makefile` | `make -C emulator` linka e disegna |
13. **P10 — Cleanup**: `BuildVersion.h` in `.gitignore` + `git rm --cached`; `data/` ignorato; `docs/` committato | `.gitignore`, `docs/` | `git status` pulito |

**Ordine consigliato**: P0 (già fatto) → P1 → P2 → P3 → P4 → P5 → P6 → P7 → P8 → P9 → P10. Ogni passo è indipendente e verificabile; P7 è il più grande e va fatto per ultimo (dopo che i confini sono chiari).

---

## 6. Rischi e alternative

| Rischio | Impatto | Mitigazione |
|---|---|---|
- Il refactor di `WebService.cpp` (3806 righe) è il più rischioso: 49 route, 182 static, HTML 33 KB | regressioni su tutte le API | farlo per dominio, una route alla volta, con test `curl` per dominio |
- `SD_MMC` senza mutex: la gallery + music + web possono leggere insieme | corruzione/crash | introdurre `SdLock` prima di P4, e una sola lettura per volta |
- `face.render` sotto ogni app costa ~28 ms/frame | se lo si rimuove, il confronto visivo peggiora | render condizionale: solo se l'app non è full-bleed |
- Il boot con `SD_MMC.begin` 5 s timeout: se la SD è assente il boot aspetta 5 s | boot lento | timeout ridotto + fallback LittleFS |
- `emulator/` stale: non compila src/main.cpp | nessuna verifica UI senza hardware | P9, oppure rimuovere l'emulatore e affidarsi al test su device |

**Alternative valutate e scartate:**
- **Task per app** (isolamento vero): 9 app × 8-34 KB stack = 200+ KB, impossibile su 512 KB SRAM con WiFi+TLS.
- **App come plugin ELF su SD**: no MMU, XIP da flash; nessun risparmio RAM; complessità enorme.
- **Un solo task + coroutine (protothreads)**: possibile per la UI, ma il decoder MP3 e TLS hanno bisogno di stack propri; si guadagna poco.
- **WebView su LittleFS invece di PROGMEM**: la pagina è 33 KB, in flash (PROGMEM) è già ottimale; su LittleFS sarebbe più lenta e consumerebbe la partizione.

**Cosa NON va toccato** (per esplicito vincolo dell'utente):
- `hwBoardInit()` e la sequenza I2C/PMU/display: invariati.
- La temporizzazione I2C (commit 91a909c).
- La critical section di `Metrics::record()` (commit b4b2f80).
- `mp3_decoder_task` a priorità 1 (decode ~4 ms).
- `sdkconfig.defaults` (nessun effetto).

---

## 7. Cosa NON fare

- Non riscrivere `FaceEngine`/`Acts`/`Expressions`: sono 105 KB di codice in flash, funzionanti, e non consumano RAM.
- Non introdurre `new`/`malloc` nel loop (frammentazione).
- Non spostare il framebuffer in PSRAM con `malloc` esplicito: è già in PSRAM e `malloc` è deterministico con SPIRAM_USE_MALLOC.
- Non aggiungere un task per la UI: ~28 ms di render + 27 ms di push stanno in 33 ms; un task dedicato aggiungerebbe solo 8-16 KB di stack.
- Non cambiare `FRAME_MS` senza misurare `Perf::S_DRAW`/`S_PUSH`.

---

## 8. Metriche di successo

| Metrica | Oggi | Target |
|---|---|---|
- `main.cpp` righe | 1392 | < 200 (solo setup/loop → Shell) |
- `WebService.cpp` righe | 3806 | < 600 (routing + HTML) + 8 file Api |
- Task stack interni totali | ~142 KB | < 90 KB (task on-demand) |
- Heap interno a riposo | 103 KB | ≥ 130 KB |
- `largest` blocco | 55 KB | ≥ 90 KB (TLS 30 KB + margine) |
- Tempo di boot | ~1.5 s | < 1.2 s |
- App con `onClose` che libera | 0/6 | 6/6 |
- Punti di verità per i setting | 3 | 1 (`/config.json` + NVS cache) |
- Route API | 49 | 49 (invariate) + `/api/app/*`

## 9. Avanzamento (aggiornato al 2026-11-14)

| Passo | Stato | Commit | Note |
|---|---|---|---|
| 0 — gitignore/BuildVersion | fatto | `b4b2f80` | |
| 1 — contratto `App` + registry | fatto | `a13ee1d` | `AppId/App/Registry`, `kApps[8]`, dispatch unico |
| 2 — risorse on-open/on-close | fatto | `d8116be` | `release()` per player (~322 KB) e galleria (~32 KB); task vocali on-demand |
| 3 — config JSON su SD + NVS | fatto | `d98d42d` | `/config.json`, cache NVS, API |
| 4 — servizio rete a 4 stati | fatto | `047089c`, `8d9e57b` | `Net`, `NetBadge`, scan e retry |
| 5 — tasti/UI standardizzati | fatto | `afd506c` | `app/InputMap.*`: una tabella per nome e significato; `KEY_BACK` consegnato all'app; footer/header già unici (`UiKit`) |
| 6 — API per ogni app | fatto | `afd506c` | schema unico + `state` per ogni app, comandi `action|cmd|key` con `arg` |
| 7 — pulizia duplicati F8/F2 | fatto | — | `UiKit`, `FaceRenderer`, enum di `AppId` |
| 8 — heap/timings | non iniziato | — | richiede P9 |
| 9 — `SdMutex` | non iniziato | — | la scrittura della config ora è protetta, il resto no |
| 10 — BLE con guard heap | bloccato | — | BLE + WiFi non convivono (heap) |
| 11 — emulatore | bloccato (P6) | — | Makefile non compila `main.cpp` e metà `src/` |

### Vincoli scoperti durante la verifica (da non dimenticare)

- **`SD_MMC::rename()` non funziona su questo core**: il VFS FAT non lo implementa, torna
  sempre `false` (la prova era `config.json.tmp` fermo sulla scheda e `config.json`
  mai riscritto). La scrittura "atomica" del piano non è ottenibile: `Config::saveToSd`
  scrive il temporaneo e poi lo **copia** sulla destinazione, infine lo cancella.
- **Il WebServer di questo build aspetta il timeout del body** su una POST con corpo JSON
  (~10 s): i comandi dell'API per app accettano quindi la query string
  (`?cmd=next&arg=2`), che è immediata; il corpo JSON funziona ma è lento (stesso motivo
  per cui `/api/chat` prende il testo in query).
- **`portENTER_CRITICAL` non va tenuto su I/O lento**: la config lo teneva per tutta la
  scrittura SD (interrupt off per decine di ms). Ora c'è un mutex; `Metrics` resta
  l'unico utente di una critical section (copia dell'anello, breve).
- **`NetBadge::stateColor()` tornava `uint16_t`**: i colori a 24 bit venivano troncati
  (0x35E07A → 0x00E07A), cioè il verde perdeva il rosso su ogni pagina.
- **La porta di iniezione** (`/api/input/tap`) non impostava `touching`: disegnava il
  gesto ma non poteva premere i tre tasti del vetro, quindi il telecomando via web non
  guidava le pagine.

### API per app: schema

```
GET  /api/app                -> [ {id,title,api,hidden,active,state}, ... ]
GET  /api/app/<id>           -> {ok,id,title,api,active,state, ...campi dell'app}
POST /api/app/<id>[?cmd=..&arg=n]
                             -> {ok,app,action,used,state}
```

`state` è la parola che dice cosa fa la pagina: `closed`, `playing`, `paused`, `stopped`,
`slideshow`, `photo`, `busy`, `idle`, `launcher`, `setup`, `open`. |
## 10. Player, heap e layout (2026-11-14, secondo giro)

### Il player non partiva affatto
`music: task create failed (heap ..., largest 31732)`: il task di decodifica (34 KB di stack)
veniva creato al primo "play", quando l'heap interno è già frammentato (68 KB liberi, 30 KB
nel blocco più grande). Ora:

- il task è **creato nel setup** (`WebService::attach` + `musicWarm`), dove l'heap è ancora
  intero (53 KB in un blocco), ed è **uno per ogni brano**: aspetta `gMusicPlaying` invece di
  uscire (`stopMusicTask` non lo cancella più);
- i buffer del decoder (`inBuf`, `pcm`, `mono`, `outBuf`, 16 KB) sono in **PSRAM**: l'heap
  interno passa da 33 KB/17 KB a 80 KB/39 KB liberi;
- `MUSIC_STACK` 34816 → **28672**: con il canary la misura è 25348 B usati (9468 liberi su
  34816), e 34 KB non entra più nel blocco frammentato. Il canary ha subito respinto un
  tentativo a 20 KB (`Stack canary watchpoint triggered`);
- `musicReleaseTask()`: il decoder viene **cancellato quando parte l'assistente** (22 KB di
  stack vocale + TLS non ci stanno insieme) e ricreato al play successivo.

### Pagine: quattro bug di disegno
- **Impostazioni vuote**: `draw()` faceva `c.clear()` *prima* del controllo "nulla è
  cambiato" e poi usciva: ogni frame pushava una pagina bianca e la lista appariva solo nel
  frame in cui qualcosa cambiava.
- **Il badge di rete copriva il testo a destra dell'header** (il contatore `n/tot`, la X di
  chiusura del player) su ogni pagina: l'header ora riserva `BADGE_W` (13 FU) e il badge
  tiene l'angolo.
- **Il footer della galleria era a 104 FU**, cioè dietro i tre tasti (la barra parte a 89.9):
  la striscia è 74..111 e l'hint è a 83.
- **BOTTOM era 66** mentre la barra parte a 89.9: 23 FU morti in fondo a ogni pagina. Ora
  `BOTTOM = 86`, `FOOTER_Y = 82` e le liste si fermano a `LIST_BOTTOM` (78), così una riga non
  viene mai letta come parte dell'hint (le impostazioni passano da 4 a 6 righe, il launcher
  da 4 a 5).

### Player: gerarchia visiva
Cover 40 → 52 FU, titolo su due righe, stato in italiano ("in riproduzione", "in pausa",
"fermo"), progresso/tempi/volume distribuiti sulla pagina invece che nel primo terzo.

### BLE
Il guard è sul **blocco contiguo** (60 KB), non sul totale libero: con 70 KB liberi e 31 KB in
un blocco l'init riusciva e lasciava la scheda incapace di far partire il decoder.

### Verifica
- Build OK (RAM 48.9%, Flash 37.0%), boot `5/5` puliti.
- Player: play/pause/next, `pos 30/188 s`, titolo ID3 "Bancomat", cover estratta.
- Foto: 64 immagini, `index/count`, foto a tutto schermo.
- API: `/api/app/<id>` con `state` per ogni app (`playing`, `photo`, `closed`, ...).
- Screenshot: `temp/shots/*.png` (una per pagina, intera e a metà risoluzione).

### Resta aperto
- L'APR (assistente) parte e la TTS parte, ma il giro completo (~25 s) è ancora al limite:
  con il decoder residente la TLS passa solo perché il decoder viene rilasciato; se il brano
  era in riproduzione si interrompe.
- P9 (`SdMutex`), P8 (heap/TLS), P6 (emulatore) restano le voci aperte del piano.

## 11. Settimo giro: prestazioni misurate e pagine (2026-11-14)

### Strumento: `/api/perf`
Restituisce fps, media/max per stadio (sensors, brain, face, web, push, decode, draw), heap,
blocco più grande e PSRAM. Serve perché il seriale, se non drenato, **bloccava il loop per
1.4-4 s** (misurato): `Serial.setTxTimeoutMs(0)` e il monitor non cambia più la velocità.

### Misure (dopo)
| pagina | fps | push | heap | largest |
|---|---|---|---|---|
| faccia | 20 | 21 ms | 88 KB | 45 KB |
| launcher | 30 | 15 ms | 88 KB | 45 KB |
| galleria | 30 | 15 ms | 88 KB | 47 KB |
| player | 24 | 22 ms | 50 KB | 31 KB |

Il decoder è ora una **risorsa del player**: `mp3dec_t` fuori dallo stack, `MUSIC_STACK` 22 KB,
creato al primo play e rilasciato alla chiusura dell'app (o quando serve all'assistente).
A riposo l'heap passa da 65/31 KB a **88/45 KB**.

QSPI da 40 a **80 MHz**: push 27 → 21 ms.

### Il tile-diff parziale non si può fare (due tentativi)
`endFrame()` + XOR (30 ms → 8 ms di push) lasciava **scie** sul vetro: `clear()` deve
cancellare ciò che l'ultimo frame ha disegnato, e il modello XOR lo dimenticava. Tornati alla
semantica originale ("toccato in questo frame o nel precedente"): il vetro non mostra mai un
frame non disegnato. È la scelta giusta: la correttezza prima dei fps.

### Pagine
- **Player**: play/pausa/next, `pos 30/188 s`, titolo ID3, cover in riproduzione (prima
  appariva solo in pausa: `ensureLoaded` marcava "fatto" anche quando la lettura SD falliva),
  **tap sulla cover → schermo intero** con **equalizzatore** (lo spettro era disegnato con
  `sy*FU_PX` invece di `toPxY(sy)`: finiva sopra la copertina, e a 83..111 era dietro i tasti).
- **Galleria**: 64 foto, **doppio tap = schermo intero** (finestra 300 → 400 ms: la misura
  dava 302 ms con la latenza di iniezione), un tap esce, lo zoom con UP/DOWN risponde.
- **Impostazioni**: la riga del volume cambia e salva (20 → 30 con OK, verificato su SD e NVS).
- **Info**: pagina leggibile (etichette MUTED, valori OK).
- **Launcher/diag/assistente**: disegnano e rispondono.

### Resta aperto
- **Stream video**: la connessione al sorgente funziona, ma `http://85.8.92.1/record/current.jpg`
  è un **singolo JPEG**, non un multipart/x-mixed-replace: il parser MJPEG non riceve frame.
  Per una webcam "snapshot" serve una modalità a polling (riconnessione periodica).
- **Assistente**: il grosso del giro (TTS + LLM) è ancora ~25 s e con il player in riproduzione
  il brano si interrompe (il decoder cede l'heap).
- P9 (`SdMutex`), P6 (emulatore).

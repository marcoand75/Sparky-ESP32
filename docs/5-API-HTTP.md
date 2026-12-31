# 5. API HTTP

Base: `http://<ip>/` (default `<SPARKY_IP>`). Nella modalità web normale il server è
**sempre attivo** (anche a schermo spento e con un'app aperta). L'unica eccezione è la
modalità BLE esclusiva selezionata al boot: in quel caso il web non viene avviato.
Risponde in JSON, `Connection: close`, un client per volta. Le route sono registrate in
`WebService::begin()` (`src/web/WebService.cpp`).

**Nota importante**: le POST con corpo JSON costano ~10 s su questo WebServer (aspetta il
timeout del body). Dove esiste, si preferisce la **query string**: il corpo JSON funziona ma
è lento. Le POST senza corpo (`/api/app/music`, `/api/net/retry`) sono immediate.

## 5.1 Stato del device

| Route | Metodo | Cosa |
|---|---|---|
| `/api/info` | GET | `device, fw, uptime, heapKb, heapMinKb, psramKb, rtcValid, time, netOk, ip, rssi, ssid, sdTotalMb, sdUsedMb, screenOn, lowPower, cpuMhz, battValid, battPct, battMv, battMa, battCharging, battUsb, battEtaMin, battRate, batteryValid, batteryPct, batteryMv, charging, imuValid, micLevel` — `battEtaMin` è −1 a USB collegato o in carica, altrimenti i minuti stimati; `battRate` è la pendenza di scarica appresa (%/h, 0 = non ancora nota) |
| `/api/serial` | GET | stato della console USB CDC e della porta seriale |
| `/api/pmu` | GET | registri AXP2101 `0x00..0x3F` in esadecimale |
| `/api/perf` | GET | `ok, perf, heap, heapMin, largest, psram, psramLargest` — la misura delle prestazioni (fps, per-stadio, heap, blocco più grande) |
| `/api/stats` | GET | `uptime, heap, rssi, ip, sd, lines, types` (i contatori di `Metrics`) |
| `/api/stats/export` | GET | il CSV dei metrics |
| `/api/power` | GET | PMU: tensione/corrente/batteria |
| `/api/diag` | GET | l'autodiagnosi audio (PA, DAC, mute) |
| `/api/reboot` | POST | riavvia (la risposta parte prima dello spegnimento) |

Esempio:

```json
GET /api/perf
{"ok":true,"perf":"perf: frame avg 49385 us max 60062 us (20 fps) | sensors 2342/3337 ...",
 "heap":87352,"heapMin":85264,"largest":45044,"psram":5201828,"psramLargest":5111796}
```

## 5.2 La rete

| Route | Metodo | Cosa |
|---|---|---|
| `/api/net` | GET | `state, connected, ssid, ip, rssi, attempts, maxAttempts, saved…` |
| `/api/net/retry` | GET/POST | riprova dopo un `FAILED` |
| `/api/net/forget` | GET/POST | dimentica la rete e torna a `IDLE` |
| `/api/wifi/scan` | GET/POST | avvia la scansione; GET di nuovo per `done,busy,nets[{ssid,rssi,open}]` |
| `/api/wifi/saved` | GET | le reti salvate |
| `/api/wifi/connect` | POST | `{"ssid":"...","pass":"..."}` — connette e salva |
| `/api/wifi/save` | POST | salva una rete senza cambiare la connessione corrente |
| `/api/wifi/forget` | POST | dimentica una rete salvata (`?i=<indice>`) |
| `/api/wifi/use` | POST | **forza** la connessione a una rete già salvata (`?ssid=NAME`): la password resta sul device, e la scelta diventa `wifiLast` |

Gli stati: `IDLE`, `SCANNING`, `CONNECTING`, `CONNECTED`, `FAILED` (vedi `6-Rete.md`).

## 5.3 Un'app per volta (l'API "telecomando")

Schema unico:

```
GET  /api/version        -> {version:"1.2.0", build:"<git-sha>"}
GET  /api/app            -> [ {id,title,api,hidden,active,state}, … ]  (14 app)
GET  /api/apps           -> lo stesso (alias)
GET  /api/app/<id>       -> {ok,id,title,api,active,state, …campi dell'app}
POST /api/app/<id>       -> {ok,app,action,used,state}
```

- `<id>`: `launcher`, `music`, `gallery`, `gbc`, `news`, `stream`, `info`, `settings`,
  `assistant`, `diag`, `bruce`, `ble`, `wifi`.
- `state`: la parola che dice cosa fa la pagina — `closed`, `playing`, `paused`, `stopped`,
  `slideshow`, `photo`, `busy`, `idle`, `launcher`, `setup`, `open`.
- Una POST senza corpo equivale a `action=open`. `close`, `back` e `home` sono gestiti dal
  guscio; gli altri verbi (`left|prev`, `right|next`, `up|down`,
  `ok|play|pause|toggle|confirm|less|more|vol-|vol+|inc|dec`) aprono l'app richiesta se
  necessario e poi le inviano il tasto corrispondente.
- I parametri `action`, `cmd` e `key` sono sinonimi; `arg` indica quanti passi eseguire
  (1..20, default 1). La query string è la via rapida:
  `POST /api/app/music?cmd=next&arg=2`.

```json
POST /api/app/music?cmd=ok
{"ok":true,"app":"music","action":"ok","used":true,"state":"playing","playing":true,
 "paused":false,"index":0,"count":62,"track":"Bancomat","volume":52}
```

Campi per app: `music` → `playing, paused, index, count, track, volume`;
`gallery` → `index, count, slideshow`; `assistant` → `busy, hearing`;
`settings` → `volume, brightness, mp3Volume, voice`; `gbc` → `title, apu, audioFrames,
audioNonZeroFrames, audioPeak` con `state=browsing|playing`.

### BLE Scanner

Oltre ai tasti, la pagina `ble` accetta i comandi che non sono tasti (`appCommandHook` in
`src/main.cpp`): `scan`, `on`, `off`, `toggle`, `inspect`. Sono eseguiti in un task — la
risposta è immediata, il vetro continua a disegnare — e lo stato si rilegge da
`GET /api/app/ble`.

```powershell
Invoke-RestMethod "http://<SPARKY_IP>/api/app/ble?cmd=open" -Method Post
Invoke-RestMethod "http://<SPARKY_IP>/api/app/ble?cmd=scan" -Method Post
Invoke-RestMethod "http://<SPARKY_IP>/api/app/ble?cmd=on"    -Method Post
Invoke-RestMethod "http://<SPARKY_IP>/api/app/ble"           -Method Get
```

| cmd | Cosa | Risposta |
|---|---|---|
| `scan` | scansione di 5 s | `{"ok":false,"error":"scan busy"}` se la radio è spenta o una scansione è in corso |
| `on` / `off` / `toggle` | il radio switch **dal web**: non riavvia mai | `{"ok":true,"action":"toggle","queued":true}` (l'esito è nel `GET` successivo) |
| `inspect` | i servizi di un dispositivo (`?addr=`) | `{"ok":true,"action":"inspect","queued":true}` |

Campi del `GET /api/app/ble`: `active, page, state (off|idle|scanning), started,
radioState, scanning, busy, restart, inspecting, count, error, detail, device, services,
devices[]` con `name, addr, rssi, uuid, connectable`.

`error` è l'ultimo messaggio della pagina, **corto** (il footer del vetro ha 12 caratteri);
`detail` è lo stesso in forma completa, per il web. La differenza fra i due interruttori è
voluta: il vetro (riga "Bluetooth") **può riavviare** il device quando la radio non entra
(`bleEnabled=true`, la radio parte al boot prima del Wi-Fi), il web **non riavvia mai** e si
vede rifiutare la richiesta con `memoria KO`.

### Game Boy

```powershell
Invoke-RestMethod "http://<SPARKY_IP>/api/app/gbc?action=open" -Method Post
Invoke-RestMethod "http://<SPARKY_IP>/api/app/gbc" -Method Get
Invoke-RestMethod "http://<SPARKY_IP>/api/input/tap?x=64&y=80" -Method Post
Invoke-RestMethod "http://<SPARKY_IP>/api/input/button?btn=boot&kind=short" -Method Post
```

Le coordinate del tap sono in face unit. BOOT breve = A, PWR breve = B; una pressione
lunga di almeno 1000 ms su BOOT o PWR torna alla home. Le ROM sono cercate nella SD in
`/sparky/gbc`; i save sono scritti su LittleFS in `/sparky/gbc/<title>.sav`.

La stessa app si pilota anche a parole chiave (`cmd`), senza toccare il vetro. I comandi
sono risposti dalla pagina stessa (`appCommandHook` in `src/main.cpp`), con una eccezione:
`open`, `close`, `back` e `home` appartengono alla **shell**, che li risponde prima (sono
la "chiusura" e il "torna alla home") e quindi la pagina non li vede mai.

| `cmd` | `arg` | Cosa |
|---|---|---|
| `load` | indice della ROM (0..) | carica e avvia la ROM scelta |
| `library` | — | torna alla lista delle ROM (la pressione lunga di SELECT sul vetro) |
| `rescan` | — | rilegge la scheda (le ROM arrivate dopo l'ultima scansione); **non** interrompe un gioco in corso |
| `open` | — | porta la pagina sul vetro; **non** resetta il gioco in corso |
| `speed` | `1`, `3`, `6` | la velocità per un po' (2 s) |
| `a` `b` `start` `select` `up` `down` `left` `right` | — | i pulsanti del joypad: un impulso breve, perché il browser manda un click e non un dito fermo |
| `back` | — | come `library`: è il nome che l'emulatore e la prima versione del web usano (sul device arriva prima la shell, che chiude la pagina) |

Nel picker le frecce (`up`/`down`/`left`/`right`) spostano la selezione invece di premere i
tasti del gioco; `arg` conta i passi (max 20) per i comandi che ripetono.

```powershell
# sceglie la 1ª ROM (indice 0) e la avvia
Invoke-RestMethod "http://<SPARKY_IP>/api/app/gbc?cmd=load&arg=0" -Method Post
# torna alla libreria (la pagina resta sul vetro)
Invoke-RestMethod "http://<SPARKY_IP>/api/app/gbc?cmd=library" -Method Post
# rilegge la scheda
Invoke-RestMethod "http://<SPARKY_IP>/api/app/gbc?cmd=rescan" -Method Post
# la shell: chiude la pagina (come la pressione lunga sui tasti laterali)
Invoke-RestMethod "http://<SPARKY_IP>/api/app/gbc?cmd=back" -Method Post
```

La risposta è sempre un JSON piccolo: `{"ok":true,"action":"load","index":0}`.

Ogni comando Game Boy **sveglia il vetro**: il firmware chiama `screenMgr.wake()` prima di
eseguire il comando, quindi accende il display e riattiva la radio Wi-Fi. Senza questo, un
comando arriverebbe a un device in standby e sembrerebbe non fare nulla (HTTP 200 senza
effetti). Anche la sola lettura dello stato (`GET /api/app/gbc`) vale come attività: una
scheda Game Boy aperta nel browser tiene viva la radio con la lettura periodica, senza
richieste di keep-alive aggiuntive. Dettagli in `1-Architettura.md` §1.16.

Lo stato della pagina (`GET /api/app/gbc`) vale `closed` quando la pagina non è sul vetro,
`browsing` quando è aperta sul picker delle ROM e `playing` quando un gioco gira. La
libreria (`roms[]`, con nome e dimensione di ogni ROM) arriva **solo** con la pagina aperta:
a pagina chiusa il device risponde `{"ok":true,...,"state":"closed"}` e nient'altro.

L'audio è diagnosticabile dagli stessi campi dell'app:

```json
GET /api/app/gbc
{"ok":true,"id":11,"title":"Game Boy","api":"gbc","active":true,"state":"playing",
 "gameTitle":"ALIENS","sel":0,"count":15,"error":"",
 "apu":true,"audioFrames":403536,"audioNonZeroFrames":50272,"audioPeak":14322,
 "roms":[{"name":"Aliens.Thanatos.Encounter","size":1048576}, ...]}
```

`apu` è il bit 7 di NR52 (l'APU è accesa), `audioFrames` i campioni resi,
`audioNonZeroFrames` quelli non nulli, `audioPeak` l'ampiezza massima. Con `apu:true` e
`audioNonZeroFrames>0` il gioco sta suonando: per la prova completa (campioni usciti dal
codec) leggere `/api/diag` → `pPushed`, `i2sWritten`, `i2sTimeouts`, `codecOk`.

## 5.4 Schermo e input

| Route | Metodo | Cosa |
|---|---|---|
| `/api/screen.bmp` | GET | il framebuffer: BMP 368×448 24 bit, 494.646 B |
| `/api/screen.vlq` | GET | `?step=2..8` (default 4): lo stesso frame campionato, 92×112 ≈ 31 KB — per l'anteprima a 1 fps di `/control` |
| `/api/screen` | POST | `{"on":true|false}` — accende/spegne il pannello |
| `/api/input/tap` | POST | `?x=&y=` in **face unit** su tutto il pannello (`x 0..128`, `y −44,9..111`), inietta un tap; `&ms=900` tiene il dito giù quel tempo (un tocco sintetico: serve a provare il risveglio a 500 ms e i long-press) |
| `/api/input/button` | POST | `?btn=boot\|pwr&kind=short\|long` |

`/api/screen.bmp` è lo strumento di verifica del layout (si apre con un editor di immagini o
si analizza con `tools/shot.py`). `/api/screen.vlq` costruisce il frame in PSRAM e lo invia
**in un solo `sendContent`**: 230–600 ms per frame (l'invio riga per riga costava 1,5 s).
Entrambe le risposte sono a lunghezza fissa: dopo il corpo **non** deve uscire nessun altro
byte, altrimenti il browser segnala `ERR_CONTENT_LENGTH_MISMATCH` (è successo con una
`println()` di troppo: il file è già completo, ma la lunghezza dichiarata non coincide).
Il tap accetta valori float e viene rifiutato (400) solo fuori dal pannello: prima la
validazione era in pixel e la metà alta del vetro non era iniettabile.


## 5.5 Config, liste e livelli

| Route | Metodo | Cosa |
|---|---|---|
| `/api/config` | GET | export JSON read-only dei valori correnti; non contiene password |
| `/api/config` | POST | **disabilitato**, risponde 410 `whole-document config writes are disabled` |
| `/api/settings` | GET/POST | soli scalari e switch di sistema; il POST applica subito. `lang` = lingua del vetro, `webLang` = lingua della pagina (indipendenti, 0 = Italiano, 1 = English), `wifiOff` = minuti di radio Wi-Fi spenta dopo lo schermo (0 = mai), `notifySys`/`notifyTts`/`notifyMask` = notifiche di sistema, voce e categorie (bit 1 rete, 2 batteria, 4 errori, 8 info) |
| `/api/levels` | POST | `{"volume":n,"brightness":n,"mp3Volume":n,"voice":"Puck"}` — via veloce per i cursori |
| `/api/wifi/saved` | GET | reti salvate, senza password |
| `/api/wifi/connect` | POST | connette a una rete e salva la coppia SSID/password |
| `/api/wifi/forget` | POST | rimuove una rete salvata (`?i=<indice>`) |
| `/api/wifi/use` | POST | connette una rete già salvata (`?ssid=NAME`): la password non lascia il device; 404 se non è in elenco |
| `/api/notify` | POST | notifica all'utente: `{text, tts?, audioFile?, audioUrl?, audio?(base64), priority?}` → `{ok, id}`; 409 se la coda è piena |
| `/api/notify` | GET | `{active, current, queued, shown}` |
| `/api/notify/cancel` | POST | annulla il messaggio sul vetro (audio e typing si fermano), la coda prosegue |
| `/api/notify` | DELETE | svuota tutto |
| `/api/news` | GET/POST | articoli correnti / richiesta di aggiornamento |
| `/api/news/sources` | GET/POST | elenco e salvataggio dei feed in `/feeds.json` |
| `/api/streams` | GET | stream configurati, senza password |
| `/api/streams/save` | POST | aggiunge o modifica una voce di `/streams.json` |
| `/api/streams/delete` | POST | elimina una voce |

La persistenza è divisa in quattro file: `/system.json`, `/wifi.json`, `/feeds.json` e
`/streams.json`. `/api/config` è solo un export di compatibilità; le scritture sono
typed e scoped, così una scheda web obsoleta non può sovrascrivere un intero documento.
Le password Wi-Fi e stream non vengono mai restituite nelle risposte JSON.

## 5.6 Lettore MP3 e audio

| Route | Metodo | Cosa |
|---|---|---|
| `/api/music/list` | GET | i brani (`?path=/sparky/music`) |
| `/api/music/status` | GET | `playing, paused, pos, dur, cover, music, volume` |
| `/api/music/play` | POST | `{"path":"…"}` (o `{"index":n}`) |
| `/api/music/stop` | POST | stop |
| `/api/music/volume` | POST | `{"volume":0..100}` (il volume del MP3) |
| `/api/audio/list` | GET | i file audio generati (`/sparky/audio`) |
| `/api/audio/play` | POST | `{"name":"…"}` — un file audio in coda |
| `/api/audio/delete` | POST | `{"name":"…"}` |
| `/api/audio/cover` | GET | `?name=…` — la copertina di un brano |
| `/api/audio/status` | GET | `state, pct, name` del lettore di clip |
| `/api/audio` | POST | upload multipart di un WAV PCM (8/16/24/32 bit) in `/sparky/audio` |
| `/api/photos` | GET | la lista delle foto (`/sparky/photos`) |
| `/api/photos/list` | GET | lo stesso |
| `/api/photos/show` | POST | `?path=…` apre la galleria su quella foto |

## 5.7 Assistente e voce

| Route | Metodo | Cosa |
|---|---|---|
| `/api/assistant` | GET | `geminiConfigured, geminiKey, geminiActive, geminiConnected, activeId, profiles, discovery, discovered, discoveryError, lastScanMs` |
| `/api/assistant` | POST | salva chiave Gemini, profili, `activeId` e `discovery` (la scoperta automatica) |
| `/api/assistant/models` | POST | `{"url":"https://…","key":"…","path":"/v1/models"}` — catalogo OpenAI/Google |
| `/api/assistant/voicebox` | POST | `{"base":"https://…","what":"profiles\|models"}` |
| `/api/assistant/verify` | POST | `{"url":"…","key":"…","path":"…"}` — prova server e credenziali |
| `/api/assistant/discover` | GET/POST | la lista dei server trovati (`servers`) e chiede una ricerca (`asked`) |
| `/api/assistant/start` / `stop` | POST | avvia/ferma l'assistente |

La pagina Assistente mostra il profilo attivo due volte: una pillola "in uso: NOME" nel
titolo del pannello Profili e il contrassegno **IN USO** sulla riga (i profili in NVS
non hanno un campo `active`: è la pagina che confronta `activeId`). Il pulsante **Usa** di una
riga scrive `{"activeId":...}` e ricarica; la riga attiva non ha il pulsante.

### 5.7.1 La scoperta automatica (mDNS)

Il pannello **Auto discovery (mDNS)** della pagina Assistente accende la ricerca dei server
che annunciano il servizio DNS-SD `_ailocalvoice._tcp` (AiLocalVoiceServer su PC o
Android). Con l'interruttore acceso:

- i **profili configurati** hanno la precedenza: se sono attivi e rispondono, il robot li
  usa (chat, voce, STT, PTT) e non cambia nulla (per Gemini la chiave è la prova: con la
  chiave salvata Gemini resta la scelta, senza chiave subentra la scoperta);
- se non ce ne sono, se sono disattivati o se non rispondono, **subentra il server
  scoperto**: il robot prova in ordine i server trovati e usa il primo che accetta la
  connessione;
- il server scoperto parla lo stesso contratto di un profilo (`/v1/chat/completions`,
  `/generate`, `/transcribe`, `/v1/voice/chat`, `/v1/audio/speech`), quindi la catena
  voce funziona senza toccare nulla.

La ricerca gira in un task dedicato (`src/net/Mdns.cpp`): la query mDNS blocca fino a 10
secondi e non può fermare il vetro. Il browser della rete va in continuazione (una
query ogni 10 s: la finestra è più larga del periodo di annuncio dei server, così il
robot li trova anche quando la sua query non può essere risposta; il server che
risponde lo fa in unicast, che è la via affidabile); il
pulsante **Cerca ora** (`POST /api/assistant/discover`) forza una ricerca e la pagina
aspetta il risultato. L'elenco (`GET /api/assistant/discover`) riporta per ogni server
`name, host, ip, port, api, platform, version` e l'età dell'ultima vista.

Il pulsante **Usa** accanto a un server scoperto crea un profilo con quell'indirizzo: la
scoperta resta comoda, il profilo resta esplicito.

| `/api/chat` | GET/POST | `?text=` (o `{"text":…}`) — una domanda all'LLM |
| `/api/chat/status` | GET | `busy, seq, ok, reply, error, assistant` |
| `/api/chat/profile` | GET | il profilo attivo |
| `/api/voice/tts` | POST | `?text=` — sintesi vocale |
| `/api/voice/stt` | POST | trascrizione (avvia la registrazione) |
| `/api/voice/status` | GET | `busy, ok, error, seq, stt` |

**Il PTT (sulla faccia, tasto destro) usa la catena REST**: record → **`POST /v1/voice/chat`**
(multipart: `file`, `language=auto`, `voice=<id o default>`, `chat_id`) che in **una sola
chiamata** fa STT + LLM (con la storia) + TTS e restituisce `chatId`, `userText`,
`assistantText` e `audioBase64` (WAV 24 kHz). Il **push-to-talk non apre la sessione Live**
(non praticabile per la frammentazione TLS).

**Il rate del WAV non si assume: si legge.** Il server risponde sempre WAV 24 kHz / 16 bit /
mono, ma il firmware legge `fmt ` nell'header (`playWav` e `streamVoiceBody`) e campiona al
rate reale: se un server risponde a 44.1 kHz la voce resta alla velocità giusta e il pallone
dura quanto l'audio. `Player::pushPcm(src, n, srcRate)` è il ricampionatore generico
(interpolazione lineare, fase Q16 persistente tra i chunk); `push24k` resta la via veloce
3→2 e `push16k` quella a 16 kHz.

**Cancellazione.** Il tap durante la risposta chiama `voiceAbort()` (interrompe lo stream e
`playWav`), `player.clear()` (svuota la coda) e `brain.cancelSay()` (chiude il pallone):
l'audio si ferma subito, non solo il testo.

**Il server che risponde può essere locale.** Tutte queste route parlano con un server
esterno indicato nell'URL del profilo; quel server non deve essere per forza un provider
cloud: un server **self-hosted** sulla rete locale (per esempio
[AiLocalVoiceServer](https://github.com/marcoand75/AiLocalVoiceServer), C#/.NET 10, API
OpenAI-compatible e Voicebox-compatible, eseguibile anche su Android) espone le stesse
rotte — `/v1/chat/completions`, `/v1/audio/speech`, `/v1/voice/chat`, `/generate`,
`/transcribe`, `/profiles`, `/v1/models` — e rende la catena voce **offline e senza
servizi a pagamento**. Il robot non va modificato: basta l'URL del profilo
(`http://<ip-del-server>:17500`) e la chiave API vuota. Istruzioni, verifica e limiti in
**10-Sintesi-vocale-locale.md**.

**L'URL del profilo può essere la base senza `/v1`.** Il firmware aggiunge da solo il
`/v1` dell'API OpenAI-compatible quando manca: `http://<ip>:17500` e
`http://<ip>:17500/v1` funzionano entrambi, e la stessa base vale per `/generate`,
`/transcribe` e `/v1/voice/chat`.

**Sincronia del pallone.** `sayBalloon()` calcola `cps = caratteri / (audioSec - 0.25)` e
`sync = (millis() - audioStartMs)/1000` (mai oltre `audioMs`): le lettere seguono la voce
dall'istante in cui parte il primo campione, non dall'inizio della frase.

## 5.8 Stream video

| Route | Metodo | Cosa |
|---|---|---|
| `/api/stream` | GET | `state, url, reason, frames, bytes, fps, w, h, push, audio, audioBytes` |
| `/api/stream/play` | POST | `?i=N`: apre la Camera sul vetro e avvia lo stream N di `/streams.json` |
| `/api/stream/open` | POST | `?url=http://…` (o `{"url":…}`) — MJPEG pull |
| `/api/stream/close` | POST | chiude |
| `/api/stream/audio` | POST | `?url=` — audio PCM16 16 kHz mono |
| `http://<ip>:8080/mjpe` | POST | push MJPEG (multipart) |
| `http://<ip>:8080/pcm` | POST | push audio PCM16 |

**Formato**: `multipart/x-mixed-replace` (VLC, OBS, ffmpeg, IP camera). Un URL che restituisce
un **singolo JPEG** non è uno stream: il parser MJPEG non riceve frame (è il caso di
`http://85.8.92.1/record/current.jpg`, vedi `8-Limiti-e-aperto.md`).

## 5.9 File system (SD)

| Route | Metodo | Cosa |
|---|---|---|
| `/api/fs/list` | GET | `?path=/` |
| `/api/fs/download` | GET | `?path=/sparky/photos/x.jpg` |
| `/api/fs/upload` | POST | upload a chunk (`?path=`) + `done` |
| `/api/fs/delete` | POST | `{"path":"…"}` |
| `/api/fs/mkdir` | POST | `{"path":"…"}` |
| `/api/fs/rename` | POST | `{"from":"…","to":"…"}` |

## 5.10 BLE

| Route | Metodo | Cosa |
|---|---|---|
| `/api/ble` | GET | `started, state, connected, address, heapBefore, heapAfter, free` |
| `/api/ble/toggle` | POST | accende/spegne a runtime; non riavvia il device |
| `/api/ble/scan` | GET/POST | `?ms=5000` (massimo 15 s) |
| `/api/ble/inspect` | GET/POST | `?addr=…` |

L'avvio runtime è consentito solo con almeno **90 KB** di heap interno libero e un blocco
contiguo di **32 KB**. Se il guard fallisce, il flag viene annullato e la radio resta spenta;
il web continua a rispondere. La risposta del percorso dell'app (`/api/app/ble?cmd=on`) è
immediata (`{"ok":true,"action":"toggle","queued":true}`) e l'esito si rilegge dallo stato;
solo il vecchio percorso non-app risponde con `"started":true,"rebooting":false`. Al boot,
invece, `bleEnabled=true` seleziona la modalità BLE esclusiva con web disattivato: sono due
percorsi distinti.

Il BLE Scanner ha anche i suoi comandi come app (`/api/app/ble?cmd=…`): vedi **5.3 → BLE
Scanner**. Il riassunto delle due porte:

| Porta | Chi | Riavvio se la radio non entra |
|---|---|---|
| `/api/ble/toggle` | il web (scheda Connettività) | no: la richiesta parte, l'esito è nello stato (`memoria KO`) |
| `/api/app/ble?cmd=on` | il web (API) | no: la richiesta è rifiutata (`memoria KO`) |
| riga "Bluetooth" della pagina | il vetro | **sì**: `bleEnabled=true` + riavvio, radio al boot |

In modalità BLE esclusiva il web non è raggiungibile: al boot la pagina BLE Scanner si apre
comunque sul vetro (via d'uscita: la riga "Bluetooth"), e la console seriale resta la porta
di servizio (`ble`, `ble on`, `ble off`, `ble scan`). `ble off` libera la radio (~81 KB) e
il loop avvia il web al frame successivo, senza riavviare il device.

## 5.11 Codici di risposta

| Codice | Quando |
|---|---|
| 200 | ok (le operazioni che falliscono possono comunque restituire 200 con `ok:false`) |
| 400 | JSON mancante/malformato, parametro assente, azione sconosciuta |
| 404 | app, percorso o risorsa inesistente |
| 409 | lista piena o conflitto di stato |
| 410 | API monolitica disabilitata (`POST /api/config`) |
| 415 | formato audio non supportato |
| 500 | allocazione, persistenza o upload falliti |
| 503 | servizio non pronto: SD non montata, framebuffer o sensori assenti |

Il corpo degli errori è `{"ok":false,"error":"…"}`.

## 5.12 Il web UI

La pagina non è più una stringa dentro `WebService.cpp`: vive in **`src/web/assets/`** come
file veri e viene compressa in Gzip + hash ETag nel firmware da `extra_script.py`, che a
ogni build genera `src/web/WebAssets.h` e `data/radar/index.html.gz`. Il server serve
`/app/*` con header `ETag` / `304 Not Modified` più `/radar` come dashboard dedicata.

| File | Cosa |
|---|---|
| `index.html` | il guscio: rail delle icone, barra in alto, contenuto |
| `app.css` | il sistema di design: variabili, pannelli, campi, switch, chip, stati, tema chiaro/scuro |
| `app.js` | il nucleo: router delle schede, client dell'API, toast, icone, livelli rapidi |
| `tabs/index.js` | l'elenco delle schede (l'ordine del rail) |
| `tabs/<nome>.js` | **una scheda per file**: info, settings, stats, brain, radar, chat, notify, assistant, mp3, live, gbc, news, streams, files, conn, tools, control, about, api |
| `radar/index.html` | dashboard bilingue Sparky-CSI Radar (X-Z / X-Y, waterfall, FFT respiro) |
| `face/face.js` | il viso: port riga per riga del renderer del firmware |

Ogni scheda è un modulo che si registra con `App.register({id, label, icon, group, hint,
render(), mount(root), unmount(), resume()})`: `render()` restituisce l'HTML, `mount()` aggancia
gli eventi e carica i dati, `unmount()` ferma i timer, `resume()` li riaccende quando la
scheda torna in primo piano. `app.js` chiama `unmount()` sulla scheda che esce e `resume()`
sull'ospite già montato: senza `resume()` una scheda viva (Control, Game Boy) resterebbe ferma
dopo un cambio di scheda. Nessuna scheda sa come è fatta la pagina, e `app.js` non sa cosa
fa una scheda.

### La scheda Game Boy

`tabs/gbc.js` è una sotto-scheda del gruppo Media: mostra **il vetro intero** (368×448) in
anteprima (`GET /api/screen.vlq?step=3`, cioè il frame campionato a 122 px), il D-pad, i
tasti A/B, START/SELECT, la velocità (1×/3×/6×) e la libreria delle ROM.

- Un solo client alla volta: il device serve una connessione, quindi la scheda serializza
  tutto (coda dei comandi → frame → stato ogni 4 giri) e non tiene due richieste aperte.
- I comandi (`cmd=…`) sono accodati e inviati prima del frame successivo: quello che si
  preme è ciò che il vetro vede al giro dopo.
- I tasti sono **impulsi** (`cmd=a`, `cmd=start`…): il browser conosce il click, non il dito
  fermo sul vetro; per tenere premuto si ripete ogni 200 ms.
- La libreria arriva da `GET /api/app/gbc` (`roms[]`) e serve solo con la pagina aperta: a
  pagina chiusa la scheda lo dice ("il Game Boy non è sul vetro") invece di far credere che
  la scheda SD sia vuota.
- `unmount()` ferma il ciclo di richieste e `resume()` lo riaccende: la scheda non continua a
  interrogare il device mentre si guarda un'altra scheda.

### Il viso nella pagina

`face/face.js` è il port di `FaceRenderer.cpp`, `Decor.cpp` e `FaceEngine.cpp`: stessa
superellisse (tabella degli esponenti), stesse palpebre con inclinazione e curvatura,
stessa pupilla con il riflesso, stessa bocca con il tilt e la lente aperta, stesso alone,
stesse 18 decorazioni, stesso soffio/battito. I numeri **non li inventa il browser**: li
manda il device.

| Route | Cosa |
|---|---|
| `GET /api/face/exprs` | il catalogo delle 56 espressioni: occhi (con `kind`, `lidTBend`, `lidBBend`), bocca, colore, `decor`, `wobble`, `gazeRange`, `blinkRate` |
| `GET /api/face/live` | il fotogramma **che il vetro sta disegnando adesso**: occhi già composti (prospettiva, battito di ciglia, sguardo), bocca, colore, pesi delle decorazioni, tempo del motore |
| `GET /api/face/state` | espressione, attività, motivo, atto, notte/voce/autonomo |
| `GET /api/face/graph` | gli archi tra le espressioni (`a`, `b`, `ms`) |
| `GET /api/face/acts` | gli atti disponibili |
| `GET /api/face/expr?name=` | chiede un'espressione |
| `GET /api/face/act?name=` | esegue un atto subito (interrompe quello in corso) |

La scheda Brain disegna `/api/face/live` (chiesto ~8 volte al secondo: la parte di vita
ambientale — cuori che salgono, lacrime che cadono — prosegue con l'orologio del device fra
un fotogramma e l'altro), più la galleria di tutte le espressioni e la rete dei passaggi.

`/api/face/exprs` è ~29 KB: la risposta è **chunked** e viene serializzata una espressione
alla volta direttamente sul socket (un `JsonDocument` unico costerebbe ~53 KB di heap e
lascerebbe lwIP senza memoria per inviare). Il client non deve assumere un `Content-Length`.

### Verifica: la pagina contro il vetro

`tools/facecheck/` compila il **vero** renderer del firmware su Windows (`cl.exe`), salva
un fotogramma in BMP e lo mette accanto a quello della pagina, pixel per pixel, con la
differenza e la misura. Sulle 56 espressioni la differenza media resta sotto 1,6/255 e i
pixel con scarto maggiore di 24 sono ≤ 0,3% (antialiasing dei due rasterizzatori). Vedi
`tools/facecheck/README.md`.

### `/control` — il telecomando

Seconda pagina, sempre in PROGMEM (`kControlPage`), stesso origin dell'API:

- anteprima del vetro con `/api/screen.vlq` a **1,3–1,8 fps**, in una sola richiesta alla
  volta (il server ha un socket: due poll in parallelo facevano scadere una connessione);
- **tap sul canvas** → `/api/input/tap` in face unit; tre tasti di vetro (◀ OK ▶) e i due
  tasti fisici BOOT/PWR brevi e lunghi;
- pannello con uptime, heap/min, SSID/RSSI e ora;
- parte **disconnessa**: nessuna richiesta finché non si preme **Start**; **Stop** ferma
  anteprima e tasti e riporta la pagina a "disconnesso".

### Altre route

| Route | Cosa |
|---|---|
| `/faces` | **302** a `/?tab=brain`: la vecchia pagina delle facce è ora la scheda Brain (disegnata dal vivo, non più da una tabella cotta) |
| `/control` | il telecomando (anteprima a 1 fps, tasti, tap) |
| `/app/chart.umd.min.js` | Chart.js in PROGMEM (`src/web/ChartJs.h`) |

### Statistiche a intervallo

`GET /api/stats?hours=N` aggrega il CSV degli eventi sulla finestra richiesta (24 h di
default): 24 bucket, conteggi per tipo, dettagli più frequenti. La lettura parte da un
offset calcolato dagli epoch di inizio/fine del file, così "24 ore" su una settimana di
storico costa ~1,5 s invece di 7,6 s. Senza `hours` risponde il JSON di sessione.

### `/radar` e `/api/radar/*` — Sparky-CSI Radar

Dashboard RF multi-piano (`SOL` / `P1` / `PT`) su HTTP `:80` e stream WebSocket su `:81` (`/ws/radar`, fino a 3 client).
Dettagli completi in [sparky_csi_radar_spec.md](sparky_csi_radar_spec.md).

| Route | Metodo | Cosa |
|---|---|---|
| `/radar` | GET | Dashboard HTML standalone Sparky-CSI Radar |
| `/api/radar/state` | GET | Stato live nodi (`SOL`/`P1`/`PT`), sottoportanti e stima respiro |
| `/api/radar/config` | GET/POST | Configurazione BSSID, posizioni, soglie e flag in NVS |
| `/api/radar/calibrate` | POST | Avvia calibrazione baseline 30 s |
| `/api/radar/scan` | GET | Scansione BSSID 2,4 GHz nelle vicinanze |
| `/api/radar/control` | POST | `start`, `stop`, `pause`, `resume`, `toggle_pause` |
| `/api/radar/export` | GET | Esporta lo storico CSI Radar in CSV |

### Diagnostica PMU

`GET /api/pmu` → i registri 0x00..0x3F dell'AXP2101 in esadecimale. È lo strumento che ha
permesso di correggere la mappa dei registri della batteria.

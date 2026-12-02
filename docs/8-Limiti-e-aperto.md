# 8. Limiti, decisioni e lavoro aperto

Questa pagina serve a non ripetere le cose già provate e a sapere cosa aspettarsi. Ogni voce
dice **cosa**, **perché** e **come lo si è verificato**.

## 8.1 Limiti strutturali (non bug)

### BLE e Wi‑Fi: due modalità distinte
NimBLE costa circa 63 KB di heap interno. L'avvio runtime tramite `/api/ble/toggle` tenta
di mantenere anche il web raggiungibile: richiede almeno **90 KB liberi** e un blocco
contiguo di **32 KB**. Se il guard fallisce, il flag viene annullato e la radio non parte.
Al boot, invece, `bleEnabled=true` seleziona una modalità BLE esclusiva: la radio parte
prima del Wi-Fi e il web non viene avviato. Default OFF.

Il **vetro** (riga "Bluetooth" della pagina BLE Scanner) usa la stessa fisica con la regola
opposta: se la radio non entra accanto al web, salva il flag e **riavvia** — al boot la
radio parte prima del Wi-Fi. Il web non riavvia mai: il percorso è a due porte, non uno
solo.

La convivenza non è un limite del guard ma di aritmetica: 63 KB per la radio + 46 KB per il
Wi-Fi + 21 KB per il web = **131 KB** contro i 127 KB di heap interno (misurato: con la
radio accesa restano 18,7 KB liberi e un blocco di 9,7 KB). In modalità BLE il web non è
raggiungibile; per non lasciare vie senza uscita la pagina BLE Scanner si apre **da sola** al
boot (`ble: mode on, the scanner page is on the glass`), così la riga "Bluetooth" è a un
tap, e `ble off` dalla console libera ~81 KB e fa ripartire il web al frame successivo.

### Il web non riparte se la rete non c'è
Il web si avvia quando `Net::connected()` è vero e la radio **non** è accesa. Se la radio
viene spenta mentre il Wi-Fi sta ancora cercando la rete (`net: too many attempts, retrying
every 300 s`), il web non parte: bisogna aspettare che la rete torni. Non è un bug del BLE,
ma l'ordine dei due eventi decide l'esito e va tenuto presente quando si prova il percorso.
Il caso opposto è coperto: se `Ble::begin()` fallisce al boot, il web parte e `bleEnabled`
viene azzerato (mai una modalità senza radio e senza web), e in modalità BLE la pagina si
apre da sola per non lasciare il vetro senza via d'uscita.

### Il footer del vetro ha 12 caratteri
`UiKit::footer` riserva la metà destra a "hold" + la casa: restano ~12 caratteri a 1×.
I messaggi di stato della pagina BLE sono per questo corti (`BT spento`, `memoria KO`,
`riavvio...`); la forma completa è nel campo `detail` del JSON dell'app.

### Il TLS dell'assistente e il decoder MP3
Il TLS vuole circa 30 KB contigui. Il task `music` usa ora 8 KB di stack e viene comunque
rilasciato quando parte l'assistente (e ricreato al play successivo): se un brano è in
riproduzione, la conversazione lo interrompe.


### La SD non ha un mutex unico (P9)
`musicTask`, il loop (galleria, web) e il writer della config leggono/scrivono la stessa SD.
La config ha il suo mutex; il resto no. Sintomo visto sul campo: mentre suona un brano, la
pagina del player apre la miniatura della copertina e l'handle del decoder viene
invalidato — `f.size()` torna 0 e la canzone "finisce" dopo pochi secondi. Mitigazione
attuale: il task memorizza la dimensione e, se una lettura torna 0 con dati ancora da
leggere, **riapre il file alla posizione raggiunta**. La soluzione vera (un `SdMutex`
unico, P9) è ancora aperta.

### Lo stream accetta solo MJPEG multipart
Un URL che restituisce un **singolo JPEG** (una webcam snapshot) non produce frame: il parser
aspetta il boundary. Per quelle sorgenti serve una modalità a polling (riconnessione periodica),
non implementata.

### Il fetch delle news vuole ~30 KB contigui
Come il TLS dell'assistente: la pagina News rifiuta l'aggiornamento (`memoria bassa`) se il
blocco più grande è sotto 30 KB. Con l'assistente in corso la lista non si aggiorna; è una
scelta, non un bug: meglio nessun titolo che una mano libera presa al TLS. Il fetch gira in
un task `news` (12 KB) e non blocca il vetro.

### L'emulatore host non ha una build verificata (P6)
`emulator/Makefile` ora include `src/main.cpp` e le schermate reali (UiKit, Launcher, Music,
Gallery, Assistant, Diagnostics, Game Boy e altre) contro gli stub hardware. La struttura
dell'integrazione è presente, ma nel rilascio del 2026-11-20 non era disponibile un
toolchain host (`make`/`g++` nel PATH), quindi non è stata prodotta una build completa.
Non concludere che l'emulatore "non compila": serve eseguire `make -C emulator` e correggere
gli errori reali, se presenti. Il solo pezzo che è stato compilato in host è l'APU:
Peanut-GB + `minigb_apu.cpp` girano in un harness nativo compilato con MSVC (su Windows
non c'è `g++`), e i suoi picchi coincidono con quelli del device.

### `SD_MMC::rename()` può non essere supportato
Il VFS FAT di questo core può restituire `false` a `rename()`. Ogni writer JSON prova prima
`<file>.tmp` → rename; se la rinomina fallisce, copia il temporaneo sulla destinazione e
rimuove il `.tmp`. La persistenza resta quindi funzionante, ma la sostituzione non è
atomica in quel fallback.


## 8.2 OTA (non attivo)

La tabella partizioni (`sparky-amoled/partitions.csv`) ha **un solo slot applicazione**
(`app0`, 6 MB) più SPIFFS e `model`: non c'è un secondo slot dove scrivere la nuova immagine
mentre la vecchia è in esecuzione, quindi l'OTA non è possibile senza ripartizionare.
Con `partitions_ota.csv` (due slot da 3 MB) l'OTA sarebbe possibile solo con un firmware
sotto i 3 MB (oggi è ~2,9 MB, troppo vicino al limite) o con un modulo da 32 MB.
Gli aggiornamenti si flashano via USB.

## 8.3 Decisioni prese (e perché)

**Notifier**: coda di 4 messaggi in PSRAM (zero heap), testo 512 caratteri, un solo punto di
uscita. L'audio è WAV (PCM) da file/URL/base64 o TTS del server: **nessuna transcodifica
on-the-fly** (manca il decoder per OGG/Opus/AAC); se il server TTS non è raggiungibile
resta il testo. La coda non è persistente (persa al riavvio).

**Radio Wi-Fi spenta col timeout**: mentre è spenta il device non è raggiungibile (web, assistente,
news, NTP): lo sveglia solo il vetro (tasto, movimento, tocco 500 ms) o la console seriale.
È il prezzo del risparmio: l'alternativa è il solo modem sleep (già attivo con `wifiSleep`), che
consuma più della radio spenta ma non scollega. Non taglia conversazioni o musica in corso.

| Decisione | Perché |
|---|---|
| La faccia è il guscio, non un'app | possiede framebuffer, loop, input, launcher, HUD, servizio vocale |
| Una sola app per volta | una risorsa per volta: l'heap interno è il vincolo |
| `onOpen`/`onClose` espliciti + tabella di factory | il ciclo di vita è dichiarato, non dedotto |
| Quattro JSON su SD, NVS solo per migrazione | l'utente modifica il gruppo interessato senza sovrascrivere le altre liste |

| `Net` servizio con 4 stati + badge | la rete non appartiene all'assistente |
| Il web è l'unico componente sempre attivo | l'utente deve poterlo raggiungere sempre |
| Decoder creato al play e rilasciato alla chiusura | 8 KB di stack non si tengono per un player chiuso |

| Il tile-diff è "toccato in questo frame o nel precedente" | il diff XOR lasciava scie: la correttezza prima dei fps |
| QSPI a 80 MHz | push 27 → 21 ms, pannello pulito (verificato a video) |
| `Serial.setTxTimeoutMs(0)` | senza monitor la USB CDC bloccava il loop per 1,4–4 s |
| Tagli di testo con `..` (`UiKit::elideTail`) | il font è ASCII: `…` diventava `???` e contava 3 celle |
| Footer a due colonne | "tap: … - hold: home" (24 caratteri) è più largo del vetro: veniva tagliato a metà parola |
| Tap ≠ swipe: il rilascio conserva l'ultima posizione | il punto azzerato faceva misurare il movimento da (0, −44,9): nessuna pagina riceveva `G_TAP` |
| `openApp` idempotente | riaprire l'app attiva chiudeva e riapriva: il player fermava il brano |
| `pDraw->x/y` di JPEGDEC sono assoluti | sommare `iXOffset` spostava le foto di (24, 134) px e lasciava metà frame nera |
| SNTP con `TZ=CET-1CEST` e copia nell'RTC | senza `configTime()` l'ora restava al 1970 e l'RTC al 2000: orologio `--:--` |
| Retry Wi‑Fi fino a 5 min, mai terminale | spegnere la radio in `FAILED` impediva di riprendere la rete tornata disponibile |
| `/api/screen.vlq` per l'anteprima | 494 KB di BMP non reggono 1 fps: 92×112 (31 KB) costruiti in PSRAM e inviati in blocco |
| Quattro file JSON: `system`, `wifi`, `feeds`, `streams` | ogni pagina scrive solo il proprio gruppo; le API non accettano più la sovrascrittura monolitica |

| Wi-Fi: ultima usata, poi ciclo su tutte | "la prima rete disponibile", non "la prima del file"; 2 tentativi per rete e wrap |
| A schermo spento il tocco non sveglia | il pannello è scuro di proposito: il dito non vede dove tocca; sveglia solo un tasto fisico |
| Il launcher non è nella propria lista | la riga "App" (icona android) apriva la pagina già aperta: nascosta |
| News in un task one-shot | il TLS nella loop task (8 KB) sarebbe al limite; 10–14 s senza congelare il vetro |
| CST816S decodifica l'evento `Up` | il conteggio delle dita e INT possono restare obsoleti: senza l'evento il tocco non veniva rilasciato |
| Il watchdog touch è 5 s e congela il report | una pressione ferma legittima non deve essere tagliata; il lock evita di riinterpreterla come nuovo Down |
| GBC: D-pad held, START/SELECT pulse | i due modelli di input hanno semantica diversa: tenere un tasto e premere un tasto |
| ROM GBC in PSRAM e save su LittleFS | la ROM può occupare fino a 8 MB; il filesystem FAT è lento e il save deve essere piccolo e durevole |


## 8.3 Tentativi da non ripetere

| Cosa | Esito |
|---|---|
| `MUSIC_STACK` 20480 | `Stack canary watchpoint triggered (music)`: 20 KB non bastano |
| `MUSIC_STACK` 34816 dopo il web | `task create failed (largest 31732)`: non entra |
| `mp3dec_t` sullo stack | 6,7 KB che alzano il stack a 34 KB: spostarlo statico |
| Guardia BLE sul totale libero | con 70 KB liberi e 31 KB contigui il BLE parte e il decoder no |
| Diff XOR `now_ ^ prev_` con `endFrame` | scie: il canvas dimenticava il contenuto da cancellare |
| `endFrame` che azzera `now_` | la pagina chiusa restava sul vetro come sfondo |
| `draw()` con `clear()` prima del check dirty | pagina vuota a ogni frame |
| Gestures in px | i test colpivano fuori schermo (le gesture sono in FU) |
| `dimRowsPx` senza marcatura | (non usato, ma il pattern è pericoloso con il diff parziale) |
| Ellissi `…` nel footer/titolo | stampata come `???` e misurata come tre celle: usare `..` |
| Riempimento riga per riga di `/api/screen.vlq` | 112 `sendContent` = 112 pacchetti: 1,5 s per 31 KB invece di 0,3–0,6 s |
| Validazione del tap in pixel | la metà alta del vetro (`y < 0` FU) non era iniettabile |
| Tap della stessa pressione del tasto | il player chiudeva il fullscreen premendo "successivo": le pagine ignorano `gestureY > 89` |

## 8.4 Lavoro aperto

| # | Cosa | Stato |
|---|---|---|
| P8 | heap/TLS: ridurre i 40 KB di Wi‑Fi/lwIP per far convivere TLS e decoder | aperto |
| P9 | `SdMutex` unico su `SD_MMC` | aperto |
| P6 | build host dell'emulatore verificata | integrazione presente, build non eseguita per assenza di `make`/`g++` (solo l'APU è compilata in host con MSVC) |
| P10 | BLE con guard heap e default OFF | guard runtime 90 KB/32 KB presente; modalità boot BLE-only separata |
| P11 | spegnimento della radio **dalla pagina** in modalità BLE | da verificare a mano: il web è spento, quindi il tap non è iniettabile; la console `ble off` percorre la stessa catena (`Ble::end()` + flag) |
| – | riavvio spontaneo dopo `ble off` con rete instabile | osservato una volta (2026-11-21, `net: too many attempts`): il device si è riavviato da solo ~2 min dopo, con web già attivo; non riprodotto in 2 cicli puliti (uptime stabile). Da tenere d'occhio |
| – | stream da webcam snapshot (polling) | aperto |
| – | assistente: il giro completo ~25 s | da misurare di nuovo |
| – | voce: server locale self-hosted (AiLocalVoiceServer) come percorso offline e senza costi | documentato in [10-Sintesi-vocale-locale.md](10-Sintesi-vocale-locale.md); da provare sul device |
| – | scoperta automatica del server voce (mDNS) | verificata sul device il 2026-12-02: la query di `_ailocalvoice._tcp` trova il server e il TXT (un record, una stringa per chiave) restituisce `name`, `port`, `ip`, `version`, `platform` e `api`; resta il giro end-to-end con il publisher di AiLocalVoiceServer (lato server) |
| – | OTA (oggi solo USB) | aperto |

### Risolti il 2026-11-17 (voce e sync del pallone)

- **Gli accenti nel pallone erano `??`**: non era la codifica (il server risponde JSON UTF-8
  senza BOM, verificato byte per byte), era il **font dot-matrix 5x7 ASCII** di `Canvas::textDot`:
  ogni byte > 0x7E diventava `?`. Ora `Acts::setText` decodifica UTF-8 (e Latin-1) e **piega**
  gli accenti (`perché→perche`, `città→citta`), la tipografia (`—`→`-`, virgolette curve→dritte,
  `…`→`...`) e **rimuove** emoji e simboli senza glifo. La voce non è toccata: il testo originale
  resta sul server, e Supertonic indicizza i codepoint Unicode (`unicode_indexer.bin`) e non
  vuole pre-processing — il server normalizza solo in **NFC** (`TextToSpeechService`).
- **Le emoji arrivavano come letterale `\uD83D\uDE0A`**: System.Text.Json escapea le coppie
  surrogate; `jsonStr` ora decodifica `\" \\ \/ \b \f \n \r \t \uXXXX` e ricostruisce il codepoint.
- **Audio a pezzi**: il push faceva 8192 byte e poi dormiva 150 ms fissi (170 ms di audio), così
  la coda si svuotava a ogni fine risposta e l'altoparlante ticchettava. Ora il chunk entra
  appena la coda scende sotto ~400 ms: la coda misurata sta a 360–540 ms.
- **Il tap non fermava l'audio**: `voiceRecordStop()` azzerava `gVoiceAbort`; il tocco che
  cancella la risposta cade anche sul bottone touch e avviava una registrazione, così
  l'interruzione veniva persa e il vecchio stream riprendeva. Ora il flag non si tocca lì, la
  cancellazione vale per ogni risposta (PTT e web) e il tocco che cancella è consumato.
- **Rate del TTS non allineato**: il server (Supertonic) lavora a 44.1 kHz ma dichiarava 24 kHz
  e il firmware assumeva 24 kHz → voce stirata di 1,84× e pallone fuori tempo. Ora il server
  ricampiona **sempre a 24 kHz** (contratto invariato) e il firmware **legge il rate
  nell'header WAV** (`fmt `) campionando con `Player::pushPcm(src, n, srcRate)` (ricampionatore
  generico, fase Q16 persistente). Se un giorno un server rispondesse a 44.1 kHz, la voce
  resterebbe giusta e `durationMs` conterebbe i millisecondi veri.
- **Le preferenze della dashboard erano solo in localStorage**: voce, lingua, velocità e
  max-token ora stanno sul server (`GET/PUT /api/defaults`, salvati in `appsettings.json`) e
  valgono per il dispositivo e per le API; l'elenco delle voci viene da `GET /api/tts/info`
  (10 voci reali, non i nomi Kokoro).
- **Il modello LLM scelto nel web si perdeva al riavvio**: `POST /api/llm/select` scrive
  `Models:Llm:FileName` in `appsettings.json`.

### Risolti il 2026-11-20 (touch CST816S e GBC)

- **Il tocco non veniva rilasciato**: CST816S ha un evento `Up` esplicito, ma il driver
  leggeva solo fingers/INT; con INT basso e fingers obsoleto la pressione restava attiva.
  Ora l'evento `Up` rilascia subito, conservando l'ultima coordinata per la classificazione
  della gesture.
- **Il controller congelato**: un report identico per 5 s viene trattato come freeze e
  rilasciato una volta sola; il lock impedisce che il report ripetuto venga letto come
  nuovo tocco.
- **GBC sul device**: apertura, ROM picker, D-pad, A/B, START/SELECT, HOME e save sono
  collegati all'app; il rilascio delle risorse alla chiusura è stato verificato via API.
- **GBC muto**: l'emulatore non produceva suono perché non c'era un'APU. Ora c'è
  `src/emulator/minigb_apu.*` (MiniGB, MIT): i campioni mono a 16 kHz finiscono nella
  coda condivisa del `Player` e l'I2S li scrive nel codec (un solo writer). Sul device
  Tetris DX dà `audioPeak:14322` con `audioNonZeroFrames:50272` e la catena I2S resta
  pulita (`i2sTimeouts:0`, `codecOk:true`); l'harness host dà gli stessi picchi
  (Tetris 14322, Rayman 21483, Blade 17899).
- **Config e API**: la configurazione è divisa in quattro JSON; `POST /api/config` monolitico
  è disabilitato con 410 e le scritture sono typed per gruppo.

## 8.5 Le misure di riferimento

- Build storico (2026-11-15): **RAM 47,6% (156.080 B)**, **Flash 37,7% (2.370.290 B)**.
- Build con il lavoro sulla voce (2026-11-17): **RAM 29,8% (97.632 B)**, **Flash 39,4% (2.475.918 B)**.
- Build corrente (2026-11-20, con APU GBC): **RAM 47,7% (156.296 B)**, **Flash 42,8%
  (2.691.834 B su 6.291.456 B)**.
- Boot del rilascio touch/GBC: **3/3 puliti**.

- Heap a riposo: **77–88 KB liberi, 35–45 KB nel blocco più grande** (PSRAM 5,2 MB).
- Frame: faccia 22–24 fps, launcher 24, galleria 30, player fermo 22, player in riproduzione
  13–15, news a riposo 24.
- API sweep: il tool precedente ha riportato **39 ok / 0 errori**; dopo l'estensione alle
  13 app il totale cambia e viene registrato nella verifica finale.

- Orologio: `rtcValid:true` dopo il primo SNTP; l'ora avanza fra i riavvii grazie all'RTC.
- Telecomando `/control`: anteprima 92×112, **1,3–1,8 fps**, frame 230–600 ms.
- News: 2 sorgenti (HN + BBC) → **24 titoli** in 10–14 s; il fetch costa ~10 KB di heap
  interno nel punto più basso (guardia a 30 KB contigui).
- Foto: 64; brani: 62 (la cartella `/sparky/music` ha 90 file: 62 mp3 + copertine).
- Touch CST816S: test host `Down → Contact → Up` + watchdog 5 s superato; rilascio API GBC
  verificato sul device.


## 8.6 Dove guardare i dettagli

- Le decisioni e le correzioni precedenti: `docs/handoffs/2026-11-14-analisi-architetturale.md`
  (il piano completo, con i passi 0–11 e i vincoli scoperti).
- Le tre passate di verifica visiva/UI e i difetti corretti (footer, galleria, player,
  tocco, orologio, `/control`): `docs/handoffs/2026-11-14-verifica-visiva-ui-fix.md`.
- Le note di sessione (Kilo memory): `ptt_unified_rest_chain`,
  `gemini_live_model_free_tier`, `gemini_live_ws_tls_not_viable`,
  `boot_pmu_i2c_dependency`, `mp3_decoder_task_priority`, `mp3_cover_decode_in_screen_task`,
  `i2c_100khz_no_benefit`, `no_return_inside_portenter_critical`.
- Il percorso voce **senza cloud e senza costi**: `docs/10-Sintesi-vocale-locale.md` (server
  locale self-hosted, anche su Android, e le rotte che il robot chiama).

## 8.7 Memoria: il numero che conta

Riferimento storico della modalità BLE-only (2026-11-15):

| Configurazione | heap libero | blocco più grande |
|---|---|---|
| boot, prima del Wi-Fi | 168 KB | — |
| Wi-Fi + web (BLE **off**) | **78–79 KB** | 36 KB |
| Wi-Fi + web + **BLE on** | **15 KB** | 7,6 KB |

La modalità runtime attuale usa guard più espliciti: **90 KB** di heap interno libero e
**32 KB** di blocco contiguo. Il toggle non riavvia e, se il guard passa, mantiene il web
raggiungibile. La tabella sopra descrive il vecchio percorso BLE-only e non va usata come
soglia del toggle corrente. La scansione usa `getResults(durata)` e trova i dispositivi
(verificato in precedenza: 3 periferiche, tra cui un Quest 3).


Le statistiche a intervallo leggono il CSV dal punto giusto (offset calcolato dagli epoch):
24 h ≈ 1,5 s, 6 h ≈ 0,7 s, 1 h ≈ 0,6 s — solo quando la pagina le chiede.

### Stack del loop (16 KB, obbligatorio)
Il core crea `loopTask` con `ARDUINO_LOOP_STACK_SIZE` (8 KB di default) e la funzione
`getArduinoLoopTaskStackSize()` è **weak**: il firmware la ridefinisce a **16 KB**. Con 8 KB
la catena "status bar + pagina" saturava lo stack e il canary riavviava il robot ~1 s dopo
il boot, appena l'orologio diventava valido. Il costo è 8 KB di heap (78 → 70 KB).

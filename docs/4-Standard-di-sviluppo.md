# 4. Standard di sviluppo

## 4.1 Regole di codice

1. **Una classe per file**: `src/<area>/<Nome>.{h,cpp}` (ui, net, ble, audio, app, core, hw,
   web, brain, face). L'header dichiara solo il necessario.
2. **Nomi**: classi `PascalCase`, metodi `camelCase`, costanti `UPPER_SNAKE`, variabili
   `snake_case_` nei membri. I file di servizio usano `namespace` (es. `Net`, `UiKit`,
   `InputMap`, `Spectrum`, `Perf`).
3. **Commenti che spiegano il perché**, non il cosa. La regola non scritta: ogni commento
   "non fare X" nasce da un bug reale e dice quale (es. "con 20 KB il canary è partito").
4. **Niente numeri magici**: le misure del layout stanno in `UiTheme.h`, i pin in `Config.h`,
   i tempi in `Config.h` o in costanti nominate.
5. **Costanti `static const` / `constexpr`** per tutto ciò che non cambia; niente `String`
   nel loop se si può usare `char[]` (frammentazione).
6. **Il codice che alloca in modo permanente va misurato**: ogni nuovo buffer in PSRAM/
   interna è una riga nella tabella di `1-Architettura.md`.
7. **Un solo punto di verità**: se due posti devono dire la stessa cosa (un percorso, un
   colore, una soglia), la dicono dallo stesso posto. `InputMap` è nata così: il significato
   dei tasti era scritto due volte (guscio e web) e le due versioni stavano divergendo.

## 4.2 Il ciclo di vita di un'app

```
onOpen()   → prende le risorse (buffer PSRAM, task, file)
onUpdate() → logica: input, stato, transizioni
onDraw()   → disegno (con la propria "dirty" per non ridisegnare)
onKey(k)   → true se il tasto è stato usato
onClose()  → rilascia tutto (release(), stop task, close file)
```

**Se una risorsa si prende in `onOpen`, si rilascia in `onClose`.** Non ci sono eccezioni:
il player rilascia 8 KB di stack, la galleria 322 KB di PSRAM e Game Boy rilascia ROM,
framebuffer e cart RAM. Le pagine che non lo fanno bruciano memoria per sempre.

## 4.3 Il disegno

- `UiKit::beginPage(c)` per ogni pagina: pulisce e riempie l'area `TOP..BOTTOM`.
- `UiKit::header(c, titolo, destra)`, `UiKit::listRow(...)`, `UiKit::footer(c, hint)`.
  Il footer è **due colonne**: a sinistra l'azione della pagina, a destra `hold` + la casa
  (il gesto per andare alla home). `hint = nullptr` = "swipe: rows", `hint = ""` = nessun
  suggerimento. Non esiste più la riga unica `"tap: … - hold: home"`: era più larga del vetro.
- **Il font è ASCII 5×7**: `Canvas::text()` trasforma ogni byte fuori da 0x20–0x7E in `'?'`.
  Ogni taglio di testo usa `UiKit::elideTail()` (marchio `..`), mai `…` UTF-8: verrebbe
  stampato come `???` e misurato come tre celle.
- `UiTheme::LIST_BOTTOM` (78) è l'ultima riga utile per una lista: il footer è disegnato
  dopo la pagina e una riga che lo tocca si legge come parte del suggerimento. Il ciclo di
  disegno controlla `y + ROW_H`, non solo la testa della riga.
- `UiTheme::BADGE_W` (13): l'header riserva lo spazio del badge di rete, che il guscio
  disegna **dopo** la pagina (altrimenti copre il contatore). `header()` accorcia il titolo
  se il testo di destra lo invaderebbe: il contatore non si tocca mai.
- Le pagine tengono una copia "dirty" (`drawn_`, `dIndex_`, `dZoom_`, …) e
  `beginPage()` **solo** quando serve: il canvas non ha alpha, se non si pulisce i pixel
  disegnati restano. **Il rettangolo di pulizia deve coprire tutta la stringa** che cambia
  (`Canvas::textWidth`), non una larghezza fissa: il tempo del player largo 16 FU lasciava
  una cifra vecchia sotto la nuova fino a diventare un blocco bianco.
- I colori: `UiTheme::ACCENT` per lo stato attivo, `OK` per "funziona", `WARN`/`ERR` per gli
  errori, `MUTED` per il secondario, `ROW`/`ROW_SEL` per le righe.

## 4.4 I tasti (lo standard)

| tasto | significato | dove |
|---|---|---|
| `KEY_LEFT` / `KEY_UP` | precedente / meno | terzo sinistro, BOOT corto |
| `KEY_RIGHT` / `KEY_DOWN` | successivo / più | terzo destro, PWR corto |
| `KEY_OK` | conferma / play-pausa | terzo centrale |
| `KEY_BACK` | home | pressione lunga (il guscio la offre prima all'app) |

`InputMap::fromName()` accetta le sigle per il web ("left", "prev", "next", "ok", "play",
"vol+", "back", …): il guscio, il web e la console leggono la stessa tabella.

## 4.5 Il web (WebService)

- Ogni route è registrata in `WebService::begin()` con `server->on("/api/...", handler)`.
- **Il web è sempre attivo nella modalità web normale**: non si spegne quando un'app è
  aperta. L'unica eccezione documentata è la modalità BLE-only avviata al boot.
- Le route POST con corpo JSON **costano ~10 s** su questo WebServer (aspetta il timeout del
  body): per i comandi si preferisce la query string (`?cmd=next&arg=2`). Il corpo JSON
  funziona, ma è lento.
- Le risposte JSON passano da `sendJson(code, body)`; il web non deve bloccare il loop:
  ogni handler è breve (il task lungo è in un task separato, vedi `voice`/`chat`).
- **Corpi grandi**: `client.write()` di un corpo più grande del buffer TCP di lwIP (~5 KB)
  torna corto e il resto si perde. Con lunghezza nota si usa `sendBody()` (dichiara
  `Content-Length` e manda il corpo a pezzi da 1 KB con `delay(1)`); con lunghezza non nota
  si usa `server->chunkResponseBegin()/chunkWrite()/chunkResponseEnd()` con un `BodySink`
  (buffer da ~0,5 KB). Il BMP a schermo intero (494 KB) è la prova che la strada regge.
- **Non costruire un `JsonDocument` unico per un catalogo grande**: i nodi di ArduinoJson
  costano ~3 volte il JSON. Le 56 espressioni di `/api/face/exprs` occupavano 53 KB di heap
  (da 59 a 6 KB liberi) e lwIP restava senza memoria per inviare: richiesta appesa e device
  che sembra morto. Si serializza **una voce alla volta** dentro il `BodySink`.

## 4.6 Errori da non ripetere (visti sul campo)

| Errore | Cosa succede | Regola |
|---|---|---|
| `portENTER_CRITICAL` su I/O lento | interrupt off per decine di ms, il loop si pianta | solo per copie brevi (Metrics); per l'SD si usa un mutex |
| `SD_MMC::rename()` | può tornare false su questo core | provare `.tmp` + rename; se fallisce, copiare il temporaneo sulla destinazione |
| `Serial` bloccante | senza monitor il frame va a 1,4–4 s | `Serial.setTxTimeoutMs(0)` |
| Stack del decoder troppo piccolo | `Stack canary watchpoint triggered` | `mp3dec_t` statico e `MUSIC_STACK=8192`; non aumentare il task senza misurare il heap |
| `mp3dec_t` sullo stack | 34 KB di stack, non entra nell'heap frammentato | metterlo statico |
| Guardia heap sul **totale** | con 70 KB liberi e 31 KB contigui il BLE parte e il decoder no | guardare il **blocco più grande** |
| `now_`/`prev_` nel canvas | il diff parziale dimentica il contenuto: scie | semantica "toccato in questo frame o nel precedente" |
| `draw()` che pulisce prima del check | pagina vuota | il check viene **prima** di `clear()` |
| Gesture in px | i test colpiscono fuori schermo | le gesture sono in **FU**, `hitButton` in px |
| Tastiera su SD senza mutex | corruzione | `Config::saveToSd` ha il suo mutex (P9 per il resto) |
| `ps_malloc` senza controllo | `nullptr` e crash | ogni buffer PSRAM si controlla |
| Ellissi UTF-8 `…` nel testo | stampata come `???`, misurata 3 celle | tagliare con `UiKit::elideTail()` (`..`) |
| Punto di rilascio del tocco azzerato | il tap diventa uno swipe da (0, −44,9): nessuna pagina riceve `G_TAP` | `Touch::read()` conserva l'ultima posizione valida |
| `client.write()` di un corpo intero | risposta troncata a ~4–5 KB (buffer lwIP) | `sendBody()` o `chunkResponseBegin()/chunkWrite()` |
| Header HTTP scritto a mano in `sendContent()` | lo stato `_chunked` del server non è quello che credi: doppio framing, client appeso | usare `send()`/`setContentLength()` o l'API chunked del core |
| Un `JsonDocument` unico per 56 espressioni | 53 KB di nodi: lwIP senza memoria, la request non finisce e il web sembra morto | un documento per voce, serializzato nel `BodySink` |
| IMU confrontato con "1" | l'accelerometro è in m/s²: `fabs(mag−1)>1` è sempre vero e il vetro si risveglia da solo un frame dopo ogni spegnimento | convertire in g (`/9.80665`) prima della soglia |
| Inattività con sottrazione unsigned | un risveglio dal web timbra `lastInput` qualche ms **dopo** il `now` del frame: `now−lastInput` va a ~2³² e lo schermo si spegne subito (`idle: 4294967 s`) | differenza `int32_t`, negativa = 0 |
| Hold sintetico iniettato | `injTap` restava armato e al rilascio partiva un `G_TAP` in più (apriva la riga che il tocco non doveva premere) | con `ms>0` solo il percorso hold consegna il gesto |
| USB letto da 0x00 bit3 | bit3 è "batteria presente": `usbPresent` sempre vero, l'autonomia non compariva né sul vetro né nel web | VBUS in = `0x01` bit3 == 0 **e** `0x00` bit5 (VBUS good); carica da `0x01` bits 7:5 |
| Autonomia dalla corrente del PMU | l'ADC risponde 0 mA: la stima usava sempre lo stesso valore, ottimista di oltre un'ora | pendenza di scarica misurata (minimi quadrati, 32 min), salvata in `battRate`; prior 260 mA |
| Riaprire l'app già aperta | `openApp` chiude e riapre: il player ferma il brano | `openApp` è idempotente |
| Offset JPEGDEC sommati due volte | foto spostate di (24, 134) px, metà nera | `pDraw->x/y` sono **già assoluti** (`iXOffset` incluso) |
| Stride dell'anteprima galleria | righe lette a metà immagine successiva (rumore) | `blit565Region(..., stride_)`, 184 per `.vth`, 368 per decode |
| Tap sui tasti di vetro dentro la pagina | il tap della stessa pressione chiude il fullscreen | le pagine ignorano i tap con `gestureY > 89` |
| `Settings` costruita a mano da NVS | sovrascrive liste e persisted state | leggere e scrivere solo tramite i gruppi `Config::loadSystem/loadWifi/loadFeeds/loadStreams` e i corrispondenti save |
| Caratteri tipografici nei testi (`, ·, 😀) | il font 5×7 li stampa come `??` | normalizzare in ASCII prima di disegnare (`NewsScreen::toAscii`), o usare solo ASCII nei letterali |
| `configTime()` mai chiamato | orologio fermo a `--:--` per sempre | avviare SNTP al primo `Net::connected()` e copiare l'ora nell'RTC |
| fingers/INT CST816S usati come unici segnali di rilascio | il dito resta premuto quando il controller mantiene dati obsoleti | decodificare l'evento CST816S `Up`; usare fingers/INT solo come fallback |
| Timeout breve del watchdog touch | una pressione ferma legittima viene tagliata | congelare il report solo dopo 5 s identici e bloccare il report ripetuto |
| D-pad GBC trattato come pulse | il gioco non vede la direzione tenuta | separare stato held da pulse START/SELECT |
| Rilascio GBC senza flush del save | la cart RAM modificata viene persa | salvare la cart RAM dirty prima di liberare ROM e buffer |

## 4.7 Come si verifica una modifica

1. `pio run -e sparky_amoled` (build).
2. `boot_test.py 3 10` (3 boot, ready e panic).
3. La misura che dimostra la modifica: `/api/perf` (fps, heap), `/api/app/<id>` (stato),
   `/api/screen.bmp` (framebuffer).
4. Se è una pagina: `tools/snap.ps1 -App <api> -Name <nome>` (PNG leggibile) o
   `tools/shot.py <app> <nome>` (BMP + mappa ASCII + statistiche).
5. Commit con i numeri nel corpo.

Non si "deduce": si misura. Un miglioramento senza misura non è documentabile e non si sa
se è un miglioramento.
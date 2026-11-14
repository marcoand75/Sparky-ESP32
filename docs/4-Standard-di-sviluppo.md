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
il player rilascia 22 KB di stack e la galleria 322 KB di PSRAM. Le pagine che non lo fanno
bruciano RAM per sempre e il heap si esaurisce.

## 4.3 Il disegno

- `UiKit::beginPage(c)` per ogni pagina: pulisce e riempie l'area `TOP..BOTTOM`.
- `UiKit::header(c, titolo, destra)`, `UiKit::listRow(...)`, `UiKit::footer(c, testo)`.
  Il footer è **uno solo** per tutte le pagine: "tap: … – ok: … – hold: home".
- `UiTheme::LIST_BOTTOM` (78) è l'ultima riga utile per una lista: il footer è disegnato
  dopo la pagina e una riga che lo tocca si legge come parte del suggerimento.
- `UiTheme::BADGE_W` (13): l'header riserva lo spazio del badge di rete, che il guscio
  disegna **dopo** la pagina (altrimenti copre il contatore).
- Le pagine tengono una copia "dirty" (`drawn_`, `dIndex_`, `dZoom_`, …) e
  `beginPage()` **solo** quando serve: il canvas non ha alpha, se non si pulisce i pixel
  disegnati restano.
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
- **Il web è l'unico componente sempre attivo**: non si spegne quando un'app è aperta.
- Le route POST con corpo JSON **costano ~10 s** su questo WebServer (aspetta il timeout del
  body): per i comandi si preferisce la query string (`?cmd=next&arg=2`). Il corpo JSON
  funziona, ma è lento.
- Le risposte JSON passano da `sendJson(code, body)`; il web non deve bloccare il loop:
  ogni handler è breve (il task lungo è in un task separato, vedi `voice`/`chat`).

## 4.6 Errori da non ripetere (visti sul campo)

| Errore | Cosa succede | Regola |
|---|---|---|
| `portENTER_CRITICAL` su I/O lento | interrupt off per decine di ms, il loop si pianta | solo per copie brevi (Metrics); per l'SD si usa un mutex |
| `SD_MMC::rename()` | **non funziona** su questo core: torna sempre false | si scrive il temporaneo e lo si **copia** sulla destinazione |
| `Serial` bloccante | senza monitor il frame va a 1,4–4 s | `Serial.setTxTimeoutMs(0)` |
| Stack del decoder troppo piccolo | `Stack canary watchpoint triggered` | 22 KB con `mp3dec_t` statico; 20 KB non bastano |
| `mp3dec_t` sullo stack | 34 KB di stack, non entra nell'heap frammentato | metterlo statico |
| Guardia heap sul **totale** | con 70 KB liberi e 31 KB contigui il BLE parte e il decoder no | guardare il **blocco più grande** |
| `now_`/`prev_` nel canvas | il diff parziale dimentica il contenuto: scie | semantica "toccato in questo frame o nel precedente" |
| `draw()` che pulisce prima del check | pagina vuota | il check viene **prima** di `clear()` |
| Gesture in px | i test colpiscono fuori schermo | le gesture sono in **FU**, `hitButton` in px |
| Tastiera su SD senza mutex | corruzione | `Config::saveToSd` ha il suo mutex (P9 per il resto) |
| `ps_malloc` senza controllo | `nullptr` e crash | ogni buffer PSRAM si controlla |

## 4.7 Come si verifica una modifica

1. `pio run -e vocat_amoled` (build).
2. `boot_test.py 5 10` (5 boot, ready e panic).
3. La misura che dimostra la modifica: `/api/perf` (fps, heap), `/api/app/<id>` (stato),
   `/api/screen.bmp` (framebuffer).
4. Se è una pagina: `temp/shot.py <app> <nome>` (BMP + mappa ASCII + statistiche).
5. Commit con i numeri nel corpo.

Non si "deduce": si misura. Un miglioramento senza misura non è documentabile e non si sa
se è un miglioramento.
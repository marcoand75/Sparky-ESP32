# 7. Testing

## 7.1 La regola: si misura, non si deduce

Ogni modifica si verifica con uno strumento che produce un numero o un'immagine:

| Cosa voglio sapere | Strumento |
|---|---|
| il firmware parte? | `tools/boot_test.py` |
| il frame quanto costa? | `/api/perf` |
| l'heap quanto è? | `/api/perf` (heap, largest) |
| la pagina è come deve essere? | `/api/screen.bmp` + `tools/snap.ps1` (o `tools/shot.py`) |
| le API rispondono? | `tools/api_sweep.py` |
| il player suona? | `/api/app/music` (state, pos) + seriale |
| provare il robot "a mano" dal PC | `http://<ip>/control` |

## 7.2 Boot test

```powershell
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\Sparky-ESP32\tools\boot_test.py 3 10
```

Il primo argomento è il numero di reset, il secondo i secondi di log per ciascun boot.
La procedura cerca `robot ready` e `panic|Guru|abort|assert`. L'ultimo rilascio touch/GBC ha
prodotto `RESULT 3/3 boots clean`. Un `ready=False` con `panic=False` di solito è un boot
più lento del timeout (la SD si monta in 1–2 s): si riprova con più secondi prima di
chiamarlo bug.

## 7.3 Prestazioni: `/api/perf`

```powershell
(Invoke-RestMethod http://192.168.100.79/api/perf).perf
```

Restituisce `frame avg/max (fps)`, le medie per stadio (`sensors, brain, face, web, push,
decode, draw`), `heap`, `largest`, `psram`, `psramLargest`.

**Perché esiste**: il seriale è l'unico modo di vedere i numeri, ma se il monitor non è
collegato la scrittura USB CDC blocca il loop (misurato 1,4–4 s). Con `/api/perf` si misura
senza aprire il monitor.

Valori di riferimento (2026-11-15, QSPI 80 MHz, decoder lazy):

| pagina | fps | push | heap | largest |
|---|---|---|---|---|
| faccia | 20–24 | 25–30 ms | 88 KB | 45–47 KB |
| launcher | 24 | 15 ms | 88 KB | 45 KB |
| galleria | 30 | 15 ms | 88 KB | 47 KB |
| player (fermo) | 22 | 30 ms | 82 KB | 35 KB |
| player (in riproduzione) | 13–15 | 30 ms | 50 KB | 31 KB |
| galleria fullscreen | 30 | 15 ms | 88 KB | 47 KB |

Il player in riproduzione costa: decoder (~4 ms/frame) + push (~30 ms) → ~13–15 fps.

## 7.4 Screenshot e analisi del framebuffer

```powershell
# PNG leggibile: apre l'app, aspetta, cattura e converte il BMP
& E:\PWA\Sparky-ESP32\tools\snap.ps1 -App launcher -Name launcher
# solo cattura (senza aprire app): la faccia
& E:\PWA\Sparky-ESP32\tools\snap.ps1 -Raw -Name face

# BMP + mappa ASCII + statistiche (l'analisi al pixel)
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\Sparky-ESP32\tools\shot.py launcher launcher
```

`snap.ps1` salva `<nome>.bmp` e `<nome>.png` in `tools/out/`: il PNG si legge direttamente
(il BMP non è leggibile come immagine dagli strumenti). Per ingrandire una zona si usa
`System.Drawing` con `InterpolationMode=NearestNeighbor` (vedi gli handoff).

`shot.py` salva `<nome>.bmp` e stampa:

- la **mappa ASCII** (1 carattere = 4×8 px) con la palette del tema (`.`, `,`, `s`, `#`, `A`,
  `G`, `Y`, `R`, `+`…), riga per riga in face unit;
- le **bande** con la percentuale di "inchiostro" per 5,6 FU;
- `-lum`: mappa di luminanza (per le foto, dove la palette non basta).

**Cosa si cerca**: il testo che esce dai bordi, il titolo accorciato (`..`) al posto di un
`???`, il badge sopra il contatore, il footer sotto i tasti, una riga che finisce sotto il
footer, la cover al posto sbagliato, lo spettro dietro la barra, le bande vuote.

## 7.5 Lo sweep delle API

```powershell
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\Sparky-ESP32\tools\api_sweep.py 192.168.100.79
```

Lo sweep chiama le route core in sola lettura, quattro endpoint POST che devono
rifiutare un body vuoto e lo stato GET di tutte le **13 app**. Non esegue le operazioni
distruttive (reboot, cancellazioni, upload, connessioni): per queste si usano test
mirati. Il numero totale cambia se il tool viene esteso; il criterio è `0 not ok`.
Con `/api/assistant/models`, `/api/assistant/voicebox`, `/api/levels` e `/api/screen` un
body vuoto può dare 400: è la risposta corretta, non un errore.

## 7.6 Il tocco e i tasti

```powershell
# un tap in face unit (la copertina del player: x 6..58, y -8..44)
Invoke-RestMethod "http://192.168.100.79/api/input/tap?x=30&y=20" -Method Post
# una riga del launcher (riga n: y = -23 + n*20,5, centro +9)
Invoke-RestMethod "http://192.168.100.79/api/input/tap?x=64&y=7" -Method Post
# i tre tasti di vetro (y circa 100)
Invoke-RestMethod "http://192.168.100.79/api/input/tap?x=21&y=100" -Method Post   # precedente
Invoke-RestMethod "http://192.168.100.79/api/input/tap?x=64&y=100" -Method Post   # conferma
Invoke-RestMethod "http://192.168.100.79/api/input/tap?x=107&y=100" -Method Post  # successivo
# un tasto laterale: short/long  (boot = KEY_UP, pwr = KEY_DOWN)
Invoke-RestMethod "http://192.168.100.79/api/input/button?btn=boot&kind=long" -Method Post
```

**Le gesture sono in face unit, non in pixel** (è l'errore più facile: `?x=92&y=175` non
colpisce nulla, `?x=30&y=20` sì). Le coordinate valide coprono **tutto** il pannello:
`x 0..128`, `y −44,9..111` (prima la validazione era in pixel e la metà alta non era
iniettabile).

Attenzione al **tap sui tasti di vetro**: è la stessa pressione che fa scattare il tasto,
quindi la pagina deve ignorare i tap con `gestureY > 89` (il player chiudeva il fullscreen
premendo "successivo").

### Lo schermo spento

```
POST /api/screen {"on":false}          → seriale: "screen: off (web)" + "screen: off panel off"
POST /api/input/tap?x=64&y=20&ms=200   → NESSUN "screen: on" (sotto i 500 ms il tocco non sveglia)
POST /api/input/tap?x=64&y=20&ms=800   → seriale: "screen: on (touch 500ms)"
POST /api/input/button?btn=boot&kind=short → seriale: "screen: on (button)"
```

- Il tasto **BOOT o PWR corto sulla faccia** spegne il vetro (`screen: off`); **PWR tenuto 1,5 s**
  lo spegne da qualsiasi pagina.
- A schermo spento un tocco **corto** non fa nulla: non sveglia, non arriva alle pagine. Un
  tocco **tenuto ≥ 500 ms** sveglia, e il rilascio è consumato: seriale
  `screen: waking hold released (no page saw it)` e la pagina sotto non riceve nulla (con il
  launcher aperto deve restare il launcher, nessuna app si apre).
- Anche un tasto fisico o una **scossa** svegliano, e la pressione che sveglia viene consumata
  (non esegue anche la sua azione): serve una seconda pressione per agire.
- A schermo spento la CPU scende a 80 MHz e `/api/info` risponde `screenOn:false, lowPower:true`.
  Durante i test si legge lo stato con la console: `screen` stampa `off|on`, `panel on|off`,
  `lowpower`, MHz, luminosità, secondi di inattività e le due soglie (in minuti).

## 7.7 Il player

```powershell
Invoke-RestMethod "http://192.168.100.79/api/app/music" -Method Post | Out-Null   # apre
Invoke-RestMethod "http://192.168.100.79/api/app/music?cmd=ok" -Method Post        # play
Start-Sleep 5
(Invoke-RestMethod "http://192.168.100.79/api/app/music") | Select-Object state,track,index
```

La pagina MP3 ha il **player in alto** (stato, progresso, volume) e sotto la **libreria** come
track list (indice, nota, nome, dimensione, play; il brano in corso è evidenziato con l'equalizzatore).
Il volume è quello del device; lo stato si aggiorna ogni 4 s mentre la pagina è aperta.
```

Atteso: `state=playing`, `track` = titolo ID3, `index` che avanza con `cmd=next`.
La copertina segue la **selezione** (anche prima del play) e si aggiorna col cambio brano,
anche in fullscreen. Se la canzone non ha copertina resta l'icona con titolo e spettro.

## 7.8 La galleria

- `GET /api/app/gallery` → `state=photo`, `index`, `count` (64 foto su `/sparky/photos`).
- **Tap sulla foto** → zoom **1x → 2x → 3x → 1x** (sempre centrato); il **pan** è il
  trascinamento con la foto ingrandita.
- **Doppio tap** (due tap entro 400 ms, stesso punto) → schermo intero; un tap esce.
- **Tasto centrale** → slideshow: parte **in fullscreen** sulla foto corrente, cambia foto
  ogni 5 s; un tap durante lo slideshow lo ferma e torna alla foto attuale. In fullscreen
  non ci sono striscia, testi, barra, badge né icona di rete.
- Verifica visiva: `snap.ps1 -Raw` prima/dopo lo zoom deve cambiare (e la riga in basso
  mostra `x2 …`). Il primo ingresso in una foto senza `.vth` decodifica (1–2 s); dal secondo
  è immediato.

## 7.9 La pagina News

- `GET /api/news` → `{loading, count, error, items:[{t,s}]}`; `POST /api/news?cmd=refresh`
  avvia un aggiornamento (ritorna subito: il fetch è un task).
- Sul vetro: `POST /api/app/news`, aspettare **10–15 s** (DNS + TLS + due feed) e catturare.
  La riga di stato dice `2 sorgenti - 0m`; il contatore in alto è il numero di titoli.
- Se compare `memoria bassa` il blocco contiguo era sotto 30 KB (assistente in corso):
  chiudere l'assistente e riprovare.
- Le sorgenti si cambiano dal web (scheda **News**) o direttamente in `/feeds.json`; il
  vetro usa le stesse: nessun secondo elenco.

## 7.10 Il telecomando `/control`

Aprire `http://<ip>/control` dal browser:

- la pagina parte **disconnessa**: premere **Start** per vedere l'anteprima (~1,5 fps) e
  abilitare i tasti;
- il tap sull'immagine arriva al device come tocco (verificabile aprendo un'app dal
  launcher visualizzato);
- i tasti BOOT/PWR e ◀ OK ▶ chiamano le stesse API dei paragrafi precedenti;
- **Stop** ferma anteprima e tasti; la pagina torna a "disconnesso" e non fa più richieste.

È il modo più rapido per provare una schermata senza monitor seriale né script.

## 7.11 Il seriale

```powershell
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\Sparky-ESP32\tools\serial_log.py log 12
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\Sparky-ESP32\tools\serial_log.py send "perf" 3
```

Il seriale è **solo diagnostica**: `Serial.setTxTimeoutMs(0)` fa sì che una scrittura non
blocchi il frame. Se serve un log continuo, si apre `serial_log.py log N` e si tiene il
monitor collegato: il frame non rallenta (misurato 17–30 fps in entrambi i casi).

## 7.12 Touch CST816S e Game Boy

Il rilascio CST816S ha due livelli di verifica:

1. test host deterministico di `Touch.cpp`, che simula `Down → Contact → Up`, fingers stale
   e INT bloccato basso, poi un nuovo Down alle stesse coordinate e il watchdog dei 5 s;
2. prova manuale sul vetro, perché l'API di input non genera il contatto elettrico del
   controller.

Per il Game Boy:

```powershell
# apre l'app; lo stato deve passare da closed a browsing
Invoke-RestMethod "http://192.168.100.79/api/app/gbc?action=open" -Method Post
(Invoke-RestMethod "http://192.168.100.79/api/app/gbc") | Select-Object state,active

# screenshot della pagina corrente
Invoke-WebRequest "http://192.168.100.79/api/screen.bmp" -OutFile tools/out/gbc-test.bmp

# A/B e chiusura: BOOT breve=A, PWR breve=B, PWR lungo=torna alla home
Invoke-RestMethod "http://192.168.100.79/api/input/button?btn=boot&kind=short" -Method Post
Invoke-RestMethod "http://192.168.100.79/api/input/button?btn=pwr&kind=short" -Method Post
Invoke-RestMethod "http://192.168.100.79/api/input/button?btn=pwr&kind=long" -Method Post
```

### L'audio del Game Boy

L'audio si verifica senza orecchio: l'APU MiniGB viene renderizzata nel loop, i campioni
mono a 16 kHz finiscono nella coda del `Player` e l'I2S li scrive nel codec. I numeri
nell'API dicono se la catena funziona.

```powershell
# 1. avvia la ROM (indice 0 = Aliens, 14 = Tetris DX nell'elenco del device)
Invoke-RestMethod "http://192.168.100.79/api/app/gbc?cmd=load&arg=0" -Method Post
Start-Sleep -Seconds 12

# 2. la ROM suona?
(Invoke-RestMethod "http://192.168.100.79/api/app/gbc") |
  Select-Object state,gameTitle,apu,audioFrames,audioNonZeroFrames,audioPeak

# 3. i campioni sono usciti davvero?
(Invoke-RestMethod "http://192.168.100.79/api/diag") |
  Select-Object pa,pPushed,pQueued,i2sWritten,i2sTimeouts,codecOk,rxPeak
```

I criteri sono: `state=playing`, `apu:true`, `audioNonZeroFrames>0`, `audioPeak>0`;
`pPushed` e `i2sWritten` crescono insieme (~16.000 campioni al secondo, il tasso
dell'APU), `pQueued` resta sotto un secondo di audio (nessun backlog), `i2sTimeouts:0` e
`codecOk:true`. `rxPeak` non zero indica il ritorno acustico del codec.

Misure del rilascio del 2026-11-20 (Tetris DX sul device): `audioFrames:403536`,
`audioNonZeroFrames:50272`, `audioPeak:14322`; in 5 s `pPushed` e `i2sWritten` sono
cresciuti di ~81.600 campioni, `pQueued:2832`, `i2sTimeouts:0`, `codecOk:true`,
`rxPeak:9648`. La prova host (harness Peanut-GB + APU compilato con MSVC) dà gli stessi
picchi: Tetris 14322, Rayman 21483, Blade 17899; Aliens e Asteroids restano muti
(nessuna musica in quei dump).

Nel rilascio del 2026-11-20 sono stati verificati: API GBC, screenshot, BOOT breve, PWR
lungo, rilascio touch via test host e audio (APU, catena I2S, codec). La verifica manuale
del dito sul vetro, dei pulsanti fisici e dell'udibilità sullo speaker resta una prova
distinta.

### I comandi della pagina Game Boy (regressione)

La precedenza tra la shell e la pagina è la cosa fragile di questa API: `open`, `close`,
`back` e `home` sono della shell, tutto il resto è della pagina. La sequenza sotto verifica
che ogni comando arrivi a chi gli spetta e che nessuno azzeri il gioco in corso.

```powershell
$b = "http://192.168.100.79/api/app/gbc"
Invoke-RestMethod "$b?cmd=library" -Method Post   # -> {"ok":true,"action":"library"}
(Invoke-RestMethod $b).state                      # browsing
Invoke-RestMethod "$b?cmd=load&arg=0" -Method Post # -> {"ok":true,"action":"load","index":0}
Start-Sleep -Seconds 3
(Invoke-RestMethod $b) | Select-Object state,gameTitle   # playing ALIENS
Invoke-RestMethod "$b?cmd=open" -Method Post     # -> {"ok":true,"action":"open"}
(Invoke-RestMethod $b).state                      # playing: open NON azzera il gioco
Invoke-RestMethod "$b?cmd=library" -Method Post  # -> {"ok":true,"action":"library"}
(Invoke-RestMethod $b).state                      # browsing (la pagina resta sul vetro)
Invoke-RestMethod "$b?cmd=rescan" -Method Post    # -> {"ok":true,"action":"rescan"}
Invoke-RestMethod "$b?cmd=back" -Method Post      # -> {"ok":true,"action":"close"} (è la shell)
```

I criteri sono: `library` → `browsing`, `load` → `playing` con il titolo della ROM,
`open` **non** cambia lo stato né il titolo, `rescan` rilegge la scheda **senza** fermare un
gioco in corso (con il gioco avviato lo stato resta `playing`), `back` → `closed`.
Il seriale deve dire `gbc: back to library` e `gbc: scanned N ROMs total` (N = le ROM
presenti in `/sparky/gbc`: 16 con la ROM di prova staged, 15 senza).

### Il vetro spento e la sveglia (regressione)

Il Game Boy è l'unica pagina che si trova con il display spento: senza l'accordo con la
gestione del risparmio energetico, i comandi web arriverebbero a un device addormentato e
sembrerebbero non fare nulla. La prova copre i tre punti dell'accordo.

```powershell
$b = "http://192.168.100.79/api/app/gbc"
# 1. display spento (attendere la soglia di inattività, o spegnerlo a mano)
(Invoke-RestMethod "http://192.168.100.79/api/info").screenOn   # False
# 2. un comando qualunque sveglia il vetro e la radio
Invoke-RestMethod "$b?cmd=load&arg=0" -Method Post
(Invoke-RestMethod "http://192.168.100.79/api/info") |
  Select-Object screenOn,netOk,lowPower        # screenOn True, netOk True
# 3. la lettura dello stato è attività: la pagina aperta tiene vivo il device
#    (con la scheda Game Boy aperta nel browser, oltre i 300 s di inattività)
(Invoke-RestMethod "http://192.168.100.79/api/info") |
  Select-Object uptime,screenOn,netOk,lowPower  # uptime > 300, screenOn True
```

I criteri sono: dopo il comando `screenOn=True` e `netOk=True`; con la pagina aperta e un
gioco avviato, a oltre 300 s di uptime il device è ancora `screenOn:true`, `lowPower:false`.
Il client web **non** deve mandare un keep-alive `POST /api/screen {"on":true}`: la
lettura periodica dello stato basta e quella richiesta aggiuntiva ha fatto fallire il
frame HTTP dell'endpoint `/api/screen`.

Attenzione: `POST /api/screen {"on":false}` **non** va usato dai test remoti: spegnere il
pannello dalla rete lascia la richiesta appesa e il device sparisce dalla rete (recuperabile
riavviando il chip via `esptool chip-id`, che resetta il chip). Il wake via comando
dell'app Game Boy è il percorso sicuro.

Attenzione: **aprire la porta seriale (`COM10`) può riavviare il device**: l'ESP32-S3 è
sulla USB-UART e il reset automatico della porta (DTR/RTS) arriva al chip
(`rst:0x15 (USB_UART_CHIP_RESET)`). Il banner di avvio che si vede nel log non è quindi un
crash: è il reset del monitor. Per guardare il seriale mentre il device lavora serve un
terminale che non tocchi DTR/RTS (o un `pyserial` con `dtr=0`).

### La scheda Game Boy del web

La prova end-to-end della scheda (`src/web/assets/tabs/gbc.js`) si fa sul device vero, non
sul mock: aprire `http://192.168.100.79/` → Media → Game Boy → Start. I criteri sono: lo
stato diventa "connesso", l'anteprima mostra il vetro (ms e dimensione del fotogramma),
la libreria elenca le ROM della scheda e premere una ROM la avvia. Il comando si vede nel
seriale (`gbc: loaded '…'`) e in `/api/app/gbc` (`state=playing`).

Nella console del browser non devono comparire errori di rete dopo l'avvio della scheda:
`ERR_CONTENT_LENGTH_MISMATCH` su `/api/screen.vlq` significa che il server ha scritto un
byte in più della lunghezza dichiarata (vedi `5-API-HTTP.md` §5.4), `ERR_EMPTY_RESPONSE`
su `/api/screen` che una richiesta è stata interrotta a metà. La console del browser va
controllata **dopo** il ricaricamento della pagina: le schede servono `Cache-Control:
no-store`, quindi un reload prende sempre il JS nuovo.

### I dati di prova sulla scheda

```sh
# i media generati (ROM di prova, toni, immagini): non serve nessuna ROM commerciale
py testdata/stage_testdata.py --set smoke --base-url http://192.168.100.79

# il set demo del robot vero (foto + streams.json con la password redatta)
py testdata/stage_testdata.py --set device --base-url http://192.168.100.79
```

Lo script rilegge ogni file e confronta il checksum con `testdata/manifest.json`: la
lista delle cartelle non basta, perché nasconde le immagini (`.jpg`/`.png` vengono
filtrate come copertine). Il set `device` **non** va caricato sul robot che ha quelle
telecamere: `streams.json` ha la password redatta.

## 7.13 Checklist di accettazione

Per ogni modifica che tocca l'UI o un servizio:

- [ ] build OK (RAM e Flash entro i limiti dichiarati dal manifest)
- [ ] `boot_test.py 3 10` → 3/3
- [ ] `/api/perf`: fps e heap nella norma (nessun peggioramento non spiegato)
- [ ] `/api/screen.bmp` della pagina modificata: niente testo fuori bordo, niente
      sovrapposizioni (badge, footer, tasti), niente bande vuote, niente `???`
- [ ] `api_sweep.py` → 0 errori
- [ ] l'app apre e chiude: `/api/app/<id>` → `active` vero/falso, `state` corretto
- [ ] le risorse rilasciate: heap e PSRAM tornano ai valori di prima della chiusura
- [ ] se tocca un'app: un giro completo dal vivo con `/control` (tap sull'immagine + i tre
      tasti) oltre alle API
- [ ] se tocca il tempo: `/api/info` → `rtcValid:true` e `time` che avanza di minuto in minuto
- [ ] se tocca il touch CST816S: test `Down → Contact → Up` + prova manuale del lift-off
- [ ] se tocca GBC: apertura, stato, screenshot, A/B, HOME, rilascio delle risorse e
      audio (`apu:true`, `audioNonZeroFrames>0`, `audioPeak>0`, `i2sTimeouts:0`)
- [ ] commit con le misure nel corpo

## 7.14 Cosa non si può testare da remoto

- Il **tocco reale** (le dita): l'API inietta tap e tasti e `/control` li invia dal browser,
  ma il trascinamento (pan), il doppio tap "vero" e i difetti del controller (letture
  intermittenti, salti di coordinate) vanno provati sul vetro.
- I **colori percepiti**: il BMP dice i pixel, non la resa.
- Il **rumore**: l'audio si verifica con lo stato e i log, non con l'orecchio (a meno di non
  ascoltare il robot).
## 7.15 Le pagine nuove (web)

- **Stats**: intervallo selezionabile (1 h … 30 giorni, default **24 ore**). Con
  `GET /api/stats?hours=24` si vede il totale e i bucket; 24 h ≈ 1,5 s.
- **Brain** (era `/faces`, che ora è un 302 a `/?tab=brain`): il viso dal vivo
  (`/api/face/live`, ~8 richieste al secondo), la galleria delle 56 espressioni e la rete
  dei passaggi. Verifica veloce: "Love" deve mostrare gli occhi a cuore e la decorazione
  HEARTS; "Dizzy" le spirali che girano; "Hypno" gli anelli concentrici.
- **La pagina contro il vetro**: `tools/facecheck/` compila il renderer del firmware e
  confronta i due fotogrammi (vedi il README dello strumento).
- **Disconnetti / Riconnetti** nell'header: da disconnessi la pagina non manda **nessuna**
  richiesta (verificato: 0 richieste in 6 s); Riconnetti riparte. Dopo **Riavvia** la
  pagina interroga `/api/info` ogni 5 s e si riconnette da sola al ritorno del robot.
- **BLE**: con `bleEnabled` la scansione (`POST /api/ble/scan`) deve elencare le
  periferiche vicine. Il toggle runtime non riavvia e deve mantenere il web raggiungibile;
  se mancano i 90 KB liberi o il blocco da 32 KB, il flag viene annullato e la radio resta
  spenta.
- **BLE Scanner, il giro completo dal vetro** (verificato il 2026-11-21, 5 periferiche tra
  cui un Quest 3). Il tap si inietta in **face unit** (x 0..128, y −44,9..111): la riga
  "Bluetooth" è la prima, il suo centro è `y = −15`.

  ```powershell
  # 1. la pagina sul vetro
  Invoke-RestMethod "http://192.168.100.79/api/app/ble?cmd=open" -Method Post
  # 2. il dito sulla riga "Bluetooth": la radio non entra accanto al web -> riavvio
  Invoke-RestMethod "http://192.168.100.79/api/input/tap?x=40&y=-15" -Method Post
  ```

  Console attesa: `ctl: task start (want on, restart allowed 1)`, `ble: not enough internal
  heap (…)`, `config: saved /system.json`, `ctl: done (ok 0, restart 1, flag 1)`,
  `rebooting...`, poi al boot `boot: reset 3, bleEnabled 1`, `ble: ready, MAC …` e
  `ble: advertising started`.

  Al boot in modalità BLE la pagina **si apre da sola** (non serve `app ble`):
  `ble: mode on, the scanner page is on the glass (tap Bluetooth to bring the web back)`,
  la scansione parte e il comando `ble` stampa `page: open cursor 0 devices N`. Verificato
  così: dopo il riavvio `page: open` compare senza che il client apra nulla.

  In modalità BLE il web non risponde (atteso): `ble` elenca i dispositivi, `ble off` libera
  la radio (`free internal heap ~81 KB`) e il web torna senza riavvio (`web: ready at
  http://…`); l'uptime deve continuare a salire (nessun reboot). Il web viene saltato solo
  se la radio è accesa: se `Ble::begin()` fallisce al boot, il web parte e il flag si azzera.
- **Il tap iniettabile**: `/api/input/tap` accetta face unit (non pixel: è la pagina
  `/control` a convertire). Un tap in pixel (es. `y=85`) finisce fuori lista e la pagina
  non reagisce: non è un bug della pagina.

## 7.16 Il notificatore
- `POST /api/notify {"text":"Ciao"}` → il fumetto mostra il testo; `GET /api/notify` dice
  `active/current/queued`.
- Due messaggi: il secondo resta in coda e parte da solo alla fine del primo.
- `POST /api/notify/cancel` (o un tocco sul vetro) ferma audio e typing; la coda prosegue.
- `{"text":"...","tts":true}`: la voce arriva dal server del profilo attivo; se il server
  non risponde resta il solo testo (seriale: `notifier: tts base ...`).
- `audioFile`/`audioUrl`/`audio` (base64): WAV; altri formati non sono decodificabili sul
  device (nessuna transcodifica on-the-fly).
- Categorie: `notifyMask=0` azzera i messaggi di sistema; con `notifyMask=1` resta solo la
  rete (`wifi off`/`wifi on` da console → `notifier: queued ...`). `notifyTts=true` chiede la
  voce; se il server non risponde, il messaggio resta testuale.
- Pannello web Impostazioni → Notifiche: toggle, categorie, “Invia prova”; la pagina API
  ha i gruppi collassabili con esempi e pulsante Prova.

## 7.17 Wi-Fi: radio spenta per risparmio

- Settings → Rete → **WiFi off** (o il selettore nella scheda Connettività): 0 = mai.
- Prova via console: `wifi timeout 1` (1 min), `screen off`, dopo ~60 s la seriale dice
  `net: radio off (screen idle)` e l'heap cresce di ~24 KB (i buffer della radio tornano);
  `wifi` stampa `radio off`.
- `screen on` (o il tasto, il movimento, il tocco 500 ms): `net: radio on, joining again`
  e poi `net: link up`: la pagina torna raggiungibile senza riavvio.
- Con radio accesa e link su, spegnere e riaccendere lo schermo **non** tocca la radio
  (nessun `radio off` e nessun `net: retry`).
- Mentre la radio è spenta il device non è raggiungibile via rete: solo il vetro o la
  console seriale possono riaccenderlo.

## 7.18 La voce con un server locale (offline)

La verifica della voce non richiede un provider cloud: basta un server vocale sulla rete
locale. Il percorso documentato è
[AiLocalVoiceServer](https://github.com/marcoand75/AiLocalVoiceServer) (porta `17500`),
descritto per intero in **10-Sintesi-vocale-locale.md**. Sequenza minima:

```powershell
# 1. il server è vivo e raggiungibile dal PC?
curl http://<ip-del-server>:17500/health

# 2. il robot lo raggiunge?
Invoke-RestMethod "http://192.168.100.79/api/assistant/verify" -Method Post `
  -ContentType "application/json" -Body '{"url":"http://<ip-del-server>:17500"}'

# 3. il robot parla (la notifica deve uscire dallo speaker)
Invoke-RestMethod "http://192.168.100.79/api/voice/tts?text=Buongiorno" -Method Post
(Invoke-RestMethod "http://192.168.100.79/api/voice/status") | Format-List

# 4. il robot capisce (STT dal microfono, poi LLM, poi TTS)
Invoke-RestMethod "http://192.168.100.79/api/chat?text=Sai leggere i tuoi sensori?" -Method Post
```

I criteri sono: `ok:true` nella verifica del profilo, `voice/status` con `ok:true` e
`error` vuoto, audio sullo speaker e risposta in chat. Il **degrado** è il caso da
verificare per primo: con il server spento la notifica resta testo e la pagina Voce
scrive l'errore (`connection refused` è il sintomo tipico) — il firmware non si blocca e
non va in crash.

Per l'uso su **Android** il server gira sull'app (API su `:17500`, modelli GGUF scelti con
il pulsante «Sfoglia cartella» e copiati nello storage interno dell'app): la rete è la
stessa del robot e l'IP del telefono va nel profilo. Attenzione: se il telefono cambia IP
il profilo va aggiornato, altrimenti la sintesi fallisce con `connection refused` anche se
il server è sano.

# Passata di verifica visiva e correzioni UI — 14/11/2026 (sera)

> **Snapshot storico — superseded (2026-11-20).** Il registro conserva i difetti e le
> correzioni della passata del 14/11/2026. Per procedure e checklist correnti usare
> [`../7-Testing.md`](../7-Testing.md) e [`../8-Limiti-e-aperto.md`](../8-Limiti-e-aperto.md).


Obiettivo: rivedere ogni schermata del firmware `sparky-amoled`, correggere difetti
grafici e di usabilità, e verificare il comportamento funzionale (musica, galleria, API).
Tutte le correzioni sono state compilate, flashate via USB seriale (`<PORT>`) e verificate con screenshot
(`tools/snap.ps1`) e test di avvio.

## Difetti trovati e corretti

### Decodifica immagini (la causa della galleria "nera")
- `hw/AmoledLcd.cpp` — `jpegDraw()` sommava `jpgOffX/jpgOffY` alle coordinate del
  callback JPEGDEC, che sono **già assolute** (`jd.x = iJPEG->iXOffset`). Ogni foto veniva
  spostata del proprio offset di letterbox (es. 24 px a destra e 134 px in basso): il
  fotogramma restava nero con solo una striscia di rumore in basso. Stessa cosa per le
  copertine MP3. Rimosso il doppio offset.
- `ui/GalleryScreen.cpp` — l'anteprima `.vth` è impacchettata larga 184, ma
  `blit565Region` riceveva `VIEW_W` (368) come stride: le righe venivano lette a metà
  dell'immagine successiva (banda di rumore). Aggiunto `stride_` (184 per l'anteprima,
  368 per la decodifica fresca) e passato quello.
- `ui/GalleryScreen.cpp` — le anteprime scritte con il bug precedente restavano corrotte:
  la magia del file passa da `VTH2` a `VTH3`, quindi le vecchie vengono ignorate e la
  foto viene ridecodificata.
- `ui/GalleryScreen.cpp` — `open()`/`next()`/`prev()` decodificavano dentro l'handler
  HTTP: `POST /api/app/gallery` andava in timeout (20 s). Ora armano `loadPending_` e la
  decodifica avviene nel loop dell'app: la POST risponde in ~100 ms (api_sweep: 102 ms).

### Footer globale (`ui/UiKit.cpp`)
- L'ellissi UTF-8 `…` non esiste nel font 5x7: `Canvas::text()` la rende come tre `?` e
  la misura come tre celle, quindi ogni footer finiva con `h???`. Sostituita da un
  helper ASCII (`fitTail`/`fitHead`) che taglia con `..`.
- Il footer era una sola riga centrata (`"tap: apri  -  hold: home"` = 24 caratteri,
  più larga del vetro): il suggerimento veniva tagliato a metà parola. Ora è a due
  colonne: azione della pagina a sinistra, `hold` + piccola casa a destra (il gesto non
  si perde mai, e ogni hint può essere tagliato da solo).
- `header()` — il titolo poteva finire sotto il contatore (`INFORMAZIONI` 65 FU contro
  il contatore che parte a 86): ora il titolo viene accorciato, il contatore mai.
- `listRow()` — un valore troppo largo partiva con x negativa e si stampava sopra
  l'etichetta (`Modello` + `gemini-2.0-flash-exp`). Ora il valore viene tagliato a fine
  stringa con `..` e lo slot è calcolato dopo l'etichetta.
- `statusRow()` — stesso clamp, ma con `..` e mantenendo la coda (unità).
- La riga `hold` non veniva mai mostrata su Diagnostics (default `swipe: rows`).

### Info (`brain/InfoScreen.cpp`, `main.cpp`)
- La Wi-Fi row e la IP row mostravano lo stesso indirizzo (`d.net = Net::ip()`); ora la
  prima è l'SSID (`Net::ssid()`), la seconda l'IP.
- 7 righe a passo 7.4 FU finivano sotto il footer (`Acceso da` sopra `hold: home`):
  tolta `Flash` (resta in Diagnostics), 6 righe a 7.8 FU, y0 = 31 → ultima riga a 77.
- `line()` ora taglia il valore da sinistra se invaderebbe l'etichetta.

### Impostazioni (`ui/Settings.cpp`)
- Il ciclo di disegno controllava solo la testa della riga (`y > LIST_BOTTOM`): l'ultima
  card finiva sotto il footer e la barra dei pulsanti. Ora controlla `y + ROW_H`.

### Musica (`ui/MusicScreen.cpp`)
- `cy0` da -10 a -8: la seconda riga del titolo toccava la copertina.
- La barra volume partiva a `x+14` sotto la "L" di "VOL": ora `x+19`.
- La "X" di chiusura era disegnata a x negativa (fuori dal vetro) e la zona di tap era
  `x >= 99`: ora sta nel varco fra titolo e contatore (72 FU) con tap 66..79.
- `"in riproduzione"` (80 FU) usciva dal bordo destro: stato in una parola
  (`suona`/`pausa`/`fermo`).
- Il clear del tempo trascorso era largo 16 FU fissi mentre "0:31" ne occupa ~27: la
  cifra nuova si sovrapponeva alla vecchia e dopo pochi secondi diventava un blocco
  bianco pieno. Ora il clear usa `textWidth(t1)`. Aggiunto anche un clear più alto attorno
  alla barra, per non lasciare la scia del cursore.
- La pagina seguiva l'indice selezionato, non il brano in riproduzione: se il brano parte
  dal web, ora la selezione si allinea (`WebService::musicCurrentName()`).
- Footer coerente con lo stato: in pausa mostra `ok: play`.

### Apertura app (`main.cpp`)
- `openApp()` chiudeva e riapriva anche l'app già attiva: `POST /api/app/music` sul player
  aperto fermava il brano e rilasciava il decoder ("music: decoder stopped"). Ora è
  idempotente.

### Decoder MP3 (`web/WebService.cpp`)
- Il task usava `f.position()/f.size()` per capire la fine: un handle invalidato (la UI
  apre/chiude un file per la miniatura della copertina) riporta size 0 e la canzone
  "finiva" dopo 4 s. Ora la dimensione è memorizzata e, se una lettura torna 0 con dati
  ancora da leggere, il file viene riaperto alla posizione raggiunta.

### Wi-Fi (`ui/WifiSetup.cpp`)
- Le reti con SSID vuoto (AP nascosti) comparivano come card bianche senza nome: ora
  vengono saltate, insieme ai duplicati.

### Assistente (`ui/AssistantScreen.cpp`)
- Riga modello: da `Modello gemin..` a `Model 2.0-flash` (tolto il prefisso provider e il
  suffisso `-exp`, che non entravano nella riga).

### Diagnostica (`ui/Diagnostics.cpp`)
- `checks_[].color = (uint8_t)color` troncava un `Rgb` a 8 bit: i valori erano blu scuro
  quasi illeggibili (0x0000BE). Ora il colore è completo.
- Valori accorciati per entrare nella riga: `Display 368x448`, `Uscita <n>` (con `/t` solo
  se ci sono timeout), `Microfono <peak>`.

## Verifica

- Build: RAM 45.3%, Flash 37.0%.
- Boot test: 5/5 puliti.
- `tools/api_sweep.py`: 38 ok / 0 not ok (apertura app 55–144 ms).
- `/api/perf` a riposo (launcher): 24 fps, heap 87.8 KB, largest 41 KB.
- Screenshot verificati: launcher, impostazioni (+scroll), assistente, verifica, info,
  musica (fermo/riproduzione/pausa), galleria (decodifica + anteprima + next), overlay
  Wi-Fi, faccia.

## Note / aperti
- Con la musica in riproduzione il loop scende a ~13 fps (push ~36 ms + decode ~4 ms):
  è il costo noto del push a schermo intero, non una regressione di questa passata.
- L'anteprima della galleria resta a metà risoluzione al primo ingresso (è una 2x step
  della miniatura): comportamento voluto e ora corretto.
- Restano aperti i punti P8/P9/P10 della analisi architetturale.

## Seconda passata — tocco, player MP3, galleria (segnalazioni dell'utente)

### La causa comune: il tap non esisteva
`hw/Touch.cpp` — quando il dito si alza, il controller non riporta coordinate e `read()`
restituiva un punto azzerato. `Sensors` misura il movimento proprio su quel frame, quindi
ogni tap risultava uno swipe da (0, -44.9): nessuna pagina vedeva mai `G_TAP`. Ora il
punto resta l'ultimo valido e viene azzerato solo il flag `down`.
Effetti collaterali spariti: tap sulle righe delle impostazioni, tap sull'immagine in
galleria, tap sulla copertina, tap sullo schermo intero, e il "doppio movimento" del tasto
sinistro (il tap generava anche uno swipe che spostava il cursore).

- `main.cpp` — i tre tasti di vetro ora usano un latch per pressione: si arma al tocco e
  si azzera solo al rilascio, quindi un dito che oscilla fra due zone non fa più partire
  due volte lo stesso tasto.
- `ui/Settings.cpp` — `rowAt()` non considerava lo scroll: dopo una pagina il tap cadeva
  sulla riga sbagliata (o su un titolo di categoria, che non fa nulla).
- `ui/Launcher.cpp` — stesso errore: `rowAt()` restituiva l'indice *visibile*, non quello
  dell'app, quindi dopo lo scroll si apriva un'altra voce.
- `web/WebService.cpp` — `/api/input/tap` accettava solo pixel positivi (la metà alta del
  vetro non era iniettabile) e il fallback JSON assegnava un bool a y. Ora le coordinate
  sono face units valide su tutto il pannello.

### Player MP3
- Copertina e titolo seguono la **selezione**, non solo il brano in riproduzione:
  `ensureLoaded()`/`ensureBig()` ricavano il percorso dal file selezionato.
- Le cache su SD si chiamano `<base>..thumb` / `<base>..big` (doppio punto, effetto di un
  off-by-one storico): la derivazione del percorso ora produce esattamente quei nomi, e
  la cache grande accetta anche la magia `VTH2` dei primi build. Prima il percorso
  risultava `<base>..jpg` (inesistente) e la copertina grande non si trovava mai.
- La pagina grande non restava più bloccata sul segnaposto: `drawCoverFull()` si ridisegna
  quando lo stato della cache cambia (la decodifica arriva un istante dopo il tap).
- Il titolo nel fullscreen veniva tagliato ai due lati ("fera Ebbasta - Bancom"):
  ora è accorciato con `..` e centrato.
- `toggle()`: se il brano è in pausa e le frecce hanno spostato la selezione, OK avvia il
  brano selezionato (prima riprendeva sempre quello caricato).
- La selezione si allinea al brano avviato da fuori (web/assistente).
- Il tempo trascorso non lascia più un blocco bianco (il clear era largo 16 FU fissi).

### Galleria
- Tap = zoom 1x/2x centrato (il footer prometteva "tap: zoom" ma il tap passava alla foto
  successiva); doppio tap = schermo intero; trascinamento = pan quando è ingrandita.
- `zoomBy()` non riscalava il pan: ogni zoom apriva l'angolo in alto a sinistra. Ora il
  punto sotto il centro del vetro resta fermo.
- Il tap sulla striscia in basso (o sui tre tasti) non fa più zoom.
- La riga del nome mostra prima il fattore (`x2  IMG-...`) perché viene accorciata a destra.

### Verifica
- Build RAM 45.3% / Flash 37.0%, boot test 5/5 puliti, `api_sweep` 38 ok / 0 not ok.
- Perf a riposo: 19-24 fps, heap 88 KB / 47 KB largest.
- Provati con tap iniettati: tap su riga impostazioni (30% -> 40%), tap copertina ->
  fullscreen con art, tap foto -> x2 centrato, pausa + next + play -> parte il brano
  selezionato, copertina visibile prima del play.

## Terza passata — orologio, galleria, player, Wi-Fi, pagina di controllo

### Orologio: NTP non è mai stato avviato
Il commento in `main.cpp` parlava di "NTP-synced system clock", ma `configTime()` non
esisteva nel firmware: l'ora di sistema restava al 1970, l'RTC (uscito di fabbrica al
2000-01-01) non veniva mai scritto e la pagina mostrava `--:--`. Ora, appena la rete è
su, si imposta `TZ=CET-1CEST,M3.5.0,M10.5.0/3` e si chiama `configTime(0,0,pool.ntp.org,
time.cloudflare.com,it.pool.ntp.org)`; se la prima sincronizzazione non arriva si
riprova ogni 30 s finché l'RTC non è scritto. Verificato: `rtcValid:true`, ora locale
corretta e secondi che avanzano.

### Galleria
- Il tasto centrale della barra mostra **play/stop dello slideshow** (nuova modalità
  "gallery" in `drawTouchButtons`).
- Il tap cicla lo zoom **1x → 2x → 3x → 1x**, sempre centrato (`zoomBy` riscala il pan).
- Lo slideshow parte **in fullscreen** sulla foto corrente; un tap durante lo slideshow
  lo ferma e torna alla pagina con la foto attuale.
- In fullscreen c'è **solo la foto**: niente striscia, niente testi, niente barra e
  niente badge di rete/attività (`pushFrame(canvas, chrome=false)`).

### Player MP3
- In fullscreen i tasti precedente/successivo aggiornano **copertina e titolo**: `skip()`
  azzera la cache grande e la ricarica; se la canzone non ha copertina resta l'icona con
  spettro e titolo.
- Il tap sui tasti di vetro non chiude più il fullscreen (la barra è del guscio).
- Il chip LINEARE/CASUALE commuta davvero (prima il tap era classificato come swipe) e
  l'ordine casuale usa `esp_random()` (Arduino `random()` non è seminato e ripeteva la
  stessa sequenza a ogni avvio).

### Tocco
- `Touch::read()`: con `fingers==0` e INT basso restituisce l'ultimo punto valido invece
  dei registri azzerati (che finivano nella zona del tasto sinistro: era il "si sposta in
  su e poi torna giù"). I salti di posizione impossibili (>90 px in un frame) vengono
  ignorati.
- I tasti di vetro usano un latch per pressione: una sola azione per tocco.
- In Impostazioni il cursore non fa più il giro: agli estremi si ferma (il salto
  dall'alto al fondo sembrava un rimbalzo).

### Wi-Fi
Politica rifatta: ciclo rapido 1,5 / 3 / 6 / 12 / 30 / 60 / 120 / **300 s**, senza mai
arrendersi. Dopo 8 tentativi lo stato diventa FAILED per la UI ma la radio resta accesa e
un nuovo tentativo è schedulato a 5 minuti (`case FAILED` non è più un vicolo cieco).

### Pagina di controllo remoto — `/control`
Servita dal firmware (PROGMEM), stesso origin dell'API:
- anteprima del vetro con **modalità a bassa qualità**: nuovo `GET /api/screen.vlq?step=N`
  (default 4 → 92×112, ~31 KB) costruito in PSRAM e inviato in un colpo solo (~230-600 ms
  per frame, contro 1,5 s con l'invio riga per riga);
- polling **sequenziale** (un solo socket: frame ogni ~150 ms, info ogni 6 frame) per non
  far scadere le connessioni del server a socket singolo; misurato **1,3-1,8 fps**;
- stato iniziale **disconnesso**: niente viene interrogato finché non si preme Start, e
  Stop ferma tutto;
- tasti fisici BOOT/PWR (brevi e lunghi) → `/api/input/button`; i tre tasti di vetro e il
  tap sul canvas → `/api/input/tap` in face units;
- pannello con uptime, heap, rete/RSSI e ora.

Verifica: boot 3/3 e 5/5 puliti, `api_sweep` 38 ok / 0 not ok, tap dal canvas che apre
davvero l'app sul device, Stop che riporta la pagina a "disconnesso".

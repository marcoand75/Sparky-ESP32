# Passata di verifica visiva e correzioni UI — 14/11/2026 (sera)

Obiettivo: rivedere ogni schermata del firmware `vocat-eyes-amoled`, correggere difetti
grafici e di usabilità, e verificare il comportamento funzionale (musica, galleria, API).
Tutte le correzioni sono state compilate, flashate su COM10 e verificate con screenshot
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

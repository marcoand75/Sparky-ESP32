# 7. Testing

## 7.1 La regola: si misura, non si deduce

Ogni modifica si verifica con uno strumento che produce un numero o un'immagine:

| Cosa voglio sapere | Strumento |
|---|---|
| il firmware parte? | `temp/boot_test.py` |
| il frame quanto costa? | `/api/perf` |
| l'heap quanto è? | `/api/perf` (heap, largest) |
| la pagina è come deve essere? | `/api/screen.bmp` + `temp/shot.py` |
| le API rispondono? | `temp/api_sweep.py` |
| il player suona? | `/api/app/music` (state, pos) + seriale |

## 7.2 Boot test

```powershell
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\boot_test.py 5 10
```

5 reset a 1,5 s, 10 s di log ciascuno, cerca `robot ready` e `panic|Guru|abort|assert`.
Esito atteso: `5/5 boots clean`. Un `ready=False` con `panic=False` di solito è un boot più
lento del timeout (la SD si monta in 1–2 s): si riprova con più secondi prima di chiamarlo
bug.

## 7.3 Prestazioni: `/api/perf`

```powershell
(Invoke-RestMethod http://192.168.100.59/api/perf).perf
```

Restituisce `frame avg/max (fps)`, le medie per stadio (`sensors, brain, face, web, push,
decode, draw`), `heap`, `largest`, `psram`, `psramLargest`.

**Perché esiste**: il seriale è l'unico modo di vedere i numeri, ma se il monitor non è
collegato la scrittura USB CDC blocca il loop (misurato 1,4–4 s). Con `/api/perf` si misura
senza aprire il monitor.

Valori di riferimento (2026-11-14, faccia, QSPI 80 MHz, decoder lazy):

| pagina | fps | push | heap | largest |
|---|---|---|---|---|
| faccia | 20 | 21 ms | 88 KB | 45 KB |
| launcher | 30 | 15 ms | 88 KB | 45 KB |
| galleria | 30 | 15 ms | 88 KB | 47 KB |
| player | 24 | 22 ms | 50 KB | 31 KB |

## 7.4 Screenshot e analisi del framebuffer

```powershell
# BMP + mappa ASCII + statistiche (apre l'app, aspetta, cattura)
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\shot.py launcher launcher
# solo cattura (senza aprire app): la faccia
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\shot.py -raw face
```

`shot.py` salva `<nome>.bmp` e stampa:

- la **mappa ASCII** (1 carattere = 4×8 px) con la palette del tema (`.`, `,`, `s`, `#`, `A`,
  `G`, `Y`, `R`, `+`…), riga per riga in face unit;
- le **bande** con la percentuale di "inchiostro" per 5,6 FU;
- `-lum`: mappa di luminanza (per le foto, dove la palette non basta).

Il BMP si apre con un editor; per una PNG si converte con `System.Drawing` (vedi il comando
negli handoff). **Attenzione**: `System.Drawing` non ridimensiona con `HighQualityBicubic`
senza `InterpolationMode`, ma per l'analisi basta.

**Cosa si cerca**: il testo che esce dai bordi, il badge sopra il contatore, il footer sotto i
tasti, la cover al posto sbagliato, lo spettro dietro la barra, le bande vuote.

## 7.5 Lo sweep delle API

```powershell
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\api_sweep.py 192.168.100.59
```

Chiama tutte le route di lettura, le POST-only con un corpo, e le 8 app una per una.
Esito: `35 ok, 0 not ok` (con `/api/assistant/voicebox`, `/api/levels`, `/api/screen` che
rispondono 400 senza parametri: è corretto).

## 7.6 Il tocco e i tasti

```powershell
# un tap in face unit (la copertina del player: x 6..58, y -10..42)
Invoke-RestMethod "http://192.168.100.59/api/input/tap?x=32&y=16" -Method Post
# un tasto laterale: short/long
Invoke-RestMethod "http://192.168.100.59/api/input/button?btn=boot&kind=long" -Method Post
```

**Le gesture sono in face unit, non in pixel** (è l'errore più facile: `?x=92&y=175` non
colpisce nulla, `?x=32&y=16` sì). `btn=boot` = KEY_UP, `btn=pwr` = KEY_DOWN.

## 7.7 Il player

```powershell
Invoke-RestMethod "http://192.168.100.59/api/app/music" -Method Post | Out-Null   # apre
Invoke-RestMethod "http://192.168.100.59/api/app/music?cmd=ok" -Method Post        # play
Start-Sleep 5
(Invoke-RestMethod "http://192.168.100.59/api/app/music") | Select-Object state,track,index
```

Atteso: `state=playing`, `track` = titolo ID3, `index` che avanza con `cmd=next`.
La cover deve comparire **durante** la riproduzione (bug corretto: prima appariva solo in pausa
perché `ensureLoaded` marcava "fatto" anche quando la lettura SD falliva).

## 7.8 La galleria

- `GET /api/app/gallery` → `state=photo`, `index`, `count` (64 foto su `/voki/photos`).
- **Doppio tap** (due tap entro 400 ms) → schermo intero; un tap esce.
- **Zoom**: `cmd=up` / `cmd=down` (o i tasti laterali); il **pan** è il trascinamento (con il
  tocco reale), con la foto a 1× il trascinamento è libero per lo swipe.
- Verifica visiva: due catture prima/dopo devono differire (lo zoom cambia il frame).

## 7.9 Il seriale

```powershell
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\serial_log.py log 12
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\serial_log.py send "perf" 3
```

Il seriale è **solo diagnostica**: `Serial.setTxTimeoutMs(0)` fa sì che una scrittura non
blocchi il frame. Se serve un log continuo, si apre `serial_log.py log N` e si tiene il
monitor collegato: il frame non rallenta (misurato 17–30 fps in entrambi i casi).

## 7.10 Checklist di accettazione

Per ogni modifica che tocca l'UI o un servizio:

- [ ] build OK (RAM/Flash sotto#define)
- [ ] `boot_test.py 5 10` → 5/5
- [ ] `/api/perf`: fps e heap nella norma (nessun peggioramento non spiegato)
- [ ] `/api/screen.bmp` della pagina modificata: niente testo fuori bordo, niente
      sovrapposizioni (badge, footer, tasti), niente bande vuote
- [ ] `api_sweep.py` → 0 errori
- [ ] l'app apre e chiude: `/api/app/<id>` → `active` vero/falso, `state` corretto
- [ ] le risorse rilasciate: heap e PSRAM tornano ai valori di prima della chiusura
- [ ] commit con le misure nel corpo

## 7.11 Cosa non si può testare da remoto

- Il **tocco reale** (le dita): l'API inietta tap e tasti, ma il trascinamento (pan) e il
  doppio tap reale vanno provati sul vetro.
- I **colori percepiti**: il BMP dice i pixel, non la resa.
- Il **rumore**: l'audio si verifica con lo stato e i log, non con l'orecchio (a meno di non
  ascoltare il robot).
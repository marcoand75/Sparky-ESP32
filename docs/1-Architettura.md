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
| 0 | `launcher` | App | android | **sì** | – | menu | 0 |
| 1 | `music` | MP3 player | music | – | – | trasporto | 40 |
| 2 | `gallery` | Foto | photo | – | – | slide ▶/■ | 33 |
| 3 | `news` | News | news | – | – | menu | 0 |
| 4 | `info` | Informazioni | info | – | sì | menu | 0 |
| 5 | `settings` | Impostazioni | settings | – | sì | menu | 0 |
| 6 | `assistant` | Assistente AI | assistant | – | – | menu | 0 |
| 7 | `diag` | Verifica globale | check | – | – | menu | 0 |
| 8 | `wifi` | Wi-Fi | network | **sì** | sì | menu | 0 |

Il launcher è **nascosto come il Wi-Fi**: prima la prima riga della lista era "App" con
l'icona verde e apriva la pagina che si stava già guardando. Adesso la lista comincia dal
player (7 voci visibili: music, gallery, news, info, settings, assistant, diag).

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
| `loop` (setup/loop) | 8192 | 1 | 1 | sempre |
| `player` (I2S) | 4096 | 1 | 6 | sempre (audio) |
| `listener` (microfono) | 6144 | 0 | 7 | sempre |
| `music` (decoder MP3) | 22528 | 1 | 1 | al primo play, liberato alla chiusura |
| `news` (feed RSS/Atom) | 12288 | 1 | 1 | solo durante un aggiornamento (task one-shot) |
| `voice` (TTS + LLM) | 20480 | 1 | 1 | su richiesta, liberato dopo 60 s |
| `chat` | 24576 | 1 | 1 | su richiesta |
| `gemini` (Live) | 24576 | 0 | 3 | su richiesta |
| `ble_scan` / `ble_insp` | 6144 / 8192 | 0 | 2 | BLE attivo (default OFF) |

**Il decoder è una risorsa del player**: `mp3dec_t` (6,7 KB) è statico, i buffer (16 KB)
sono in PSRAM, `MUSIC_STACK` 22 KB. A riposo l'heap interno è **88 KB liberi, 45 KB nel
blocco più grande** (con il decoder residente erano 65/31).

## 1.6 La RAM

| Dove | Cosa | Quanto |
|---|---|---|
| PSRAM | framebuffer (Canvas) | 322 KB |
| PSRAM | buffer del decoder (inBuf/pcm/mono/outBuf) | 16 KB |
| PSRAM | buffer MJPEG (frame + jpeg + JPEGDEC) | ~700 KB |
| PSRAM | anteprime galleria (184×224×2 per foto) | ~80 KB |
| interna | stack dei task | ~90 KB |
| interna | Wi‑Fi/lwIP, TLS, web server | ~40 KB |
| interna | NVS, codecvt, stack vari | il resto |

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

## 1.10 Un solo file di configurazione

Tutti i settaggi stanno in **`/config.json`**, in un solo documento:

```json
{
  "volume": 25, "brightness": 75, "voice": 0, "talkEnd": 2, "mp3Volume": 30,
  "wakeWord": true, "sounds": true, "autonomous": true, "imuEnabled": false,
  "audioEnabled": false, "csvLog": true, "bleEnabled": false,
  "networks": [{"ssid": "MARCO", "pass": "…"}, {"ssid": "NETGEAR-72", "pass": "…"}],
  "wifiLast": "MARCO",
  "feeds": [{"name": "Hacker News", "url": "https://hnrss.org/frontpage"}]
}
```

- `Settings` (`src/ui/Settings.h`) contiene anche le due liste (`SavedNet networks[]`,
  `FeedSrc feeds[]`) e `wifiLast`.
- `Config::toJson/fromJson` è l'unico posto che conosce i nomi delle chiavi.
- La cache NVS è **lo stesso JSON** sotto la chiave `cfg/json` (le vecchie chiavi scalari
  si leggono ancora per migrare un robot già installato).
- `vocat_settings.ini` era l'avanzo del firmware precedente: non è mai stato letto da
  questa versione ed è stato rimosso dalle schede.

Chi legge i settaggi in una `Settings` **deve** passare da `Config::load()` (che include
le liste): costruire una `Settings` dalle sole chiavi NVS e salvarla riscriveva il file
con `networks: []` e `feeds: []` — era il difetto per cui il file sembrava incompleto.
## 1.11 Status bar, risparmio e batteria

**Status bar** (`src/ui/StatusBar.*`): una sola zona, un solo gestore. La barra occupa la
banda dell'header (`TOP..TOP+16`) e dispone gli elementi da destra verso sinistra (fan di
rete, impulsi wifi/chip, foglia del risparmio) e la pila a sinistra. Ogni voce si accende
o si spegne da Settings → **Statusbar** (`statusBattery`, `statusNet`, `statusActivity`,
`statusPower`) più `micAlways` per il microfono sempre visibile in home. La pila usa
`Battery` (AXP2101) e i colori sono volutamente trasparenti (alpha 0.62): informazione,
non allarme. Sulle pagine la barra disegna solo il cluster di destra (a sinistra c'è il
titolo), e nello schermo intero della galleria non disegna nulla (`pushFrame(chrome=false)`).

**Risparmio** (`main.cpp`): dopo `idleDim` minuti senza tocchi o tasti il robot entra in
**low power** — CPU a 80 MHz e luminosità al 45% di quella impostata (mai sotto 14) — senza
spegnere nessun servizio. Il primo input riporta 240 MHz e la luminosità standard. Dopo
`idleOff` minuti lo schermo si spegne (e solo un tasto fisico lo riaccende). Le due soglie
sono in Settings → Sistema (`Risparmio`, `Schermo off`, 0 = mai).

**Batteria** (`src/hw/Battery.cpp`): l'AXP2101 riporta tensione a 0x34/0x35 (14 bit, 1 mV),
corrente a 0x32/0x33 (13 bit, 0.5 mA) e percentuale a 0x18; lo stato di carica è in 0x00
(bits 7:5). La percentuale usa il gauge se è coerente con la curva Li-ion (scarto < 25
punti), altrimenti la curva dalla tensione: il gauge di una pila nuova non ha imparato.
La stima dell'autonomia usa `BATTERY_CAPACITY_MAH` e, se il PMU non riporta corrente,
`BATTERY_AVG_MA` (Config.h).

## 1.12 Camera e stream (URL in configurazione)

`src/media/CameraStream.*` apre un flusso in un task proprio (12 KB): legge l'header, poi
due strade — `multipart/x-mixed-replace` (MJPEG: cerca SOI/EOI frame per frame) oppure un
JPEG singolo (`current.jpg`) ri-scaricato ogni ~350 ms. Il JPEG viene decodificato in un
buffer PSRAM 368×448 (RGB565) e la pagina `Camera` (`src/ui/StreamScreen.*`) lo blitta a
schermo intero: nessun chrome, e un tocco o un tasto fermano lo stream.
Gli URL stanno in `streams: [{name, url, user, pass}]` dentro `/config.json`; la pagina web
**Stream** li gestisce (aggiungi/modifica/elimina) e `POST /api/stream/play?i=N` li avvia
sul vetro. `WiFiClient`/`WiFiClientSecure` sono oggetti statici: costruirli sullo stack del
task lo faceva traboccare (canary e riavvio del robot).

## 1.13 Eco, sleep radio e stack del loop

- `eco`: il frame passa da 30 a 15 fps (`nextFrame += 2*FRAME_MS`). Il costo vero è il
  push e la retroilluminazione; metà push è metà traffico SPI e metà CPU per l'animazione.
- `wifiSleep`: `WiFi.setSleep(true)` dopo `WiFi.mode(WIFI_STA)`. Il web risponde lo stesso,
  con qualche decina di ms in più sul primo pacchetto.
- **Stack del loop**: `getArduinoLoopTaskStackSize()` è `weak` nel core; il firmware lo
  ridefinisce a 16 KB. Con gli 8 KB di default la catena status bar + disegno pagina faceva
  scattare il canary ~1 s dopo il boot (`Stack canary watchpoint triggered (loopTask)`).

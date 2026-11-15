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
| 0 | `launcher` | App | android | – | – | menu | 0 |
| 1 | `music` | MP3 player | music | – | – | trasporto | 40 |
| 2 | `gallery` | Foto | photo | – | – | slide ▶/■ | 33 |
| 3 | `info` | Informazioni | info | – | sì | menu | 0 |
| 4 | `settings` | Impostazioni | settings | – | sì | menu | 0 |
| 5 | `assistant` | Assistente AI | assistant | – | – | menu | 0 |
| 6 | `diag` | Verifica globale | check | – | – | menu | 0 |
| 7 | `wifi` | Wi-Fi | network | **sì** | sì | menu | 0 |

La barra in basso ha tre modalità (`drawTouchButtons(c, hot, visible, mode, on)`): **menu**
(frecce + ✓), **trasporto** del player (|◀ ⏯ ▶|) e **galleria** (frecce + ▶/■ dello
slideshow). Nel fullscreen della galleria la barra sparisce del tutto (`bar=false`), e con
essa anche badge e attività (`pushFrame(canvas, chrome=false)`): resta solo la foto.

Il launcher disegna solo le righe `!hidden`; il contatore in alto a destra dice `n/tot`
(1/7 con la lista completa).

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
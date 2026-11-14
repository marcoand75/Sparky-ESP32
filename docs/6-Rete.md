# 6. Rete

## 6.1 Il servizio `Net` (`src/net/Net.{h,cpp}`)

La rete è un servizio, non un dettaglio dell'assistente: un solo proprietario, una macchina a
stati, un indicatore.

```
IDLE ──(credenziali)──▶ SCANNING ──▶ CONNECTING ──▶ CONNECTED
  ▲                                   │  │             │
  │                                   │  └─(tentativi)──┤
  └────────────(forget)───────────────┴──── FAILED ◀─────┘
```

| Stato | Cosa | Badge |
|---|---|---|
| `IDLE` | nessuna credenziale | `UiTheme::INK_DIM` (grigio) |
| `SCANNING` | cerca la rete | blu `0x4C9AFF` |
| `CONNECTING` | join in corso | ambra `0xF5A524` |
| `CONNECTED` | link attivo | verde `0x35E07A` |
| `FAILED` | tentativi esauriti | rosso `0xE5484D` |

API: `Net::begin()`, `Net::poll(nowMs)` (mai bloccante), `Net::setCredentials(ssid,pass)`,
`Net::retry()`, `Net::forget()`, `Net::scan()`/`scanResult()`/`scanDone()`/`scanBusy()`,
`Net::saveNetwork()/savedCount()/savedAt()/forgetSaved()`, `Net::state()/connected()/ip()/ssid()/rssi()`.

## 6.2 Il retry (percorso voluto)

- Tentativi: **6** (`MAX_ATTEMPTS`), backoff esponenziale
  `BACKOFF_MS[] = {2000, 4000, 8000, 16000, 32000, 60000}`.
- `SETTLE_MS = 1500`: dopo il link si aspetta che lo stack si assesti (NTP compreso).
- Finiti i tentativi: `stopRadio()` e stato `FAILED` **terminale** (nessun retry infinito).
- Dopo un `FAILED` l'utente chiede: `/api/net/retry` o il tasto "riprova" nella pagina Wi‑Fi.

## 6.3 Il badge (`src/ui/NetBadge`)

Disegnato dal guscio **dopo** la pagina (`pushFrame`), in alto a destra: `draw(c, W-MARGIN, TOP+4.6)`.
L'header riserva `UiTheme::BADGE_W` (13 FU) a destra, così il contatore e la X di chiusura non
finiscono sotto il badge.

## 6.4 Il web server

- Porta **80**, sempre attivo, un client per volta.
- Le route in `5-API-HTTP.md`.
- La pagina è in `PROGMEM` (HTML/CSS/JS dentro `WebService.cpp`), Chart.js incluso.
- `WEB_POLL_MS = 10`: il poll non deve girare a ogni frame (il loop può girare più veloce del
  frame e affamerebbe vetro e audio).

## 6.5 Il framebuffer via rete

`GET /api/screen.bmp` → BMP 368×448 24 bit (494.646 B): è il modo più semplice per
"vedere" il vetro da remoto (e per analizzarlo con `temp/shot.py`).

## 6.6 Lo stream video

Due direzioni:

- **PULL**: il device si connette a un URL MJPEG (`POST /api/stream/open?url=http://host:port/`),
  legge i frame, li decodifica in PSRAM e li pusha a bande.
- **PUSH**: la sorgente posta su `:8080/mjpe` (multipart) e/o su `:8080/pcm` (PCM16 16 kHz).

Il decode è ~30–40 ms a 368×448: 10 fps è il tetto. Il push usa `lcd.pushStream()` (niente
canvas, niente tile diff).

## 6.7 Il BLE

`NimBLE-Arduino` 2.5.2, GATT `0000FFE0`/`FFE1`. **OFF di default**, guard sul blocco contiguo
(≥60 KB): con il Wi‑Fi attivo il BLE costa ~63 KB e lascia il TLS senza blocco. `Ble::end()`
non è sicuro su questo core (double-free in `nimble_port_deinit`): si usa `deinit(false)`.

## 6.8 Le porte

| Porta | Servizio |
|---|---|
| 80 | web UI + API |
| 8080 | stream MJPEG push (`/mjpe`) |
| 8081 | stream audio PCM (`/pcm`) |

## 6.9 La connettività (scheda web)

La scheda "Connettività" espone: stato e SSID, deploy, reti salvate (`/api/wifi/saved`),
scansione e connessione (`/api/wifi/scan`, `/api/wifi/connect`), BLE (toggle, scan, inspect) e
lo stream (open/close). È la stessa API che usano le pagine, non un percorso separato.
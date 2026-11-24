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

API: `Net::begin()` (con la `Settings` del firmware), `Net::poll(nowMs)` (mai bloccante),
`Net::setCredentials(ssid,pass)`, `Net::retry()`, `Net::reloadFromSettings()`, `Net::forget()`,
`Net::scan()`/`scanResult()`/`scanDone()`/`scanBusy()`,
`Net::saveNetwork()/savedCount()/savedAt()/forgetSaved()/connectSaved()`, `Net::state()/connected()/ip()/ssid()/rssi()`.

**La lista delle reti è nella configurazione dedicata**: `networks[]` e `wifiLast` dentro
`/wifi.json` sulla SD (vedi `1-Architettura.md` §1.10). NVS e vecchi file JSON restano
soltanto come sorgente di migrazione: dopo la prima conversione non sono più usati.

## 6.2 Il retry e il ciclo fra le reti

- **Prima l'ultima usata** (`wifiLast`), poi le altre nell'ordine del file.
- Ogni rete ha **2 tentativi** (join con timeout 8 s): poi si passa alla successiva e, alla
  fine della lista, si riparte dalla prima — il ciclo continua finché una risponde.
  Log: `net: next network 'MARCO' (2/3)`.
- Backoff progressivo per la rete corrente: 1,5 / 3 / 6 / 12 / 30 / 60 / 120 / **300 s**;
  dopo il passaggio a un'altra rete il ritardo torna a 1,5 s.
- `GIVE_UP_AFTER = 8`: oltre questo numero lo stato diventa **`FAILED`** (badge rosso, la UI
  dice "in attesa"), ma la radio resta accesa e il ciclo continua: **`FAILED` non è
  terminale**, un nuovo tentativo è schedulato e il loop fra le reti prosegue.
- Alla connessione il SSID diventa `wifiLast` e viene salvato: il prossimo avvio parte da lì.
- **Radio spenta per risparmio** (Settings → Rete → `WiFi off`, o il selettore nella scheda
  Connettività): i minuti partono dallo **spegnimento dello schermo**, non dal boot. Allo
  scadere `Net::radioOff()` fa `disconnect + WIFI_OFF` (i buffer tornano all'heap) e sospende
  la macchina a stati; al risveglio dello schermo `Net::radioOn()` riparte da SCANNING; se il link non è su, il
  risveglio lancia **subito** un `Net::retry()` qualunque sia lo stato (anche un backoff
  pendente): il badge non resta a lampeggiare per 300 s. Con lo schermo acceso e il link in
  FAILED, un retry ogni 60 s. Se è già connesso non fa nulla. Non taglia una conversazione in corso né la musica in
  riproduzione. Mentre la radio è spenta il device non è raggiungibile via rete:
  solo il vetro (tasto, movimento, tocco 500 ms) o la console seriale possono riaccenderlo.
- Dalla pagina Connettività ogni rete salvata ha **Connetti** (o **Riconnetti** se è quella in uso):
  `POST /api/wifi/use?ssid=NAME` → `Net::connectSaved()`, che riparte da SCANNING con le
  credenziali già sul device. Se la rete porta a un altro indirizzo la pagina lo dice:
  il link cade, non è un errore della richiesta.
- `SETTLE_MS = 1500`: il link è "su" solo dopo che lo stack si è assestato (DHCP).
- Se il link cade, il ciclo riparte da zero.

Verifica (log seriale, rete inesistente messa come `wifiLast`): `NOPE-NET` ×2 → `MARCO` →
`NETGEAR-72` → `NOPE-NET` → `MARCO` → *link up*, e `wifiLast` diventa `MARCO`.

## 6.3 Il badge (`src/ui/NetBadge`)

Disegnato dal guscio **dopo** la pagina (`pushFrame`), in alto a destra: `draw(c, W-MARGIN, TOP+4.6)`.
L'header riserva `UiTheme::BADGE_W` (13 FU) a destra, così il contatore e la X di chiusura non
finiscono sotto il badge.

## 6.4 Il web server

- Porta **80**, attiva nella modalità web normale, un client per volta. In modalità BLE
  esclusiva avviata al boot il web viene invece saltato.
- Le route in `5-API-HTTP.md`.
- La pagina è fatta di file (`src/web/assets/`) cotti in `PROGMEM` da `extra_script.py`
  (`src/web/WebAssets.h`) e serviti uno per richiesta sotto `/app/`, più la seconda pagina
  `/control` (telecomando) e Chart.js.
- `WEB_POLL_MS = 10`: il poll non deve girare a ogni frame (il loop può girare più veloce del
  frame e affamerebbe vetro e audio).
- **L'indirizzo è DHCP** e può cambiare fra un riavvio e l'altro (visto: `.59` → `.73`). Non
  dare per scontato l'IP scritto negli esempi: si legge da `/api/info`, dalla pagina
  Informazioni o dal comando seriale `net`. Per un indirizzo fisso serve una prenotazione
  DHCP sul router.

## 6.5 Il framebuffer via rete

`GET /api/screen.bmp` → BMP 368×448 24 bit (494.646 B): è il modo più semplice per
"vedere" il vetro da remoto (e per analizzarlo con `tools/shot.py`).

Per il telecomando c'è la versione leggera: `GET /api/screen.vlq?step=4` → BMP campionato
92×112 (~31 KB, 230–600 ms). Il frame viene composto in PSRAM e inviato in un solo
`sendContent`; la pagina `/control` ne chiede uno alla volta a ~1,5 fps.

## 6.6 Lo stream video

Due direzioni:

- **PULL**: il device si connette a un URL MJPEG (`POST /api/stream/open?url=http://host:port/`),
  legge i frame, li decodifica in PSRAM e li pusha a bande.
- **PUSH**: la sorgente posta su `:8080/mjpe` (multipart) e/o su `:8080/pcm` (PCM16 16 kHz).

Il decode è ~30–40 ms a 368×448: 10 fps è il tetto. Il push usa `lcd.pushStream()` (niente
canvas, niente tile diff).

## 6.7 Il BLE

`NimBLE-Arduino` 2.5.2, GATT `0000FFE0`/`FFE1`. **OFF di default**.

Il toggle web `/api/ble/toggle` tenta l'avvio a runtime: il web resta raggiungibile e il
device non si riavvia. La radio richiede almeno **90 KB** di heap interno libero e un
blocco contiguo di **32 KB**; se il guard fallisce, il flag viene annullato e la richiesta
riporta l'errore. Al boot, `bleEnabled=true` avvia invece la modalità BLE esclusiva: radio
prima del Wi-Fi e web disattivato. Il comando seriale `ble on` salva il flag e riavvia in
questa modalità; `ble off` libera la radio e riattiva il web.

### 6.7.1 Il percorso del vetro (BLE Scanner)

La pagina "BLE Scanner" è l'unico punto in cui il **vetro** può accendere la radio, e lo fa
con una regola diversa dal web: se `Ble::begin()` non entra (mancano gli 90 KB/32 KB accanto
al web), il task salva `bleEnabled=true` e chiede il riavvio (`AppRegistry::requestRestart`),
così al boot successivo la radio parte prima del Wi-Fi. Il web non chiede **mai** un
riavvio: il flag viene annullato e la pagina mostra `memoria KO`.

| Situazione | Esito |
|---|---|
| web attivo, tap su "Bluetooth" | `ctl: not enough internal heap` → flag true → `rebooting...` → modalità BLE |
| modalità BLE, tap su "Bluetooth" | `Ble::end()` (~81 KB liberi) → flag false → il web riparte al frame dopo, senza riavvio |
| web attivo, `cmd=on` | rifiutato: `memoria insufficiente: BLE non avviato` (dettaglio in `detail`) |

In modalità BLE il web non c'è: la console seriale è l'unica porta
(`ble`, `ble scan`, `ble on/off` e `app ble`). Al boot in modalità BLE la pagina si apre
però **da sola** (`ble: mode on, the scanner page is on the glass`): il vetro mostra la
radio e la riga "Bluetooth" per riportare il web, altrimenti la faccia sembra un device con
il web rotto e il flag fa ripartire ogni riavvio in BLE (nessuna via d'uscita). `ble off`
libera ~81 KB e il loop avvia il web al frame successivo, senza riavviare il device.

Il web viene saltato solo se la radio è **davvero** accesa (`bleEnabled && Ble::started()`):
se `Ble::begin()` fallisce al boot, il web parte e il flag viene azzerato, così il
riavvio successivo non torna in una modalità senza radio e senza web.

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

## 6.10 Ora e NTP

Il clock è una conseguenza della rete, non un servizio separato:

1. appena `Net::connected()` è vero, `main` imposta `TZ=CET-1CEST,M3.5.0,M10.5.0/3` e chiama
   `configTime(0, 0, "pool.ntp.org", "time.cloudflare.com", "it.pool.ntp.org")`;
2. SNTP scrive l'ora **UTC** nel clock di sistema; `localtime_r()` la rende locale col TZ;
3. quando l'anno è ≥ 2024 l'ora viene copiata **una volta** nell'RTC PCF85063A
   (`gRtcWritten`), che la conserva fra i riavvii;
4. se dopo 30 s il clock è ancora 1970 si richiama `configTime()` (DNS lento, server
   irraggiungibile) finché l'RTC non è scritto.

L'orologio della pagina Informazioni legge `SensorState::clock`, riempito da `Rtc::read()`
a ogni frame: `rtcValid=false` → `--:--`. Per verificare: `GET /api/info` → `rtcValid:true` e
`time:"HH:MM"` che avanza.
# Sparky-CSI Radar (Geometria Multi-Piano)

Modulo applicativo aggiuntivo per **Sparky-ESP32** dedicato al rilevamento RF di movimento multi-piano, presenza e frequenza respiratoria tramite **Wi-Fi CSI (Channel State Information)**, progettato per sfruttare una rete mesh domestica a 3 nodi **TP-Link Deco** distribuiti su 3 livelli senza hardware esterno aggiuntivo.

## Topologia Nodi (3 livelli sfalsati)

- **Nodo 0 — `SOL` (Solaio, floor `2`, `x = 0.50`)**: posizionato al centro della casa.
- **Nodo 1 — `P1` (Primo Piano, floor `1`, `x = 0.15`)**: posizionato su un lato (Lato A / Sinistra).
- **Nodo 2 — `PT` (Piano Terra, floor `0`, `x = 0.85`)**: posizionato sul lato opposto (Lato B / Destra).

Convenzione `floor`: `0 = Piano Terra`, `1 = Primo Piano`, `2 = Solaio`. Coordinate `x` e `y` normalizzate in `[0.05, 0.95]`.

## Struttura del Modulo

- `sparky-amoled/src/apps/csi_radar/csi_radar_config.h/.cpp` — Configurazione, default dei 3 Deco, persistenza NVS (`Preferences`, namespace `csi_radar`).
- `sparky-amoled/src/apps/csi_radar/csi_capture.h/.cpp` — Callback Wi-Fi CSI (`CONFIG_ESP_WIFI_CSI_ENABLED=1`), `WIFI_PS_NONE`, filtro promiscuo `DATA | MGMT`, filtro MAC sui 3 BSSID Deco, soglia RSSI `-88 dBm`, RingBuffer lock-free in SRAM interna (~9 KB), generatore ICMP Ping su Core 0 (50 Hz gateway + ping ausiliari opzionali a rotazione 20–30 Hz), scanner BSSID 2,4 GHz.
- `sparky-amoled/src/apps/csi_radar/csi_dsp.h/.cpp` — Task FreeRTOS `task_csi_dsp` su Core 1, arena allocata in OPI PSRAM:
  - Estrazione 52 sottoportanti utili (scarta guardie `0–5`, `59–63` e DC `32`).
  - Normalizzazione AGC indipendente per nodo ($A_k / \bar{A}$).
  - Moving Variance Segmentation (MVS) con finestra adattiva (fino a 50 campioni) sulle top-15 sottoportanti SNR.
  - Calibrazione baseline 30 s indipendente per ciascun livello (`baseline_var[0..2]`).
  - Stati zona: `NO_SIGNAL`, `QUIET`, `PRESENCE`, `MOTION`.
  - Respiro sul nodo con RSSI migliore (o manuale): buffer 20 Hz (512 campioni), filtro passa-banda Butterworth ordine 4 (`0,1–0,5 Hz`, `6–30 BPM`), top-3 sottoportanti, FFT 512 punti con confidenza `0–100%`.
  - Ring buffer storico in PSRAM per export CSV.
- `sparky-amoled/src/apps/csi_radar/csi_ui_amoled.h/.cpp` — UI touch su AMOLED `368×448` (sfondo `#000000`, refresh ~18 FPS):
  - **Schermata 1**: Sezione verticale casa 3 livelli (`SOL / P1 / PT`), indicatori Sparky & fasci RF colorati, tap prolungato per spostare Sparky, footer con BPM + pulsante `[ CALIBRA 30s ]`.
  - **Schermata 2**: Oscilloscopio live Motion Score dei 3 piani + onda respiro filtrata (`0,1–0,5 Hz`). Tap cambia nodo in focus.
  - **Schermata 3**: URL dashboard web (`http://<ip>/radar`), selettore piano Sparky, sensibilità (`BASSA / MEDIA / ALTA`), toggle ping secondari, `[ Torna a Sparky ]`.
- `sparky-amoled/src/apps/csi_radar/csi_webserver.h/.cpp` — Endpoint REST su porta `80` + WebSocket server su porta `81` (`/ws/radar`, streaming throttled a `10 Hz`, max 3 client).
- `sparky-amoled/src/apps/csi_radar/csi_radar_app.h/.cpp` — Lifecycle integrato in `AppRegistry` (`APP_CSI_RADAR`, `/api/app/radar`).
- `sparky-amoled/src/web/assets/radar/index.html` — Dashboard Web SPA standalone responsiva dark-mode (nessuna dipendenza esterna), servita gzippata su `/radar` e salvata anche in `sparky-amoled/data/radar/index.html.gz`.
- `sparky-amoled/src/web/assets/tabs/radar.js` — Tab **CSI Radar** integrato nella webpage principale di Sparky.

## Endpoint API

| Metodo | Endpoint | Descrizione |
| --- | --- | --- |
| `GET` | `/radar` | Dashboard Web SPA standalone (gzip) |
| `GET` | `/api/radar/config` | Configurazione JSON (3 Deco, `sparky_pos`, soglie, sensibilità, ping aux) |
| `POST` | `/api/radar/config` | Aggiorna configurazione e salva in NVS |
| `POST` | `/api/radar/calibrate` | Avvia calibrazione baseline (`{"duration_sec": 30}`) |
| `GET` | `/api/radar/scan` | Scansione Wi-Fi 2,4 GHz per assegnare i BSSID Deco |
| `GET` | `/api/radar/state` | Snapshot JSON completo (incluso storico movimento 60 s) |
| `POST` | `/api/radar/control` | Controllo (`start`, `stop`, `pause`, `resume`, `toggle_pause`) |
| `GET` | `/api/radar/export` | Download CSV con timestamp, livello, BSSID, RSSI, PPS, motion, status e 52 sottoportanti |
| `GET/POST` | `/api/app/radar` | Integrazione standard app registry Sparky |
| `WS` | `ws://<ip>:81/ws/radar` | Stream JSON live a `10 Hz` |

## Attivazione e Uso

1. Flag build in `sparky-amoled/platformio.ini`: `-DCSI_RADAR_ENABLE=1` (attivo di default).
2. Su **Sparky (AMOLED)**: apri il Launcher (`hold` pulsante laterale) → **CSI Radar** (oppure **Strumenti di rete → CSI Radar**).
3. Da **Web**: apri `http://<ip-sparky>/` → tab **CSI Radar**, oppure direttamente `http://<ip-sparky>/radar`.
4. Esegui **Scansiona BSSID 2,4 GHz** per assegnare i 3 MAC Deco a `SOL`, `P1` e `PT`, salva in NVS e avvia **Calibra 30s** con stanze libere.

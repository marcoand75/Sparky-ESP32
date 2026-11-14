# 8. Limiti, decisioni e lavoro aperto

Questa pagina serve a non ripetere le cose già provate e a sapere cosa aspettarsi. Ogni voce
dice **cosa**, **perché** e **come lo si è verificato**.

## 8.1 Limiti strutturali (non bug)

### BLE + Wi‑Fi non convivono
Il BLE costa ~63 KB di heap interno (137.276 → 73.800 B); con Wi‑Fi + web + stream restano
~30 KB e il link non si connette (`wrong password` con password corretta), o il boot abortisce
in `lock_acquire_generic`. Il guard è sul **blocco contiguo** (≥60 KB), non sul totale libero.
Default OFF. `Ble::end()` non è sicuro su questo core (double-free in `nimble_port_deinit`).

### Il TLS dell'assistente e il decoder MP3
Il TLS vuole ~30 KB contigui; il decoder (22 KB di stack) residente li porta via. Per questo il
decoder si **rilascia** quando parte l'assistente (e al play successivo si ricrea): se un brano
è in riproduzione, la conversazione lo interrompe.

### La SD non ha un mutex unico (P9)
`musicTask`, il loop (galleria, web) e il writer della config leggono/scrivono la stessa SD.
La config ha il suo mutex; il resto no. È la causa potenziale di corruzioni su letture
concorrenti: introdurre `SdMutex` prima di altre modifiche al player.

### Lo stream accetta solo MJPEG multipart
Un URL che restituisce un **singolo JPEG** (una webcam snapshot) non produce frame: il parser
aspetta il boundary. Per quelle sorgenti serve una modalità a polling (riconnessione periodica),
non implementata.

### L'emulatore non compila (P6)
`emulator/Makefile` non include `main.cpp` né metà `src/` (UiKit, Launcher, MusicScreen,
GalleryScreen, Assistant, Diagnostics, NetActivity, Metrics, Perf, ThumbCache) e
`emulator/main.cpp` dichiara `extern void setup()/loop()`: l'emulatore non è linkabile. La UI
non è validabile fuori dal device.

### `SD_MMC::rename()` non funziona
Il VFS FAT di questo core non lo implementa: torna sempre `false`. La config si scrive su
`.tmp` e si **copia** sulla destinazione. È il motivo per cui la "scrittura atomica" del piano
non è ottenibile.

## 8.2 Decisioni prese (e perché)

| Decisione | Perché |
|---|---|
| La faccia è il guscio, non un'app | possiede framebuffer, loop, input, launcher, HUD, servizio vocale |
| Una sola app per volta | una risorsa per volta: l'heap interno è il vincolo |
| `onOpen`/`onClose` espliciti + tabella di factory | il ciclo di vita è dichiarato, non dedotto |
| Config JSON su SD, NVS solo cache | l'utente può modificare `/config.json` con l'editor |
| `Net` servizio con 4 stati + badge | la rete non appartiene all'assistente |
| Il web è l'unico componente sempre attivo | l'utente deve poterlo raggiungere sempre |
| Decoder creato al play e rilasciato alla chiusura | 22 KB di stack non si tengono per un player chiuso |
| Il tile-diff è "toccato in questo frame o nel precedente" | il diff XOR lasciava scie: la correttezza prima dei fps |
| QSPI a 80 MHz | push 27 → 21 ms, pannello pulito (verificato a video) |
| `Serial.setTxTimeoutMs(0)` | senza monitor la USB CDC bloccava il loop per 1,4–4 s |

## 8.3 Tentativi da non ripetere

| Cosa | Esito |
|---|---|
| `MUSIC_STACK` 20480 | `Stack canary watchpoint triggered (music)`: 20 KB non bastano |
| `MUSIC_STACK` 34816 dopo il web | `task create failed (largest 31732)`: non entra |
| `mp3dec_t` sullo stack | 6,7 KB che alzano il stack a 34 KB: spostarlo statico |
| Guardia BLE sul totale libero | con 70 KB liberi e 31 KB contigui il BLE parte e il decoder no |
| Diff XOR `now_ ^ prev_` con `endFrame` | scie: il canvas dimenticava il contenuto da cancellare |
| `endFrame` che azzera `now_` | la pagina chiusa restava sul vetro come sfondo |
| `draw()` con `clear()` prima del check dirty | pagina vuota a ogni frame |
| Gestures in px | i test colpivano fuori schermo (le gesture sono in FU) |
| `dimRowsPx` senza marcatura | (non usato, ma il pattern è pericoloso con il diff parziale) |

## 8.4 Lavoro aperto

| # | Cosa | Stato |
|---|---|---|
| P8 | heap/TLS: ridurre i 40 KB di Wi‑Fi/lwIP per far convivere TLS e decoder | aperto |
| P9 | `SdMutex` unico su `SD_MMC` | aperto |
| P6 | emulatore linkabile | aperto |
| P10 | BLE con guard heap e default OFF | guard presente, convivenza no |
| – | stream da webcam snapshot (polling) | aperto |
| – | assistente: il giro completo ~25 s | da misurare di nuovo |
| – | OTA (oggi solo USB) | aperto |

## 8.5 Le misure di riferimento (2026-11-14)

- Build: **RAM 45,3% (148.528 B)**, **Flash 37,0% (2.328.170 B)**.
- Boot: **5/5** puliti (e 3/3, 8/8 nei giri precedenti).
- Heap a riposo: **88 KB liberi, 45 KB nel blocco più grande** (PSRAM 5,2 MB).
- Frame: faccia 20 fps, launcher 30, galleria 30, player 24.
- API: **35 ok / 0 errori** (`api_sweep.py`).
- Foto: 64; brani: 62 (la cartella `/voki/music` ha 90 file: 62 mp3 + copertine).

## 8.6 Dove guardare i dettagli

- Le decisioni e le correzioni precedenti: `docs/handoffs/2026-11-14-analisi-architetturale.md`
  (il piano completo, con i passi 0–11 e i vincoli scoperti).
- Le note di sessione (Kilo memory): `ptt_unified_rest_chain`,
  `gemini_live_model_free_tier`, `gemini_live_ws_tls_not_viable`,
  `boot_pmu_i2c_dependency`, `mp3_decoder_task_priority`, `mp3_cover_decode_in_screen_task`,
  `i2c_100khz_no_benefit`, `no_return_inside_portenter_critical`.
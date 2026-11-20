# 2. Hardware

Scheda: **Waveshare ESP32-S3-Touch-AMOLED-1.8 V2** (ESP32-S3-WROOM-1 N16R8, flash 16 MB,
PSRAM 8 MB octal). La mappa dei pin è in `vocat-eyes-amoled/Config.h` (non in `src/`).

## 2.1 Il pannello — CO5300 AMOLED 1.8"

| Cosa | Valore |
|---|---|
| Risoluzione | 368 × 448 px, 1,8" |
| Interfaccia | QSPI a 4 linee |
| Frequenza | **80 MHz** (`LCD_QSPI_HZ`, da 40: push 27 → 21 ms) |
| Colore | RGB565 |
| Offset X | **16 px** (`LCD_X_GAP`): il pannello mostra le colonne GRAM 16..383, scrivere da 0 taglia 16 px a destra |
| RST | nessun pin dedicato (PMU o non serve) |

Pin: `CS 12`, `SCLK 11`, `SDIO0..3 = 4,5,6,7`.

**Nota**: `board_build.arduino.memory_type = qio_opi` e la flash è 16 MB; il pannello usa la
stessa interfaccia QSPI della flash PSRAM, quindi i tempi sono quelli di Waveshare.

## 2.2 Il tocco — CST816S (con fallback CST820) su I2C

| Cosa | Valore |
|---|---|
| Controller atteso | **CST816S** (rilevato a runtime; fallback CST820) |
| I2C | SDA 15, SCL 14, 400 kHz |
| Indirizzo | 0x15 |
| INT | GPIO 21 |
| Tocco | capacitivo, 1 punto (niente multi-touch: il pan è "trascino") |

I due controller usano lo stesso indirizzo ma registri diversi. Il driver legge sei byte da
`0x01`: CST820 usa `X=0x01..0x02`, `Y=0x03..0x04`, `fingers=0x05`; CST816S usa
`fingers=0x02`, `X=0x03..0x04`, `Y=0x05..0x06`. L'identità viene letta da `0xA7`
(CST816S: `0xB5`/`0xB7`) o da `0x00` (CST820: `0xB5`).

Sul CST816S i bit superiori di X-high codificano l'evento: `0=Down`, `1=Up`,
`2=Contact`. L'evento **Up** rilascia il contatto immediatamente, anche se il conteggio
delle dita o INT sono rimasti obsoleti. Restano tre fallback:

- due letture consecutive senza dita, oppure INT alto, rilasciano il contatto;
- 250 ms di letture vuote rilasciano il contatto anche con INT bloccato basso;
- un report identico per 5 s viene considerato controller congelato e rilasciato una sola
  volta; il blocco impedisce che lo stesso report venga reinterpreto come nuovo tocco.

Il driver conserva le ultime coordinate nel frame di rilascio: azzerarle farebbe
classificare il tocco come swipe da `(0,0)`. `TAP_MAX_MS 280`, `HOLD_MS 900`, `MOVE_PX 25`
(sotto 25 px è un tap, sopra è uno stroke). L'I2C è condiviso con IMU, PMU e RTC: **non si
mette una critical section su un I/O lento** (vedi 4-Standard).

## 2.3 L'audio — ES8311 + altoparlante

| Cosa | Valore |
|---|---|
| I2S | MCLK 16, BCLK 9, WS 45, DOUT 8 (→ codec), DIN 10 (← microfono) |
| Codec | ES8311 a 0x18 |
| PA enable | GPIO 46 |
| Frequenza | 16 kHz mono (PCM16) |
| Ingresso microfono | **mono single-ended** dal canale I2S RX dell'ES8311 |

Il microfono passa da `Listener` (task a priorità 7) al `Player`, che spinge su I2S.
`AudioIo` configura TX stereo e RX mono sullo stesso controller I2S; non sono presenti
due microfoni indipendenti né un'interfaccia TDM a quattro canali. `read4()` duplica il
campione mono e lascia gli altri due slot a zero per compatibilità: non è una seconda
capsula. Il decoder MP3 produce PCM16 a 16 kHz; il player ha un anello da 1,5 s per
assorbire la UI.

## 2.4 L'IMU — QMI8658

| Cosa | Valore |
|---|---|
| I2C | condiviso (SDA 15, SCL 14) |
| Indirizzo | 0x6B (anche 0x6A) |

Usato per le reazioni a inclinazione/scuotimento (`TILT_DELTA_DEG 8`, `GYRO_SHAKE_THR 18`).

## 2.5 Alimentazione — AXP2101 + RTC PCF85063A

| Cosa | Valore |
|---|---|
| PMU | AXP2101 a 0x34 (I2C) |
| RTC | PCF85063A a 0x51 (I2C) |
| Lettura PMU | 1 Hz (`PWR_PERIOD_MS 1000`): l'ADC si assesta in ~100 ms |
| Pulsante PWR | non è un GPIO: stato condizionato "SYS_OUT" su **TCA9554 EXIO4** (attivo alto) |
| Spegnimento HW | ~6 s di pressione |

La batteria non è presente su tutte le configurazioni: `batteryValid` è falso senza
alimentazione (`/api/info`).

## 2.6 La SD — SDMMC a 1 bit

| Cosa | Valore |
|---|---|
| CLK | GPIO 2 |
| CMD | GPIO 1 |
| D0 | GPIO 3 |
| Filesystem | LittleFS (6 MB) per il web, FAT per `/sparky` |

**Attenzione**: GPIO1/2 sono le linee SD: **non si usano come tasti capacitivi interni**
(`USE_INTERNAL_TOUCH_PADS 0`).

La SD è condivisa da `musicTask`, dal loop (galleria, web) e dal writer della config: non
c'è un mutex unico (vedi `8-Limiti-e-aperto.md`, P9). La scrittura della config usa un mutex
proprio (AS: `Config::saveToSd`).

La SD FAT ospita anche `/sparky/gbc` per le ROM Game Boy. I save state sono invece su
LittleFS, prima in `/sparky/gbc/<title>.sav` e, per compatibilità, in
`/sparky/saves/<title>.sav` quando la directory GBC non è disponibile.

## 2.7 I tasti

| Tasto | Dove | Come |
|---|---|---|
| BOOT | GPIO0 | attivo basso, pull-up esterno, anche strap di download |
| PWR | TCA9554 EXIO4 | attivo alto (via expander I2C) |
| vetro | tre settori in basso | 61 / 184 / 307 px, y 417 px, area = tutto il terzo |

Sulla faccia: **BOOT/PWR corti** = su/giù (cursor/valore), **lunghi** = home/launcher.
Dentro un'app: i tre settori sono l'asse primario (precedente/conferma/successivo), i
laterali l'asse secondario (meno/più).

`LAUNCHER_LONG_MS 500` (sotto i ~6 s di spegnimento hardware), `PHYS_DEBOUNCE_MS 30`.

## 2.8 I consumi e i limiti noti

- Il **BLE richiede memoria contigua**: l'avvio runtime tramite `/api/ble/toggle` è
  consentito solo con almeno 90 KB liberi e un blocco contiguo di 32 KB; il percorso BLE
  esclusivo avviato al boot è un'altra modalità. La modalità BLE-only e quella web non
  vanno descritte come due servizi sempre simultanei.
- Il **TLS** vuole ~30 KB contigui: con il decoder residente non c'è spazio (il decoder si
  rilascia quando parte l'assistente).
- Il **framebuffer** (322 KB) non sta in interna: PSRAM obbligatoria.
- La **flash** è 16 MB con partizioni custom (`partitions.csv` + `extra_script.py`).
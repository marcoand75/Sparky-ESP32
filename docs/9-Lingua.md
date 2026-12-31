# 9 · Lingua (vetro e pagina web)

Due lingue **indipendenti**: il vetro può stare in italiano mentre la pagina è in
inglese, e viceversa. Sono due impostazioni diverse (`lang` e `webLang` in
`/system.json`), con due meccanismi diversi perché i due mondi sono diversi.

| | Vetro | Pagina web |
|---|---|---|
| Dove | `src/core/I18n.*`, `src/core/lang/it.cpp`, `en.cpp` | `src/web/assets/i18n.js` |
| Costo RAM | **zero** (tabelle in flash, XIP) | **zero** sul device (lavora il browser) |
| Chiavi | enum `Str` (errore di compilazione se manca una voce) | testo italiano come chiave |
| Cambio | Settings → Sistema → **Lingua** (o `POST /api/settings {"lang":1}`) | Impostazioni → **Interfaccia → Lingua della pagina** |
| Persistenza | `/system.json` → `lang` | `/system.json` → `webLang` |

## 9.1 Vetro

`src/core/I18n.h` definisce `Lang` (IT=0, EN=1) e `Str`, l'elenco delle parole. Ogni
lingua ha **un file suo** con tutte le traduzioni, nell'ordine di `Str`:

- `src/core/lang/it.cpp` → `kLanIT[]`
- `src/core/lang/en.cpp` → `kLanEN[]`

`I18n.cpp` è solo il meccanismo: `T(Str)` restituisce il `const char*` della tabella
attiva, `appTitle(AppId)` il nome di un'app tradotto. Niente `String`, niente `std::map`,
niente allocazioni: l'ESP32 esegue le costanti direttamente dalla flash, quindi **N
lingue costano flash e zero heap** (importante: il viso gira ogni frame con ~60 KB di
heap interno).

Regole:

- **Nessun accento** nelle stringhe del vetro: il font è un bitmap ASCII 5x5
  (`Luminosita`, `Attivita`).
- I valori con numeri tengono un formato con segnaposto (`"%d min"`), identico in tutte
  le lingue.
- `static_assert` in ogni file confronta la lunghezza della tabella con `Str::COUNT`:
  dimenticare una traduzione **non compila**. Lo stesso vale per `kTables` (una tabella
  per lingua) e per `kAppStr` (una riga per `AppId`).
- Il colore dei valori nella pagina impostazioni è deciso dal valore, non dal testo:
  cambiando lingua i colori restano corretti.

Aggiungere una parola: una riga in `Str`, una in `it.cpp`, una in `en.cpp`.
Aggiungere una lingua: `src/core/lang/xx.cpp` (tabella + `static_assert`), l'`extern` in
`lang/Tables.h`, un valore in `Lang` e una riga in `kTables`. Il resto è automatico.

Dove è già in uso: pagina **Impostazioni** completa (titolo, sezioni, righe, valori,
footer), **nomi delle app** in launcher, `/api/apps` e `/api/app/<id>`, e il comando
`screen` della console (stato). Le altre pagine hanno ancora testi scritti nel codice:
si migrano una alla volta con la stessa ricetta, senza toccare il meccanismo.

## 9.2 Pagina web

I tab sono template literal scritti in italiano, uno per file. Riscrivere ogni stringa
come `t('chiave')` avrebbe toccato ~15 file e ogni modifica futura avrebbe dovuto
ricordarsi il wrapper. Il compromesso scelto:

- `i18n.js` contiene **un dizionario per lingua** con il **testo italiano come chiave**
  (`{ en: { Impostazioni: 'Settings', ... } }`). Il codice nuovo può usare `t('...')`.
- `applyI18n()` fa una passata sul DOM: sostituisce i nodi di testo e gli attributi che
  portano parole (`title`, `placeholder`, `aria-label`, `alt`).
- Un `MutationObserver` ripete la passata quando un tab ridisegna (refresh, poll, toast),
  una volta per frame.
- Tornando all'italiano si usa la mappa inversa: nessun ricaricamento, nessuna perdita.
- Una voce mancante **non è un errore**: resta il testo italiano (degradazione
  controllata), così una pagina nuova si può scrivere subito e tradurre dopo.

La lingua della pagina è `webLang`, letta da `/api/settings` al caricamento e salvata sul
device dal selettore; è indipendente da `lang` del vetro. Non c'è nessun costo lato
firmware: gli asset sono gli stessi per tutte le lingue.

Limiti noti: le frasi costruite a runtime con variabili (es. `'errore: ' + e.message`)
non vengono tradotte dal dizionario; per quelle si usa `t()` nel punto in cui si
compone la frase. Dalla versione `1.2.0` la traduzione EN copre shell, tutte le schede (`i18n.js`) e la
dashboard standalone `/radar` (`radar/index.html`). Sul vetro la tabella `I18n.h` copre
`Settings`, `Launcher`, nomi app, `InfoScreen`, `Diagnostics`, `BruceApps`, `BleScanner` e
`CSI Radar`.

## 9.3 API

| Campo | Dove | Significato |
|---|---|---|
| `lang` | `GET/POST /api/settings` | lingua del vetro (0 = Italiano, 1 = English) |
| `webLang` | `GET/POST /api/settings` | lingua della pagina, indipendente |

`POST /api/settings {"lang":1}` cambia il vetro (la pagina impostazioni si ridisegna al
frame dopo); `{"webLang":1}` cambia solo la pagina.

## 9.4 Verifica eseguita (2026-11-22)

- Vetro: pagina Impostazioni in italiano e in inglese (`IMPOSTAZIONI` → `SETTINGS`,
  `Luminosita` → `Brightness`, `Fine dialogo` → `Talk end`, `mai` → `never`), cambio
  dalla riga **Lingua** e da API, persistente al riavvio.
- Web: selettore in Impostazioni → Interfaccia; passaggio a inglese (panelli, rail,
  etichette, pulsante Salva), ritorno all'italiano senza reload, scelta persistente al
  reload; con la pagina in inglese il vetro è rimasto in italiano (`lang=0`,
  `webLang=1`).

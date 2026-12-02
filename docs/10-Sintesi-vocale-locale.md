# 10. La sintesi vocale locale (senza servizi a pagamento)

Il robot parla e ascolta attraverso un **server esterno**: il firmware non contiene un
modello linguistico né un motore di sintesi, chiama un endpoint REST e riproduce il WAV
che arriva. Il provider può essere un servizio cloud con chiave API e abbonamento, ma
non deve esserlo: sulla rete locale il robot può parlare con un **server vocale
self-hosted**, che non costa nulla e funziona anche senza internet.

Il progetto di riferimento è **[AiLocalVoiceServer](https://github.com/marcoand75/AiLocalVoiceServer)**:
server multimodale 100% self-hosted in C#/.NET 10 (nessuna dipendenza Python), con API
OpenAI-compatible e Voicebox-compatible, motore STT e TTS locali (sherpa-onnx, ONNX,
llama.cpp) e una **app Android nativa** che esegue gli stessi motori sul telefono.

- Repository: <https://github.com/marcoand75/AiLocalVoiceServer>
- Release (server Windows, launcher, APK Android): <https://github.com/marcoand75/AiLocalVoiceServer/releases/latest>
- APK Android diretto: <https://github.com/marcoand75/AiLocalVoiceServer/releases/latest/download/AiLocalVoiceServer-android-arm64-v8a.apk>
- Documentazione del progetto: `README.md` (IT), `README.en.md`, `API.md`, `API.en.md`,
  `docs/ARCHITECTURE.md`, `docs/BUILD.md`, `docs/ANDROID.md`, `docs/RELEASE.md`

## 1. Che cosa è, in breve

| | |
|---|---|
| Linguaggio | C# / .NET 10, nessun Python, CPU-first con CUDA opzionale |
| API | OpenAI-compatible (`/v1/*`) e Voicebox-compatible (`/profiles`, `/generate`, `/transcribe`) |
| Porta | `17500` (il valore che il firmware già usa per default) |
| Autenticazione | **nessuna**: chi raggiunge la porta può avviare i motori → rete fidata |
| Privacy | nessun dato esce dalla rete: i modelli girano in locale |
| Costi | nessuno: i modelli si scaricano da Hugging Face e non sono nel repository |

I motori disponibili (dal README del progetto):

| Motore | Opzioni |
|---|---|
| LLM | `llama-server` (llama.cpp, GGUF) · **LFM3-Omni-2B** in modalità unificata |
| STT | **Parakeet** (sherpa-onnx, CPU/CUDA) · **LFM3-Audio** · **LFM3-Omni** |
| TTS | **Supertonic** / **Kokoro** (sherpa-onnx) · **Qwen3-TTS** (ONNX, voci clonate) · **LFM3-Audio** / **LFM3-Omni** (GGUF) |

L'output del TTS è **sempre WAV 24 kHz / 16 bit / mono**, qualunque sia il rate nativo del
motore: è il contratto che il firmware assume (e che comunque legge nell'header del file,
vedi `1-Architettura.md` §1.5, task `voice` e `chat`).

## 2. La superficie che il robot usa

Il firmware ha **un solo URL per profilo** e sceglie l'endpoint in base all'operazione:

| Operazione del robot | Endpoint chiamato | Dove |
|---|---|---|
| Chat testuale (`/api/chat`) | `POST /v1/chat/completions` | `WebService.cpp` (`serverBase` + `/v1/chat/completions`) |
| Sintesi della pagina Voce | `POST /generate` con `{text, profileId, language}` | `WebService.cpp` (task `voiceTask`) |
| Trascrizione (STT) | `POST /transcribe` (multipart) | `WebService.cpp` (`sttBuffer`) |
| Push-to-talk (voce→voce) | `POST /v1/voice/chat` (multipart) | `WebService.cpp` (catena PTT) |
| TTS delle notifiche | `POST /v1/audio/speech` con `{model, input, voice, speed}` | `Notifier.cpp` (`ttsProfile`) |
| Catalogo dei modelli | `GET /v1/models` | web → `POST /api/assistant/models` |
| Elenco delle voci | `GET /profiles` | web → `POST /api/assistant/voicebox` (`{base, what:"profiles"}`) |

Tutte queste rotte esistono in AiLocalVoiceServer, quindi il robot è **compatibile senza
modifiche al firmware**: il `/generate` del server risponde con l'audio in linea
(`audioBase64`) e il firmware lo decodifica a pezzi (l'audio base64 di una risposta di 5 s
sono ~320 KB: non starebbero mai nell'heap interno, da qui lo streaming).

Il profilo del robot non ha bisogno di chiave API: il campo "Chiave API" della pagina
Assistente si lascia vuoto (il server non la verifica comunque).

## 3. Come si rende operativo

### 3.1 Sul telefono (Android) — due nodi sulla stessa rete

L'app Android è **nativa** (Kotlin + Compose) e esegue **LFM3-Omni-2B** sul telefono
attraverso un bridge JNI verso llama.cpp: sul telefono non cambia nulla lato robot,
cambia solo l'indirizzo IP.

1. Scaricare l'APK dalla release
   ([`releases/latest`](https://github.com/marcoand75/AiLocalVoiceServer/releases/latest),
   asset `AiLocalVoiceServer-android-arm64-v8a.apk`) e installarlo a mano.
2. Scaricare i **GGUF** (modello `LFM3-Omni-2B-Q4_0.gguf` + `mmproj-LFM3-Omni-2B-Q4_0.gguf`):
   non sono nel repository, si prendono da Hugging Face (i link sono nel README del
   progetto) e si lasciano in una cartella qualsiasi del telefono.
3. Aprire l'app → **"Sfoglia cartella"** (Storage Access Framework): si sceglie la cartella
   con i `.gguf`; l'app riconosce da sola il modello (il file con "omni", non `mmproj`) e il
   proiettore (il file con "mmproj"), con due menu per correggere la scelta. Alla pressione di
   **"Carica modello"** i file vengono copiati nello storage interno dell'app
   (`filesDir/models/`, perché llama.cpp non apre `content://`) e il motore parte. La scelta
   della cartella viene ricordata.
4. **"Avvio automatico"** è attivo di default: all'apertura l'app carica il modello e avvia
   l'API (c'è anche un unico pulsante **Avvia/Ferma** per motore + API). L'API ascolta su
   `:17500` e la dashboard è anche servita in HTML su `http://<ip-telefono>:17500/`.
5. Verificare dal telefono: `adb shell curl -s http://127.0.0.1:17500/health` → `200`.
6. Il telefono deve essere sulla **stessa rete Wi-Fi del robot**; l'IP del telefono è
   quello da mettere nel profilo del robot (se il DHCP lo cambia, la sintesi smette di
   funzionare: la correzione è aggiornare l'URL del profilo, o un DHCP reservation).

La variante senza fili: il telefono fa da hotspot e il robot si aggancia a quello; in
quel caso il profilo punta a `http://<IP-del-telefono>:17500` sulla rete del tethering.

**Cosa cambia rispetto al server desktop**: l'app espone la stessa superficie HTTP
(`/health`, `/v1/models`, `/v1/chat/completions`, `/v1/audio/speech`, `/v1/voice/chat`,
`/generate`, `/transcribe`, `/profiles`), ma `/profiles` restituisce un elenco **vuoto**
(l'app non ha profili vocali): il firmware cade sul fallback documentato `default` e la
sintesi usa la voce del modello omni (`female`). I limiti dichiarati dal progetto: build
**solo CPU** (la GPU Vulkan non è attiva, `-ngl 99` viene ignorato), **solo arm64**, ~1,5 GB
di RAM per modello + proiettore e circa **8–10 s di CPU per 1 s di audio**.

### 3.2 Sul computer (Windows)

Prerequisiti: **.NET SDK 10.0.4xx**; per il launcher anche Windows 10/11 con WebView2 Runtime.

```powershell
cd AiLocalVoiceServer
dotnet build AiLocalVoiceServer.slnx -c Release
dotnet run --project AiLocalVoiceServer   # il server risponde su http://127.0.0.1:17500

# oppure il launcher (dashboard dalla tray, nessuna console)
dotnet build AiLocalVoiceServer.Launcher/AiLocalVoiceServer.Launcher.csproj -c Release
```

I modelli (GGUF/ONNX) vanno nella cartella `models/` accanto al progetto e **non** sono
nel repository: si scaricano dai link del README. Anche il runtime di llama.cpp non è
versionato (GitHub rifiuta i file oltre 100 MB): o si copiano i binari (`llama-server.exe`,
`llama-tts.exe` e le DLL) nella cartella del progetto, dove il server li trova da solo,
oppure si usa il pacchetto di rilascio `AiLocalVoiceServer-win-x64.zip`, che li contiene.

Per raggiungere il server **dalla rete** (dal robot) il default non basta: il server
ascolta solo su `127.0.0.1`. Va cambiato l'host in `appsettings.json`:

```jsonc
{ "Server": { "Host": "0.0.0.0", "Port": 17500 } }
```

oppure con la variabile d'ambiente `Server__Host=0.0.0.0` (la dashboard **non** modifica
l'host: va fatto a mano o con la variabile).

### 3.3 Sul robot (il profilo)

1. Web del robot → **Conversazione → Assistente → Profili alternativi → Nuovo**.
2. Nome libero; **URL del server**: `http://<IP-del-telefono-o-del-pc>:17500`
   (il campo ha già il segnaposto `http://192.168.100.68:17500`, che è la porta giusta:
   cambia solo l'indirizzo).
3. **Chiave API**: vuota.
4. I tre pulsanti di catalogo riempiono le liste, leggendo il server:
   - **Carica modelli** → `GET /v1/models` → il modello LLM;
   - **Carica voci** → `GET /profiles` → la voce TTS (se la lista è vuota il firmware
     propone `default` e gli indici `0..10`);
   - **Carica STT** → `GET /v1/models` → il modello di riconoscimento.
5. **Salva profilo** → **Verifica** (il robot prova il server e le credenziali) → **Usa**
   (il profilo diventa quello attivo: la pillola "in uso" lo conferma).

### 3.4 Sul robot (la scoperta automatica, mDNS)

Il server può **annunciarsi sulla rete**: quando il broadcast del servizio è attivo, il
robot lo trova da solo e non serve più scrivere l'IP a mano.

1. Il server annuncia il servizio DNS-SD **`_ailocalvoice._tcp`** con un record TXT
   (`name`, `port`, `ip`, `version`, `platform`, `api`). Il nome è corto per una regola
   di DNS-SD: l'etichetta del tipo può essere lunga al massimo 15 byte
   (`ailocalvoice` è 13, `ailocalvoiceserver` sarebbe 18 e ogni publisher lo
   rifiuterebbe). Il TXT sta in **un solo record**, con una stringa `chiave=valore` per
   chiave: è la forma standard (la stessa di NsdManager) e l'ESP-IDF ricava un item per
   ogni stringa; un record per chiave, invece, viene troncato al primo.
2. Nel web del robot: **Conversazione → Assistente → Auto discovery (mDNS)** → accendi
   **Scoperta automatica**.
3. **Cerca ora** mostra subito i server trovati (nome, indirizzo, piattaforma, versione).

La regola è semplice: **i server configurati hanno la precedenza**. Se un profilo salvato è
attivo e risponde, il robot continua a usarlo e la scoperta non cambia nulla. Se non ci
sono profili, se sono disattivati o se non rispondono (il telefono è spento, il PC ha
cambiato IP), **subentra il server scoperto** e parla lo stesso contratto: chat, voce,
trascrizione, push-to-talk e notifiche.

Il pulsante **Usa** accanto a un server scoperto crea un profilo con quell'indirizzo: la
scoperta resta comoda, il profilo resta esplicito.

Come funziona dentro il firmware: `src/net/Mdns.cpp` fa la query mDNS in un task
dedicato (la query blocca fino a 10 s e non deve fermare il vetro) e la ripete in
continuo (una ogni 10 s): la finestra della query è più larga del periodo di
annuncio dei server, così il robot li trova anche quando la sua query non può essere
risposta (per esempio un PC con un altro responder mDNS sulla porta 5353). Il server
che risponde alla query lo fa in unicast (il bit QU della domanda): è la via che
funziona sempre, l'annuncio periodico è la seconda porta d'ingresso. La lista
resta in memoria; il browser della rete parte e finisce con il link, e l'interruttore
decide se la lista viene usata. Le route sono
`GET/POST /api/assistant/discover` e il campo `discovery` di `GET/POST /api/assistant`
(dettagli in **5-API-HTTP.md**, §5.7.1).

## 4. Verifica sul device

```powershell
# dal PC: il server è vivo?
curl http://<IP>:17500/health

# dal PC: il robot raggiunge il server?
Invoke-RestMethod "http://192.168.100.79/api/assistant/verify" -Method Post `
  -ContentType "application/json" -Body '{"url":"http://<IP>:17500"}'

# sintesi sul robot (la notifica deve parlare)
Invoke-RestMethod "http://192.168.100.79/api/voice/tts?text=Buongiorno" -Method Post
(Invoke-RestMethod "http://192.168.100.79/api/voice/status") | Format-List

# chat sul robot
Invoke-RestMethod "http://192.168.100.79/api/chat?text=Sai leggere i tuoi sensori?" -Method Post

# la scoperta: la lista dei server trovati e una ricerca forzata
Invoke-RestMethod "http://192.168.100.79/api/assistant/discover" -Method Post | Format-List
```

I criteri sono: `ok:true` nella verifica, `voice/status` con `ok:true` e nessun errore, e
l'audio sullo speaker. Se il server non risponde, il robot **non si blocca**: la notifica
resta testo e la pagina Voce scrive l'errore (`connection refused` è il sintomo tipico di
un server spento o non raggiungibile dalla rete).

Con la scoperta attiva gli stessi criteri valgono per il server scoperto: in
`/api/assistant/discover` la lista deve essere popolata e il primo server che risponde
diventa quello usato per la chat e per la voce.

## 5. Offline, davvero

- **Nessuna chiave e nessun abbonamento**: il server è locale, i modelli sono locali.
- **Nessun traffico in uscita**: senza internet il robot continua a parlare, purché il
  telefono (o il PC) sia accanto a lui sulla stessa rete.
- **Il robot non ha bisogno di internet**: gli unici servizi che usa sono opzionali
  (news, stream, NTP). La catena voce è tutta HTTP in chiaro sulla LAN.
- **Costo zero**: nessuna chiamata a provider, nessuna quota.

## 6. Limiti noti (lato robot)

| Limite | Dettaglio |
|---|---|
| IP del server non stabile | se il telefono cambia IP il profilo va aggiornato; il robot non fa DNS dinamico sul profilo (la scoperta mDNS, quando è attiva, copre questo caso) |
| mDNS può essere filtrato | alcuni router e reti ospiti bloccano i pacchetti multicast: la scoperta non trova nulla e il profilo manuale resta la via |
| Il robot e il server devono essere sulla stessa rete | la scoperta non attraversa router o VPN |
| Nessuna autenticazione | il server accetta chiunque raggiunga la porta: rete fidata o reverse proxy con autenticazione |
| Prima chiamata lenta | il motore può dover caricare il modello: la risposta arriva dopo, non subito |
| Rate del WAV | il server promette 24 kHz; il firmware legge comunque il rate reale dall'header e ricampiona |
| Audio in base64 | il `/generate` risponde con ~320 KB di base64 per 5 s: il firmware lo decodifica in streaming, ma la richiesta resta pesante |
| Notifiche | se il TTS del server non risponde, la notifica resta testo (nessun blocco, nessun retry infinito) |

## 7. Riferimenti

| Documento | Dove |
|---|---|
| Repository | <https://github.com/marcoand75/AiLocalVoiceServer> |
| README (italiano) | `README.md` nel repository |
| README (inglese) | `README.en.md` nel repository |
| Riferimento API (IT) | `API.md` nel repository |
| Riferimento API (EN) | `API.en.md` nel repository |
| App Android (build, plugin, debug) | `docs/ANDROID.md` nel repository |
| Build di server, launcher e app | `docs/BUILD.md` nel repository |
| Architettura e flussi | `docs/ARCHITECTURE.md` nel repository |
| Release (Windows + APK Android) | <https://github.com/marcoand75/AiLocalVoiceServer/releases/latest> |
| Modelli | Hugging Face (i link sono nel README del repository): non sono ridistribuiti |

Nella documentazione di questo progetto la voce è descritta anche in
`1-Architettura.md` (§1.5, i task `voice`/`chat`; §1.12, il notificatore),
`5-API-HTTP.md` (§5.7, le route) e `7-Testing.md` (la prova della voce).

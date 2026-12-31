// Page language, independent from the glass UI (Settings.webLang).
// Translates text nodes and readable attributes client-side with zero heap cost.

const DICTS = {
  en: {
    // ---- shell & header ----------------------------------------------------------
    Disconnetti: 'Disconnect',
    Connetti: 'Connect',
    Sezioni: 'Sections',
    'Spegni lo schermo': 'Turn screen off',
    'Accendi lo schermo': 'Turn screen on',
    'Ferma MP3': 'Stop MP3',
    'Nessun brano in riproduzione': 'Nothing playing',
    Volume: 'Volume',
    Luminosità: 'Brightness',
    'Volume MP3': 'MP3 volume',
    Schermo: 'Screen',
    'Autonomia stimata con la carica attuale': 'Estimated runtime on current charge',
    Novità: 'Update',
    'Aggiornamento firmware disponibile su GitHub': 'Firmware update available on GitHub',
    'Autore: Marco Andreacchio (marcoand75) · Repository GitHub Sparky-ESP32':
      'Author: Marco Andreacchio (marcoand75) · Sparky-ESP32 GitHub Repository',
    'Sito principale Marco Andreacchio': 'Marco Andreacchio Main Website',

    // ---- tabs & groups -----------------------------------------------------------
    Info: 'Info',
    Informazioni: 'About',
    Impostazioni: 'Settings',
    Assistente: 'Assistant',
    Brain: 'Brain',
    Cervello: 'Brain',
    Foto: 'Photos',
    Player: 'Player',
    MP3: 'MP3',
    News: 'News',
    Notizie: 'News',
    File: 'Files',
    Statistiche: 'Statistics',
    Strumenti: 'Tools',
    Controllo: 'Control',
    Dispositivo: 'Device',
    Rete: 'Network',
    Sistema: 'System',
    Media: 'Media',
    Robot: 'Robot',
    'CSI Radar': 'CSI Radar',
    Connettività: 'Connectivity',
    Audio: 'Audio',
    'Game Boy': 'Game Boy',
    'Video Live': 'Live Video',
    Stream: 'Stream',
    Chat: 'Chat',

    // ---- info tab ----------------------------------------------------------------
    'Uptime, memoria, rete, pila e scheda SD': 'Uptime, memory, network, battery and SD card',
    'Il dispositivo': 'The device',
    Aggiorna: 'Refresh',
    Uptime: 'Uptime',
    'Heap libero': 'Free heap',
    Minimo: 'Minimum',
    PSRAM: 'PSRAM',
    Indirizzo: 'Address',
    Ora: 'Time',
    Pila: 'Battery',
    'SD card': 'SD card',
    IMU: 'IMU',
    Microfono: 'Microphone',
    Firmware: 'Firmware',
    'Eventi registrati': 'Recorded events',
    'Il carattere': 'The character',
    Espressione: 'Expression',
    Attività: 'Activity',
    Motivo: 'Reason',
    'Log seriale': 'Serial log',
    'Premi Start per vedere il log seriale del dispositivo in tempo reale.':
      'Press Start to see the live device serial log.',
    'Il robot ha un umore che cambia con il tempo, la compagnia e gli stimoli: la pagina':
      'The robot has a mood that changes with time, company and stimuli: the',
    'mostra il viso e le espressioni, questa solo lo stato.':
      'page shows the face and expressions, this one only the status.',
    'non montata': 'not mounted',

    // ---- settings tab & quick profiles -------------------------------------------
    'Profili rapidi, voce, risparmio e barra di stato':
      'Quick profiles, voice, power saving and status bar',
    'Profili rapidi:': 'Quick profiles:',
    Scrivania: 'Desk',
    Silenzioso: 'Quiet',
    Notte: 'Night',
    'profilo applicato': 'profile applied',
    'Opzioni avanzate': 'Advanced options',
    Interfaccia: 'Interface',
    'Lingua della pagina': 'Page language',
    Lingua: 'Language',
    'Voce e reazioni': 'Voice and reactions',
    Voce: 'Voice',
    'Fine conversazione dopo': 'End conversation after',
    'Durata max registrazione PTT': 'Max PTT recording length',
    'Push-to-talk: quanto registra al massimo': 'Push-to-talk: maximum recording time',
    'Suoni del viso': 'Face sounds',
    Autonomo: 'Autonomous',
    'Da solo: esplora, guarda, si annoia': 'On its own: explores, looks around, gets bored',
    'Reagisce al movimento (IMU)': 'Reacts to motion (IMU)',
    'Reagisce al suono': 'Reacts to sound',
    'Log CSV su SD (eventi)': 'CSV log on SD (events)',
    Risparmio: 'Power saving',
    Riposo: 'Dim / Sleep',
    'CPU 80 MHz, vetro più scuro': 'CPU 80 MHz, dimmer display',
    'Schermo spento dopo': 'Screen off after',
    'Modalità eco': 'Eco mode',
    '15 fps invece di 30': '15 fps instead of 30',
    'Wi-Fi modem sleep': 'Wi-Fi modem sleep',
    'Meno consumo, più latenza': 'Lower power, higher latency',
    'Spegni Wi-Fi a schermo spento': 'Turn Wi-Fi off when screen is off',
    'per non consumare; la radio torna con lo schermo': 'saves power; radio wakes with screen',
    'Barra di stato': 'Status bar',
    'Cella e percentuale': 'Cell and percentage',
    'Icona Wi-Fi': 'Wi-Fi icon',
    'Impulsi Wi-Fi e chip': 'Wi-Fi and chip pulses',
    'Foglia in low power': 'Leaf in low power',
    'Microfono sempre in home': 'Microphone always on home',
    Salva: 'Save',
    'Ricarica dal device': 'Reload from device',
    salvato: 'saved',
    ricaricato: 'reloaded',
    'salvo...': 'saving...',

    // ---- values & common ---------------------------------------------------------
    mai: 'never',
    si: 'yes',
    'in carica': 'charging',
    'a batteria': 'on battery',
    rimaste: 'left',
    Stato: 'Status',
    Nome: 'Name',
    Pulisci: 'Clear',
    Verifica: 'Verify',
    Avvia: 'Start',
    Ferma: 'Stop',
    Apri: 'Open',
    Chiudi: 'Close',
    Usa: 'Use',
    opzionale: 'optional',
    '▶ Start': '▶ Start',
    '⏸ Stop': '⏸ Stop',
    disconnesso: 'disconnected',
    'errore di rete': 'network error',

    // ---- about & updates ---------------------------------------------------------
    'Progetto, aggiornamenti GitHub, autore, licenze e attribuzioni':
      'Project, GitHub updates, author, licenses and attributions',
    'Desktop robot su': 'Desktop robot on',
    '(Waveshare AMOLED touch 368×448): viso vettoriale reattivo, assistente vocale, push-to-talk, lettore MP3, galleria foto, Game Boy, feed RSS, BLE Scanner, Sparky-CSI Radar e console web locale.':
      '(Waveshare AMOLED touch 368×448): reactive vector face, voice assistant, push-to-talk, MP3 player, photo gallery, Game Boy, RSS feeds, BLE Scanner, Sparky-CSI Radar and local web console.',
    "Tutto gira sul dispositivo: nessun cloud richiesto (l'assistente supporta Gemini o server locali OpenAI-compatibili / AiLocalVoiceServer).":
      'Everything runs on the device: no cloud required (assistant supports Gemini or local OpenAI-compatible / AiLocalVoiceServer backends).',
    'Versione firmware': 'Firmware version',
    'Commit build': 'Build commit',
    'Sito progetto': 'Project website',
    'Aggiornamenti GitHub': 'GitHub Updates',
    'Controlla ora': 'Check now',
    'Stato release': 'Release status',
    'Ultima su GitHub': 'Latest on GitHub',
    "Controlla automaticamente all'avvio": 'Check automatically on startup',
    'Solo dal browser verso GitHub Releases': 'Client-side browser check against GitHub Releases',
    'Non verificato': 'Not checked',
    Aggiornato: 'Up to date',
    'Aggiornamento disponibile': 'Update available',
    'Offline / LAN': 'Offline / LAN',
    'Verifica...': 'Checking...',
    'Nessun accesso a GitHub Releases da questo browser (connettività internet assente o LAN isolata).':
      'Cannot reach GitHub Releases from this browser (no internet access or isolated LAN).',
    'Sviluppatore e collegamenti': 'Developer & links',
    Autore: 'Author',
    'Sito principale': 'Main website',
    Licenza: 'License',
    Segnalazioni: 'Issues',
    'Licenze e attribuzioni': 'Licenses & attributions',
    'Componenti e librerie open-source integrate o supportate dal progetto:':
      'Open-source components and libraries integrated or supported by the project:',
    'Apri THIRD-PARTY-NOTICES.txt ↗': 'Open THIRD-PARTY-NOTICES.txt ↗',

    // ---- connectivity ------------------------------------------------------------
    'Wi-Fi, Bluetooth e lo streaming video/audio': 'Wi-Fi, Bluetooth and video/audio streaming',
    Connetti: 'Connect',
    Riconnetti: 'Reconnect',
    Modifica: 'Edit',
    Elimina: 'Delete',
    Scansiona: 'Scan',
    'Rete salvata': 'Saved network',
    Password: 'Password',
    'Mantieni la password esistente': 'Keep existing password',
    'Salva e connetti': 'Save & connect',
    Nuova: 'New',
    'nessuna rete salvata': 'no saved networks',
    'nessuna rete trovata': 'no networks found',
    'carico...': 'loading...',
    'scansione...': 'scanning...',
    'in uso': 'in use',
    'in uso:': 'in use:',
    'IN USO': 'IN USE',
    'Attiva BLE': 'Enable BLE',
    'nessun dispositivo': 'no devices',
    'Le password restano nel device. Le reti salvate sono persistenti anche senza SD.':
      'Passwords stay on the device. Saved networks persist even without an SD card.',

    // ---- notifications -----------------------------------------------------------
    'Fumetto, voce, domande sì/no e iterazioni proattive':
      'Balloon, voice, yes/no questions and proactive iterations',
    'Messaggi di sistema': 'System messages',
    'Voce delle notifiche': 'Notification voice',
    Errori: 'Errors',
    Batteria: 'Battery',
    'Invia prova': 'Send test',
    'inviata al vetro': 'sent to glass',
    'invio...': 'sending...',
    'Prova il fumetto': 'Test speech balloon',
    Testo: 'Text',
    'Ciao, sono Sparky!': 'Hi, I am Sparky!',
    'Con voce (TTS)': 'With voice (TTS)',
    'Mostra fumetto': 'Show balloon',
    'Chiedi sì/no': 'Ask yes/no',
    'Rispondi alla domanda (come il tocco sul vetro):': 'Answer the prompt (same as tapping on screen):',
    '✓ Sì': '✓ Yes',
    '✗ No': '✗ No',
    'Iterazioni proattive': 'Proactive iterations',
    'Bassa (~15 min)': 'Low (~15 min)',
    'Media (~8 min)': 'Medium (~8 min)',
    'Alta (~4 min)': 'High (~4 min)',
    Formale: 'Formal',
    Semplice: 'Casual',
    'Leggi i messaggi ad alta voce': 'Read messages aloud',
    'Salva iterazioni': 'Save settings',
    'Impostazioni → Notifiche': 'Settings → Notifications',

    // ---- brain -------------------------------------------------------------------
    'Il viso del robot: espressioni, emozioni, atti e rete':
      'The robot face: expressions, emotions, acts and graph',
    'Il viso': 'The face',
    '▶ vivo': '▶ live',
    '▣ vetro': '▣ screen',
    'Atto in scena': 'Active act',
    vivo: 'live',
    vetro: 'screen',
    '= il viso vettoriale (occhi, bocca, decorazioni e accessori degli atti).':
      '= vector face (eyes, mouth, decorations and act props).',
    '= il fotogramma reale del display.': '= real frame shown on display.',
    Atti: 'Acts',
    'Le espressioni': 'Expressions',
    'La rete delle espressioni': 'Expression graph',

    // ---- assistant & chat --------------------------------------------------------
    'Chi risponde: Gemini o un profilo con un solo URL':
      'Who replies: Gemini or a single-URL server profile',
    'Chiave API': 'API Key',
    'lasciare vuoto per non cambiarla': 'leave blank to keep current',
    'Salva chiave': 'Save key',
    Profili: 'Profiles',
    Profilo: 'Profile',
    'Profili alternativi': 'Alternative profiles',
    'URL del server': 'Server URL',
    'Modello LLM': 'LLM Model',
    'Modello STT': 'STT Model',
    'Voce TTS': 'TTS Voice',
    'Salva profilo': 'Save profile',
    'Carica modelli': 'Load models',
    'Carica voci': 'Load voices',
    'Carica STT': 'Load STT',
    'Auto discovery (mDNS)': 'Auto discovery (mDNS)',
    'Cerca ora': 'Search now',
    'Scoperta automatica': 'Auto discovery',
    'nessuna ricerca fatta': 'not searched yet',
    Conversazione: 'Conversation',
    'Profilo attivo': 'Active profile',
    Invia: 'Send',
    'Registra 4 s': 'Record 4s',
    'Test TTS': 'Test TTS',
    Ascolta: 'Listen',
    'Scrivi un messaggio...': 'Type a message...',

    // ---- control & gbc -----------------------------------------------------------
    'Il controllo remoto del robot: anteprima del vetro, tasti e tocchi':
      'Remote robot control: live screen preview, buttons and touch',
    'Controllo remoto': 'Remote control',
    Qualità: 'Quality',
    Fotogramma: 'Frame',
    Refresh: 'Refresh',
    'Tasti fisici': 'Hardware buttons',
    'BOOT lungo': 'BOOT long',
    'PWR lungo': 'PWR long',
    'Tasti touch': 'Touch keys',
    'Il Game Boy del robot: libreria, joypad e anteprima del gioco':
      'Built-in Game Boy emulator: ROM library, joypad and live preview',
    Gioco: 'Game',
    Velocità: 'Speed',
    'Apri sul vetro': 'Open on glass',
    '↻ Ricarica': '↻ Reload',
    Biblioteca: 'Library',
    'Premi Start per leggere la libreria.': 'Press Start to read library.',
    Campioni: 'Samples',
    'Nessuna ROM sulla scheda (.gb / .gbc).': 'No ROMs on SD card (.gb / .gbc).',

    // ---- mp3, live, streams, news, files, tools, stats, radar --------------------
    'La musica della scheda SD, suonata dal robot': 'SD card music played natively on the robot',
    Libreria: 'Library',
    Riproduzione: 'Playback',
    'In riproduzione': 'Now playing',
    'in pausa': 'paused',
    fermo: 'stopped',
    Cartella: 'Folder',
    'Nessun brano': 'No track',
    Carica: 'Upload',
    'nessun brano in questa cartella.': 'no tracks in this folder.',
    'Video live MJPEG e audio PCM dal robot': 'Live MJPEG video and PCM audio streaming',
    'URL video': 'Video URL',
    'MJPEG, il vetro diventa lo stream': 'MJPEG shown full-screen on glass',
    'URL audio': 'Audio URL',
    'PCM 16 kHz mono, vuoto = in attesa': 'PCM 16 kHz mono, blank = standby push',
    'Audio on': 'Audio on',
    'Audio off': 'Audio off',
    Risoluzione: 'Resolution',
    'Le telecamere che il vetro può mostrare': 'Camera streams displayed on screen',
    'Stream salvati': 'Saved streams',
    'Nuovo stream': 'New stream',
    Utente: 'Username',
    'nessuno stream: aggiungine uno qui sotto': 'no streams saved yet: add one below',
    'Le sorgenti dei titoli, una per riga': 'Headline sources, one per line',
    Sorgenti: 'Sources',
    Ricarica: 'Reload',
    Anteprima: 'Preview',
    'Una per riga, formato': 'One per line, format',
    'La scheda SD: sfoglia, carica, sposta, rinomina': 'SD card manager: browse, upload, rename',
    'Scheda SD': 'SD card',
    Su: 'Up',
    Radice: 'Root',
    'Nuova cartella': 'New folder',
    'Carica qui': 'Upload here',
    'Cartella vuota.': 'Empty folder.',
    'Le clip audio del robot: carica, ascolta, cancella': 'Robot audio clips: upload, play, delete',
    'Carica una clip': 'Upload a clip',
    'Volume di ascolto': 'Playback volume',
    'Carica e ascolta': 'Upload & play',
    'Le clip sul device': 'Clips on device',
    'Nessuna clip caricata.': 'No clips uploaded.',
    'Cosa è successo, quanto spesso e con quanta energia': 'What happened, how often and energy usage',
    Eventi: 'Events',
    'Eventi / ora': 'Events / hour',
    'Fascia più attiva': 'Busiest window',
    'Dettaglio top': 'Top detail',
    'Heap libero / min': 'Free heap / min',
    Storage: 'Storage',
    'Volume nel tempo': 'Events over time',
    '1 ora': '1 hour',
    '6 ore': '6 hours',
    '24 ore': '24 hours',
    '3 giorni': '3 days',
    '7 giorni': '7 days',
    '30 giorni': '30 days',
    'Tipi di evento': 'Event types',
    'Dettagli più frequenti': 'Most frequent details',
    'Ripartizione per tipo': 'Breakdown by type',
    'Potenza della sessione': 'Session power',
    'Ultimi eventi': 'Recent events',
    'Scarica CSV': 'Download CSV',
    Tipo: 'Type',
    Quota: 'Share',
    Barra: 'Bar',
    'Rilevamento RF multi-piano (SOL / P1 / PT), presenza e respiro via Wi-Fi CSI':
      'Multi-floor RF sensing (SOL / P1 / PT), presence & breathing via Wi-Fi CSI',
    'Sparky-CSI Radar (Geometria Multi-Piano)': 'Sparky-CSI Radar (Multi-Floor Geometry)',
    'Apri a schermo intero ↗': 'Open fullscreen ↗',

    // ---- API tab -----------------------------------------------------------------
    'Tutti gli endpoint del robot, con esempi e prova':
      'All robot endpoints, with live examples and try-it button',
    'Audio e musica': 'Audio & music',
    'File (SD)': 'Files (SD)',
    Viso: 'Face',
    'Assistente e voce': 'Assistant & voice',
    'App sul vetro': 'On-device apps',
    'Stream e news': 'Streams & news',
    Metodo: 'Method',
    Percorso: 'Path',
    'Cosa fa': 'Description',
    Prova: 'Try',
    'Copia come markdown': 'Copy as Markdown',
    Copiato: 'Copied',
  },
};

let lang = 'it';

const TO_SOURCE = new Map();
for (const dict of Object.values(DICTS)) {
  for (const [src, dst] of Object.entries(dict)) {
    if (dst && dst !== src) TO_SOURCE.set(dst, src);
  }
}

export function getLang() {
  return lang;
}

export function setLang(next) {
  const v = next === 'en' ? 'en' : 'it';
  if (v === lang) return;
  lang = v;
  document.documentElement.lang = lang;
  applyI18n();
}

export function t(source) {
  const dict = DICTS[lang];
  return (dict && dict[source]) || source;
}

const ATTRS = ['title', 'placeholder', 'aria-label', 'alt'];

function mapText(s) {
  if (!s) return null;
  const source = TO_SOURCE.get(s.trim()) || s.trim();
  const dict = DICTS[lang];
  const out = (dict && dict[source]) || (lang === 'it' ? source : null);
  if (!out || out === s.trim()) return null;
  const lead = s.slice(0, s.length - s.trimStart().length);
  const trail = s.slice(s.trimEnd().length);
  return lead + out + trail;
}

let applying = false;

export function applyI18n(root) {
  const node = root || document.body;
  if (!node || applying) return;
  applying = true;
  const walker = document.createTreeWalker(node, NodeFilter.SHOW_TEXT | NodeFilter.SHOW_ELEMENT);
  let n = walker.currentNode;
  while (n) {
    if (n.nodeType === Node.TEXT_NODE) {
      const next = mapText(n.nodeValue);
      if (next !== null) n.nodeValue = next;
    } else if (n.nodeType === Node.ELEMENT_NODE && n.tagName !== 'SCRIPT' && n.tagName !== 'STYLE') {
      for (const a of ATTRS) {
        const v = n.getAttribute(a);
        if (!v) continue;
        const next = mapText(v);
        if (next !== null) n.setAttribute(a, next);
      }
    }
    n = walker.nextNode();
  }
  applying = false;
}

let queued = false;
function schedule() {
  if (queued) return;
  queued = true;
  requestAnimationFrame(() => {
    queued = false;
    applyI18n();
  });
}

export function startI18n() {
  if (lang !== 'it') applyI18n();
  new MutationObserver(() => {
    if (lang !== 'it') schedule();
  }).observe(document.body, { childList: true, subtree: true, characterData: true });
}

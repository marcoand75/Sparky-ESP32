// The language of the page, independent from the glass (Settings.webLang).
//
// WHY THIS SHAPE: the tabs are template literals written in Italian, one file each.
// Rewriting every literal as t('key') would touch ~15 files and every future edit would
// have to remember the wrapper; instead the page has a small dictionary keyed by the
// Italian source text and one pass over the DOM replaces text nodes and the attributes
// that carry words (title, placeholder, aria-label, alt). New code can call t() directly.
//
// It is all client-side: the device sends the same static assets whatever the language,
// and the browser does the work. Nothing is added to the firmware's heap.
//
// A missing entry is not an error: the Italian text stays visible (graceful), so a new
// label can be added to the pages and translated later without breaking anything.
const DICTS = {
  en: {
    // ---- shell -------------------------------------------------------------------
    Disconnetti: 'Disconnect',
    Connetti: 'Connect',
    Sezioni: 'Sections',
    'Spegni lo schermo': 'Turn the screen off',
    'Accendi lo schermo': 'Turn the screen on',
    'Ferma MP3': 'Stop MP3',
    'Nessun brano in riproduzione': 'Nothing playing',
    Luminosità: 'Brightness',
    'Volume MP3': 'MP3 volume',
    'Autonomia stimata con la carica attuale': 'Estimated runtime on the current charge',

    // ---- tabs and groups ---------------------------------------------------------
    Informazioni: 'Information',
    Impostazioni: 'Settings',
    Assistente: 'Assistant',
    Cervello: 'Brain',
    Foto: 'Photos',
    Player: 'Player',
    Notizie: 'News',
    File: 'Files',
    Statistiche: 'Statistics',
    Strumenti: 'Tools',
    Controllo: 'Control',
    Dispositivo: 'Device',
    Rete: 'Network',
    Sistema: 'System',
    Media: 'Media',

    // ---- info tab ----------------------------------------------------------------
    'Uptime, memoria, rete, pila e scheda SD': 'Uptime, memory, network, battery and SD card',
    'Il dispositivo': 'The device',
    Aggiorna: 'Refresh',
    'Heap libero': 'Free heap',
    Minimo: 'Minimum',
    Indirizzo: 'Address',
    Ora: 'Time',
    Pila: 'Battery',
    Microfono: 'Microphone',
    'Eventi registrati': 'Recorded events',
    'Il carattere': 'The character',
    Espressione: 'Expression',
    Attività: 'Activity',
    Motivo: 'Reason',
    'Log seriale': 'Serial log',
    'Premi Start per vedere il log seriale del dispositivo in tempo reale.':
      'Press Start to see the device serial log live.',
    'Il robot ha un umore che cambia con il tempo, la compagnia e gli stimoli: la pagina':
      'The robot has a mood that changes with time, company and stimuli: the page',
    'mostra il viso e le espressioni, questa solo lo stato.':
      'shows the face and the expressions, this one only the state.',
    'non montata': 'not mounted',

    // ---- settings tab ------------------------------------------------------------
    'La voce, le reazioni, il risparmio e la barra di stato':
      'Voice, reactions, power saving and the status bar',
    Interfaccia: 'Interface',
    'Lingua della pagina': 'Page language',
    Lingua: 'Language',
    'Voce e reazioni': 'Voice and reactions',
    Voce: 'Voice',
    'Fine conversazione dopo': 'End the conversation after',
    'Durata max registrazione PTT': 'Max PTT recording length',
    'Push-to-talk: quanto registra al massimo': 'Push-to-talk: how long it records at most',
    'Suoni del viso': 'Face sounds',
    Autonomo: 'Autonomous',
    'Da solo: esplora, guarda, si annoia': 'On its own: explores, looks around, gets bored',
    'Reagisce al movimento (IMU)': 'Reacts to movement (IMU)',
    'Reagisce al suono': 'Reacts to sound',
    'Log CSV su SD (eventi)': 'CSV log on SD (events)',
    Risparmio: 'Power saving',
    Riposo: 'Rest',
    'CPU 80 MHz, vetro più scuro': 'CPU 80 MHz, darker glass',
    'Schermo spento dopo': 'Screen off after',
    'Modalità eco': 'Eco mode',
    '15 fps invece di 30': '15 fps instead of 30',
    'Wi-Fi modem sleep': 'Wi-Fi modem sleep',
    'Meno consumo, più latenza': 'Less power, more latency',
    'Barra di stato': 'Status bar',
    'Cella e percentuale': 'Cell and percentage',
    'Icona Wi-Fi': 'Wi-Fi icon',
    'Impulsi Wi-Fi e chip': 'Wi-Fi and chip pulses',
    'Foglia in low power': 'Leaf in low power',
    'Microfono sempre in home': 'Microphone always on the home',
    Applicazione: 'Applying',
    'Le modifiche sono applicate subito e salvate nel formato binario interno del device.':
      'Changes are applied immediately and saved in the device internal format.',
    Salva: 'Save',
    'Ricarica dal device': 'Reload from the device',
    salvato: 'saved',
    ricaricato: 'reloaded',
    'salvo...': 'saving...',

    // ---- values (selects and rows) ------------------------------------------------
    mai: 'never',
    si: 'yes',
    'in carica': 'charging',
    'a batteria': 'on battery',
    'rimaste': 'left',

    // ---- connectivity: the saved networks -----------------------------------------
    Connetti: 'Connect',
    Riconnetti: 'Reconnect',
    Modifica: 'Edit',
    Elimina: 'Delete',
    'nessuna rete salvata': 'no saved networks',
    'carico...': 'loading...',
    'in uso': 'in use',
    'in uso:': 'in use:',
    'IN USO': 'IN USE',
    'Spegni la radio Wi-Fi': 'Turn the Wi-Fi radio off',
    'a schermo spento, per non consumare': 'once the screen is off, to save power',

    // ---- notifications and API page ------------------------------------------------
    Notifiche: 'Notifications',
    'Messaggi di sistema': 'System messages',
    'Voce delle notifiche': 'Notification voice',
    Errori: 'Errors',
    Batteria: 'Battery',
    'Invia prova': 'Send test',
    'inviata al vetro': 'sent to the glass',
    'invio...': 'sending...',
    'Audio e musica': 'Audio and music',
    'File (SD)': 'Files (SD)',
    Viso: 'Face',
    'Assistente e voce': 'Assistant and voice',
    'in riproduzione': 'playing',
    'App sul vetro': 'Apps on the glass',
    'Stream e news': 'Streams and news',
    Metodo: 'Method',
    Percorso: 'Path',
    'Cosa fa': 'What it does',
    Prova: 'Try',
    'Copia come markdown': 'Copy as markdown',
    'Tutti gli endpoint del robot, con esempi e prova': 'Every endpoint of the robot, with examples and a try button',

    // ---- mp3 page ------------------------------------------------------------------
    Libreria: 'Library',
    Riproduzione: 'Playback',
    Play: 'Play',
    Fermato: 'Stopped',
    'in riproduzione': 'playing',
    'in pausa': 'paused',
    fermo: 'stopped',
    Cartella: 'Folder',
    'Nessun brano': 'No track',
    Usa: 'Use',
    Profili: 'Profiles',
    Profilo: 'Profile',
    Nuovo: 'New',
    aperta: 'open',
  },
};

let lang = 'it';

// Every string we know how to translate back to its Italian source, so switching
// en -> it (or to a future language) works without reloading the page.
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

// The text in `s` for the current language, or null when nothing has to change.
function mapText(s) {
  if (!s) return null;
  const source = TO_SOURCE.get(s.trim()) || s.trim();
  const dict = DICTS[lang];
  // Italian is the source language: going back means showing the source again, even
  // though there is no `it` dictionary to look it up in.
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

// The tabs re-render their DOM (a refresh, a poll, a toast): translate what appears.
// Only while a non-Italian language is active, and one pass per animation frame.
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

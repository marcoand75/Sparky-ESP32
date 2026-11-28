# Standard per siti di progetto su GitHub Pages

**Versione 2.0.0 · verificato il 28 novembre 2026**

Riferimento unico per creare un sito nuovo o allineare un sito esistente. Obiettivi: uniformità tra progetti, ripetibilità, indicizzazione, accessibilità, prestazioni e leggibilità da parte di assistenti AI.

## 0. Come usare il documento

| Situazione | Percorso |
|---|---|
| Sito nuovo | §1–§12, poi gli allegati |
| Sito già presente | **Prima §13**, poi solo le sezioni che coprono le lacune |
| Revisione prima di un rilascio | §14 |
| Lavoro affidato a un assistente AI | Allegato D |

### Livelli delle regole

- **DEVE**: obbligatorio. Un'eccezione va registrata nelle deroghe (§12).
- **DOVREBBE**: scelta predefinita. Si può cambiare con una motivazione.
- **PUÒ**: opzionale.

### Livelli di conformità

| Livello | Contenuto |
|---|---|
| **1 · Base** | HTML valido e leggibile senza JS, title, description, canonical, sitemap, accessibilità di base, nessun dato sensibile, controllo automatico senza errori |
| **2 · Standard** (predefinito) | Livello 1 + deploy con controlli, anteprime social, un URL per lingua, 404, Search Console, budget prestazionali |
| **3 · Crescita** | Livello 2 + piano contenuti, misurazione, SEM, gestione del consenso se necessaria |

### Natura dei requisiti

Non tutto ciò che è "buona pratica SEO" è richiesto dai motori. In questo documento:

- le soglie di §9 sui Core Web Vitals sono metriche pubbliche;
- lunghezze di title e description, budget di peso e struttura del repository sono **convenzioni interne**, non limiti imposti dai motori;
- nessuna regola garantisce indicizzazione, posizionamento o citazioni nelle risposte AI.

---

## 1. Scheda progetto (da compilare prima di scrivere codice)

La guida resta neutra. I dati del singolo progetto stanno in `docs/SITE-PROFILE.md` e in `site.config.json`, nel repository di quel progetto.

| Campo | Segnaposto / domanda |
|---|---|
| Nome | `{{PROJECT_NAME}}` |
| Account e repository | `{{USER}}`, `{{REPO}}` |
| Definizione in 1–2 frasi | Che cos'è, per chi, quale problema risolve (`{{DEFINITION_IT}}`, `{{DEFINITION_EN}}`) |
| Tipo | App, libreria, CLI, hardware, ricerca, portfolio, altro |
| Pubblico e azione principale | Chi arriva e cosa deve fare (scaricare, installare, leggere, contribuire) |
| Lingue e lingua predefinita | Esempio: `it`, `en` |
| URL | Sito di progetto, sito utente o dominio personalizzato |
| Sito esistente | Sì/no, stack, URL già pubblici |
| Licenza | `{{LICENSE_NAME}}`, `{{LICENSE_URL}}` |
| Marchio | Colore accento, logo, favicon, immagine social |
| Natura commerciale | Gratuito, donazioni, prodotto a pagamento, SaaS |
| Analytics, annunci, servizi di terze parti | Quali, oppure nessuno |
| Crawler AI per l'addestramento | Consentire, bloccare, nessuna preferenza |
| Prove disponibili | Screenshot, demo, benchmark, release |

Gli altri segnaposto usati negli allegati sono descrittivi (`{{TAGLINE_IT}}`, `{{SCREENSHOT_ALT_IT}}` e simili). `{{PREFIX}}` è un identificatore breve e unico per le chiavi di `localStorage`.

**Regola:** nessun `{{…}}` DEVE arrivare in produzione. Il controllo dell'Allegato B lo verifica nei file HTML, XML, TXT e JSON del sito. `{{PREFIX}}` nei file JS va controllato con una ricerca testuale.

---

## 2. Hosting: vincoli da conoscere subito

### 2.1 Tipo di URL

| Tipo | URL | Conseguenze |
|---|---|---|
| Sito di progetto | `https://{{USER}}.github.io/{{REPO}}/` | Vive in una sottocartella di un host condiviso tra tutti i tuoi progetti |
| Sito utente o organizzazione | `https://{{USER}}.github.io/` | Controlli la radice dell'host |
| Dominio o sottodominio personalizzato | `https://esempio.tld/` | Controlli la radice; consigliato se il sito conta per la ricerca |

Per un sito di progetto:

| Elemento | Comportamento |
|---|---|
| `robots.txt` | **Il file in `{{REPO}}/robots.txt` viene ignorato.** Vale solo quello alla radice dell'host. [1] |
| Favicon nei risultati Google | Una per hostname: le sottocartelle non possono averne una propria. La favicon resta utile nel browser. [2] |
| Nome del sito nei risultati Google | Non supportato a livello di sottocartella. [3] |
| `sitemap.xml` | Funziona. Va inviata in Search Console o dichiarata nel `robots.txt` della radice. [4] |
| Percorsi | Usa percorsi relativi. `/assets/...` punta fuori dal progetto. Fa eccezione la 404, che DEVE usare `/{{REPO}}/...`. |
| `localStorage` | È condiviso tra i progetti dello stesso host: chiavi sempre con prefisso `{{PREFIX}}_`. Non salvare segreti. |

Per governare il crawling dei siti di progetto senza dominio proprio, crea il repository `{{USER}}.github.io` e metti lì **un solo** `robots.txt` (Allegato A8), con le righe `Sitemap:` di tutti i progetti. Se non esiste alcun `robots.txt`, Google considera consentita la scansione. [1]

### 2.2 Limiti d'uso

GitHub Pages non è destinato né consentito come hosting gratuito per un'attività online, un e-commerce o un sito orientato principalmente a transazioni commerciali o SaaS commerciale. Non va usato per transazioni sensibili. [5]

Limiti indicati: sito pubblicato fino a 1 GB, deploy entro 10 minuti, banda indicativa di 100 GB al mese. [5] Se il progetto diventa commerciale, scegli un altro hosting **prima** di investire in SEM.

### 2.3 Dominio personalizzato

- DOVREBBE essere scelto prima del lancio: cambiare URL dopo comporta una migrazione.
- Verifica il dominio su GitHub, evita record DNS wildcard e attiva HTTPS.
- Con deploy tramite GitHub Actions il dominio si imposta nelle impostazioni di Pages; non fare affidamento su un file `CNAME`.
- Dopo il cambio aggiorna `baseUrl`, canonical, hreflang, Open Graph, JSON-LD, sitemap, 404 e `llms.txt`.

---

## 3. Architettura e struttura

### 3.1 Scelta dello stack

| Caso | Scelta |
|---|---|
| Fino a circa 5 pagine per lingua | HTML + CSS + JS **senza build** (predefinito) |
| Molte pagine, blog, documentazione o più lingue | Generatore statico con output HTML completo |
| Sito esistente funzionante | **Mantieni lo stack.** Lo standard riguarda il risultato pubblicato |

Il limite del "senza build" è la duplicazione di header, footer e metadati tra le pagine. Quando diventa fonte di errori, passa a un generatore. Non risolvere la duplicazione creando i contenuti essenziali con JavaScript.

### 3.2 Principio centrale: l'HTML è completo

- Titoli, testi, navigazione, link, footer e numeri DEVONO essere già presenti nell'HTML pubblicato.
- JavaScript aggiunge soltanto miglioramenti: tema, animazioni, filtri, copia negli appunti.
- La pagina DEVE essere leggibile e navigabile con JavaScript disattivato.
- I contenuti NON DEVONO essere nascosti dal CSS in attesa di uno script che potrebbe non partire.

Googlebot esegue JavaScript, ma non tutti i crawler e gli agenti lo fanno. Un header vuoto riempito da JS o un contatore che nel markup vale `0` sono punti deboli.

### 3.3 Struttura del repository

```text
repo/
├── site.config.json            dati del sito e versione dello standard
├── docs/
│   ├── SITE-STANDARD.md        copia di questo documento
│   ├── SITE-PROFILE.md         scheda progetto, deroghe, decisioni
│   └── site/                   unica cartella pubblicata
│       ├── index.html          lingua predefinita
│       ├── en/index.html       altra lingua
│       ├── 404.html
│       ├── sitemap.xml
│       ├── llms.txt            opzionale
│       └── assets/
│           ├── style.css
│           ├── theme-init.js
│           ├── site.js
│           ├── favicon.svg
│           ├── og-cover.png
│           └── screenshots/
├── tools/
│   ├── check_site.py
│   └── update_stats.py         opzionale
└── .github/workflows/pages.yml
```

- File e cartelle: minuscole, trattini, nessuno spazio. GitHub Pages distingue maiuscole e minuscole.
- Nella cartella pubblicata non entrano note interne, sorgenti grafici, dump, file `.env` o backup.
- `upload-pages-artifact` nelle versioni recenti **esclude i file nascosti**: se serve `.well-known/`, configura e prova il deploy in modo esplicito.

Anteprima locale:

```bash
python -m http.server 8765 --directory docs/site      # Windows: py -m http.server ...
```

Usa un server HTTP invece di `file://`: i moduli ES e `fetch` non funzionano in modo affidabile da file, e gli indirizzi delle cartelle non aprono `index.html`. Per provare anche il percorso `/{{REPO}}/` (404 inclusa), servi una copia del sito dentro una cartella con quel nome. Il server di Python non usa la tua `404.html`: aprila direttamente.

---

## 4. Design system e componenti

### 4.1 Token

- Nomi dei token **uguali in tutti i progetti**, valori personalizzabili: `--accent`, `--bg`, `--surface`, `--line`, `--text`, `--text-dim`, `--teal`, `--amber`, `--red`, `--focus`, `--font`, `--mono`, `--max`.
- Colori definiti nei token e non nelle regole dei componenti.
- Ogni tema ridefinisce tutti i token colore e dichiara `color-scheme`.
- Il colore accento va verificato **in entrambi i temi**: un colore molto chiaro, leggibile su fondo scuro, di solito non lo è su fondo bianco.
- Preferisci i font di sistema. Se usi un font web, ospitalo nel repository e verificane la licenza.

### 4.2 Tema chiaro/scuro

- Preferenza salvata, altrimenti `prefers-color-scheme`.
- `theme-init.js` è l'**unica eccezione** a `defer`: sta nel `<head>`, prima del CSS, ed è minimo. Serve a evitare il lampo del tema sbagliato.
- Ogni accesso a `localStorage` sta in `try/catch`.
- Il pulsante espone lo stato (`aria-pressed`) e compare solo se JS funziona.

### 4.3 Motion

- Rispetta `prefers-reduced-motion`.
- Nascondi per il reveal solo elementi sotto la piega, e solo dopo aver verificato che `IntersectionObserver` esiste.
- Mai animare l'elemento principale visibile al caricamento.

### 4.4 Pagina e navigazione

- Tag semantici: `header`, `nav`, `main`, `section`, `article`, `figure`, `footer`.
- Un solo `<h1>` per pagina e nessun salto di livello. È la convenzione dello standard, utile a ordine e accessibilità.
- Link "salta al contenuto" come primo elemento.
- Voce attiva tra pagine con `aria-current="page"`.
- Menu mobile utilizzabile da tastiera; senza JS i link restano raggiungibili.
- Link esterni nella stessa scheda come predefinito. Se usi `target="_blank"`, aggiungi `rel="noopener noreferrer"`.

### 4.5 Contenuto minimo della home

| Blocco | Contenuto | Livello |
|---|---|---|
| Hero | Cos'è, per chi, beneficio, azione principale | DEVE |
| Prova | Screenshot, demo o esempio di output reale | DEVE |
| Funzionalità | Cosa fa, con esempi concreti | DEVE |
| Avvio rapido | Requisiti, installazione, primo utilizzo | DEVE se è software |
| Stato e limiti | Maturità, piattaforme, limiti noti, ultima versione | DOVREBBE |
| Architettura, API, decisioni | Solo se utili al pubblico | PUÒ |
| Domande frequenti | Domande reali, con risposte visibili | PUÒ |
| Footer | Repository, licenza, supporto, data di aggiornamento, privacy se necessaria | DEVE |
| Donazioni | Link a `{{DONATION_URL}}` | PUÒ |

Ancore consigliate, stabili e in inglese in tutte le lingue: `#top`, `#screens`, `#features`, `#quickstart`, `#architecture`, `#api`, `#dev`, `#decisions`. Includi solo le sezioni con contenuto vero. Un argomento con un proprio intento di ricerca (installazione, API, confronto) merita una pagina, non solo un'ancora.

---

## 5. Multilingua

### 5.1 Regola predefinita: un URL per lingua

Google raccomanda URL diversi per ogni versione linguistica. [6] Lo scambio via CSS di coppie `<span class="it">` / `<span class="en">` sullo stesso URL ha questi limiti:

- le due lingue convivono nello stesso HTML;
- title, description, anteprima social e dati strutturati hanno una sola versione statica;
- non si può usare `hreflang`;
- non si può condividere né indicizzare separatamente una lingua.

Quindi, per i siti nuovi:

- `/` per la lingua predefinita, `/en/` (o altro codice) per le altre;
- `lang` corretto nell'HTML sorgente;
- title, description, Open Graph, `alt` e JSON-LD tradotti;
- canonical **autoreferenziale** in ogni versione: la pagina inglese non punta a quella italiana;
- `hreflang` assoluto e reciproco, con ogni pagina che elenca anche se stessa; `x-default` consigliato; [7]
- selettore lingua con **link veri**;
- **nessun reindirizzamento automatico** basato su `navigator.language` o posizione. [6] È ammesso un suggerimento non invasivo;
- parità: quando cambia un contenuto, aggiorna tutte le lingue nello stesso commit.

### 5.2 Sito esistente con toggle

È ammesso come **deroga registrata** a livello 1. Nel frattempo: HTML iniziale in una lingua definita, metadati coerenti con quella lingua, `lang` aggiornato al cambio, chiave `{{PREFIX}}_lang`. Migra se la seconda lingua deve portare traffico.

Non aggiungere traduzioni automatiche non rilette solo per aumentare il numero di pagine.

---

## 6. SEO tecnica e contenuti

### 6.1 Metadati

| Elemento | Regola |
|---|---|
| `<title>` | DEVE essere unico, descrittivo, nella lingua della pagina. Convenzione: nome + funzione, circa 50–60 caratteri |
| `meta description` | DEVE descrivere la pagina in modo unico. Convenzione: circa 120–160 caratteri. Il motore può mostrare un altro testo |
| `canonical` | DEVE essere uno solo, assoluto, coerente con sitemap e link interni |
| `meta robots` | Assente nelle pagine da indicizzare; `noindex` in 404, bozze e pagine di servizio |
| `meta keywords` | Non usarlo |

Le anteprime di sviluppo non vanno pubblicate su URL accessibili e indicizzabili. Non usare `robots.txt` per rimuovere una pagina dall'indice: una pagina bloccata non permette al crawler di leggerne il `noindex`.

### 6.2 Sitemap

- Solo URL canonici, assoluti, indicizzabili, che rispondono 200. Niente ancore `#` o 404.
- `lastmod` solo se accurato: cambia quando cambia davvero il contenuto, non a ogni deploy.
- Google ignora `priority` e `changefreq`: non servono. [4]

### 6.3 Contenuti e intento di ricerca

Prima di scrivere, associa a ogni pagina un intento in `SITE-PROFILE.md`:

| Pagina | Domanda dell'utente | Query indicative | Azione |
|---|---|---|---|
| Home | Che cos'è e fa al caso mio? | nome, categoria + funzione | Provare |
| Guida | Come si usa? | "come fare X con …" | Installare |

- Scrivi la risposta diretta all'inizio, poi i dettagli.
- Usa le parole del pubblico, senza ripetizioni forzate.
- Pubblica informazioni originali e verificabili: esempi, misure con metodo e data, limiti.
- Link interni con testo descrittivo (non "clicca qui").
- Ogni pagina indicizzabile DEVE essere raggiungibile tramite link.
- Evita pagine quasi uguali create solo per intercettare varianti di una query.
- Dichiara autore, licenza, versione e data di aggiornamento.
- Cura la scoperta fuori dal sito: descrizione, URL e topic del repository, README con link al sito, release, link reali da risorse pertinenti. Niente link o menzioni artificiali.

### 6.4 Open Graph e card social

- DEVONO esserci `og:type`, `og:title`, `og:description`, `og:url`, `og:image`, più `twitter:card`.
- URL immagine assoluto, con `og:image:width`, `height` e `alt`.
- Convenzione: **immagine dedicata 1200×630**, PNG o JPEG, testo grande, non uno screenshot ritagliato a caso.
- Per X, i tag `twitter:title`, `description` e `image` servono se devono differire da Open Graph; aggiungili comunque se una prova di anteprima lo richiede.

### 6.5 Dati strutturati

- JSON-LD coerente con il contenuto **visibile**, con URL assoluti.
- Scegli il tipo reale: `WebSite`, `SoftwareApplication`, `SoftwareSourceCode`, `Product`, `Article`, `BreadcrumbList`.
- `WebSite` per il nome del sito ha senso solo sulla home di dominio o sottodominio. [3]
- Per il risultato arricchito "app software" Google richiede nome, prezzo (`0` se gratuita) **e** una valutazione o recensione. [8] **Non inventare mai voti o recensioni.** Senza dati reali il markup può restare, ma non dà diritto al risultato arricchito.
- I risultati arricchiti FAQ non compaiono più in Google Search dal 7 maggio 2026: non aggiungere `FAQPage` con quello scopo. [9]
- Un markup valido non garantisce alcun risultato arricchito.
- Verifica con [Schema Markup Validator](https://validator.schema.org/) (sintassi e vocabolario) e [Rich Results Test](https://search.google.com/test/rich-results) (idoneità Google).

---

## 7. Indicizzazione e monitoraggio

### 7.1 Al lancio

1. Controlla da finestra anonima: stato 200, canonical, assenza di `noindex`, sitemap raggiungibile, 404 corretta.
2. **Google Search Console:** per un sito di progetto crea una proprietà "Prefisso URL" con l'URL completo di barra finale. La proprietà "Dominio" richiede la verifica DNS, quindi un dominio tuo.
3. Verifica con file HTML o meta tag e **non rimuoverlo** dopo.
4. Invia `sitemap.xml`.
5. Usa "Controllo URL" sulle pagine principali.
6. **Bing Webmaster Tools:** aggiungi il sito o importalo da Search Console.

### 7.2 IndexNow (PUÒ)

Notifica ai motori partecipanti le pagine create, modificate o rimosse. Google non va considerato tra i destinatari. In un sito di progetto il file chiave può stare nella cartella del progetto: va indicato con `keyLocation` e vale solo per gli URL sotto quella cartella. [10] Invia solo cambiamenti reali, dopo che il deploy è online.

### 7.3 Controlli periodici

| Quando | Cosa |
|---|---|
| A ogni rilascio | §14 |
| Dopo 1–2 settimane dal lancio | Copertura, sitemap, errori di scansione |
| Ogni mese | Query, pagine, clic, CTR, Core Web Vitals, link rotti |
| Ogni 6 mesi | Versione dello standard, crawler AI, dipendenze, azioni CI, privacy |

Una pagina non indicizzata subito non è necessariamente un errore. La sitemap è un suggerimento, non una garanzia. [4]

---

## 8. AI friendly

### 8.1 Cosa conta

Per le funzioni AI di Google Search vale la SEO ordinaria. Google dichiara che non servono `llms.txt`, markup speciale, spezzettamento dei testi o riscritture per l'AI. [11] Per gli altri sistemi non esiste una regola comune.

Priorità:

1. contenuto completo nell'HTML (§3.2);
2. una definizione chiara e autosufficiente in apertura;
3. titoli descrittivi, tabelle ed elenchi quando aiutano davvero;
4. fatti con versione, data, unità di misura e fonte;
5. comandi ed esempi come testo, non solo dentro immagini;
6. diagrammi con descrizione testuale;
7. nomi coerenti tra sito, README, release e pacchetti;
8. limiti e requisiti dichiarati.

### 8.2 `llms.txt` (PUÒ)

È una convenzione proposta, non uno standard dei motori di ricerca. Il supporto varia e non va promesso alcun effetto su visibilità o citazioni. Se lo usi: breve, fattuale, link assoluti, allineato alle pagine, nessuna istruzione rivolta ai modelli e nessuna informazione assente dal sito (Allegato A7).

### 8.3 Crawler: ricerca, addestramento e richieste utente

Sono scelte **separate**.

| Fornitore | Addestramento | Ricerca | Richiesta dell'utente |
|---|---|---|---|
| OpenAI [12] | `GPTBot` | `OAI-SearchBot` | `ChatGPT-User` (le regole robots potrebbero non applicarsi) |
| Anthropic [13] | `ClaudeBot` | `Claude-SearchBot` | `Claude-User` |
| Google | `Google-Extended` è un controllo d'uso dei contenuti per prodotti AI, distinto da Search | `Googlebot` | — |
| Perplexity | — | `PerplexityBot` | `Perplexity-User` (in genere non segue robots) |

- Bloccare un bot di addestramento non blocca i bot di ricerca, e viceversa.
- Bloccare `Google-Extended` non rimuove le pagine da Google Search e non governa le funzioni AI di Search. [16]
- Google annuncia per l'inizio del 2027 il supporto a un segnale comune di preferenza sull'addestramento AI: da ricontrollare alla prossima revisione. [17]
- Un gruppo specifico (`User-agent: NomeBot`) **sostituisce** il gruppo `*` per quel bot: se hai divieti generali, ripetili.
- Ripetere `Allow: /` per ogni bot è inutile se tutto è già consentito.
- Dal 30 ottobre 2026 Anthropic dichiara di riconoscere anche un segnale di preferenza "no AI training" basato su una bozza IETF, in introduzione graduale. Una regola che nomina `ClaudeBot` ha precedenza. [13] Trattandosi di una bozza, consulta la sintassi aggiornata prima di adottarlo.
- `robots.txt` non è un controllo di accesso. Ciò che è riservato non va pubblicato.

Nomi e comportamenti cambiano: ricontrolla le fonti prima di modificare le regole.

---

## 9. Prestazioni

### 9.1 Core Web Vitals

| Metrica | Obiettivo (75° percentile degli utenti reali) |
|---|---|
| LCP | ≤ 2,5 s |
| INP | ≤ 200 ms |
| CLS | ≤ 0,1 |

Lighthouse è un test di laboratorio: non misura l'INP degli utenti reali e il suo TBT è solo un indicatore. Con poco traffico i dati sul campo possono non essere disponibili. `defer` da solo non garantisce un buon INP.

### 9.2 Budget interni (DOVREBBE)

| Risorsa | Budget iniziale per la home |
|---|---|
| Peso trasferito totale | ≤ 1 MB |
| JavaScript compresso | ≤ 100 KB |
| Immagine principale | ≤ 250 KB |
| Lighthouse mobile | Prestazioni, accessibilità, SEO ≥ 90 |

### 9.3 Immagini

- `alt` che descrive la funzione dell'immagine; `alt=""` per quelle decorative.
- `width` e `height` con le proporzioni reali; nel CSS `height: auto`.
- Immagine LCP: **mai** `lazy`; PUÒ avere `fetchpriority="high"`.
- Sotto la piega: `loading="lazy"` e `decoding="async"`.
- WebP o AVIF per le immagini della pagina; PNG quando serve; SVG per icone e diagrammi. Controlla la nitidezza del testo dopo la compressione.
- Usa `srcset`/`sizes` o `<picture>` quando le dimensioni differiscono molto tra mobile e desktop.
- Nomi descrittivi, per esempio `dashboard-vista-scura.webp`.

### 9.4 Script, CSS e terze parti

- `defer` o `type="module"` per gli script; `async` per quelli indipendenti. Eccezione: §4.2.
- Un solo CSS è il predefinito per siti piccoli.
- Ogni servizio di terze parti richiede una necessità, un responsabile e una valutazione di privacy e peso.
- GitHub Pages non permette di scegliere la durata della cache. Se un asset aggiornato resta vecchio, versiona il nome o aggiungi `?v=…`.

---

## 10. Accessibilità, sicurezza e privacy

### 10.1 Accessibilità (riferimento: WCAG 2.2 AA)

- Contrasto: 4,5:1 per il testo normale, 3:1 per testo grande e componenti.
- Tutto usabile da tastiera, con focus visibile e non coperto.
- Bersagli interattivi di almeno 24×24 CSS px, salvo le eccezioni previste.
- Zoom e reflow: nessuna perdita a 320 CSS px; prova anche a 390 px.
- Informazioni non affidate al solo colore.
- Controlli con nome accessibile; cambi di lingua nel testo segnati con `lang`.
- Video con sottotitoli.

I controlli automatici coprono solo una parte: prova a mano tastiera, zoom e, per i flussi principali, un lettore di schermo.

### 10.2 Sicurezza e igiene del repository

- Nessun segreto, token, IP, SSID, dato personale o percorso locale in sorgenti, screenshot, metadati e cronologia git. Un segreto pubblicato va **revocato**, non solo cancellato.
- Rimuovi i metadati EXIF dalle foto.
- Librerie ospitate nel repository; se usi una CDN, versione esatta e `integrity`.
- Mai inserire testo da URL o dati esterni con `innerHTML`.
- GitHub Pages non consente header HTTP personalizzati. Una CSP via `<meta>` è possibile ma parziale (per esempio non supporta `frame-ancestors`); va provata con script inline e terze parti.
- In CI: permessi minimi. Per una catena di fornitura più rigorosa, fissa le azioni allo SHA del commit e aggiornale con Dependabot.
- Verifica diritti d'uso di font, icone, immagini e testi; includi `LICENSE`.
- Aggiungi nel repository `README.md` con link al sito e, se utile, `SECURITY.md` e `CONTRIBUTING.md`.

### 10.3 Privacy e consenso

*Indicazioni operative, non consulenza legale. Per casi con tracciamento o profilazione serve una verifica competente.*

- Predefinito: **nessun analytics, cookie non tecnico o contenuto incorporato di terze parti**.
- Il tema salvato localmente su scelta dell'utente è una preferenza tecnica; documentala se hai un'informativa.
- GitHub, come host, tratta dati tecnici dei visitatori: considera questo aspetto nell'informativa.
- Video, mappe, font remoti, widget e pulsanti donazione incorporati possono trasferire dati. Preferisci semplici link.
- Prima di attivare analytics o pubblicità: mappa i dati, definisci base giuridica e informativa, applica le linee guida del Garante del 10 giugno 2021 sui cookie. [14]
- Se serve consenso: tracker bloccati prima della scelta, rifiuto facile quanto l'accettazione, scelta granulare, revoca sempre disponibile. Scorrere la pagina non è consenso.
- "Senza cookie" non significa automaticamente "senza obblighi".

---

## 11. SEM e misurazione

SEO e SEM sono distinti: gli annunci non migliorano il posizionamento organico.

### 11.1 Quando attivarlo

Solo se: l'uso di GitHub Pages è compatibile (§2.2), esiste un obiettivo misurabile, la landing page risponde all'annuncio, privacy e consenso sono risolti, c'è un budget massimo con un criterio di stop.

### 11.2 Piano di campagna (in `SITE-PROFILE.md`)

| Campo | Da definire |
|---|---|
| Obiettivo e conversione | Download, installazione, contatto |
| Pubblico, lingua, area | — |
| Parole chiave e corrispondenze | Raggruppate per intento |
| Parole chiave escluse | Ricerche non pertinenti |
| Annuncio e landing | Messaggio coerente |
| Budget, durata, stop | Cifra massima e soglia di costo per conversione |
| UTM | `utm_source`, `utm_medium`, `utm_campaign` in minuscolo |

- Il canonical punta all'URL senza parametri. Non usare UTM nei link interni né dati personali nei parametri.
- Una landing solo per annunci PUÒ essere `noindex`; il controllo la esclude dalla sitemap.
- Un clic su "Scarica" non è un'installazione: definisci con precisione cosa misuri.
- Con i servizi pubblicitari Google e utenti SEE verifica i requisiti correnti di consenso, incluso Consent Mode v2. **Consent Mode non è un banner** e non sostituisce la raccolta del consenso.

### 11.3 KPI

| Area | Indicatori |
|---|---|
| Organico | Pagine indicizzate, impressioni, clic, CTR, query |
| Qualità | Core Web Vitals, errori, link rotti |
| Obiettivo | Download, stelle, contatti (solo se pertinenti) |
| Campagne | Spesa, clic, conversioni, costo per conversione |
| AI | Referral osservabili e prove manuali datate, senza considerarle una misura completa |

Senza analytics usa Search Console, Bing Webmaster Tools e i dati pubblici di GitHub.

---

## 12. Standard di sviluppo e ripetibilità

### 12.1 Dove vive lo standard

1. Un repository sorgente (per esempio un **template repository**) contiene la versione ufficiale della guida e dei file degli allegati.
2. Ogni progetto ne copia una versione in `docs/SITE-STANDARD.md` e la dichiara in `site.config.json` (`standardVersion`).
3. La guida non si modifica nel singolo progetto: le differenze vanno in `SITE-PROFILE.md`.
4. Versionamento: **major** per modifiche incompatibili, **minor** per nuove regole, **patch** per correzioni. Aggiorna il registro in fondo.
5. I miglioramenti scoperti in un progetto tornano prima nel repository sorgente.

### 12.2 Deroghe

| ID | Regola | Motivo | Rischio | Revisione entro |
|---|---|---|---|---|
| D-001 | §5.1 | Toggle ereditato | Seconda lingua non indicizzabile separatamente | AAAA-MM-GG |

Il controllo automatico non legge le deroghe. Se una deroga riguarda un errore bloccante, esegui in CI `--report` per il tempo concordato e registra anche questa scelta.

### 12.3 Git e rilascio

- Branch brevi e pull request anche per lavori in autonomia, quando la modifica non è banale.
- Messaggi di commit in inglese, preferibilmente Conventional Commits (`feat(site): …`, `fix(seo): …`, `docs(site): …`).
- Nessun push o pubblicazione da parte di automazioni o assistenti senza autorizzazione.
- In GitHub imposta Pages con sorgente **GitHub Actions**, proteggi il branch principale e richiedi il job `check`.
- Il workflow (Allegato C) controlla anche le pull request e pubblica solo dal branch `main`. Se il branch ha un altro nome, adattalo.
- Se il repository ha già una CI per il codice, tienila separata e non duplicare i test.
- **Rollback:** `git revert` del commit difettoso, poi nuovo deploy.

### 12.4 Contatori (PUÒ)

- Mostra solo numeri utili al pubblico; commit e righe di codice non misurano la qualità.
- Il **valore reale sta nell'HTML**: `<b data-stat="commits">128</b>`.
- `tools/update_stats.py` (Allegato C2) aggiorna i valori; il numero di test arriva dal test runner con `--tests`.
- `files` e `loc` contano i file tracciati da git, esclusa la cartella del sito; le estensioni si configurano con `locExtensions` e le righe vuote sono incluse.
- Non eseguirlo su un clone shallow (in CI serve `fetch-depth: 0`).
- Un'animazione, se presente, parte dal valore reale già scritto.

---

## 13. Adozione su un sito esistente

**Regola principale: prima misurare, poi modificare. Allineare non significa riscrivere.**

### Fase 0 · Fotografia (nessuna modifica)

- [ ] Branch dedicato e punto di ripristino (tag).
- [ ] Inventario di **tutti gli URL pubblici**: sitemap, link interni, Search Console, README, release, link esterni noti. Includi ancore, file scaricabili e immagini usate altrove.
- [ ] Per ogni URL: title, canonical, indicizzabilità, lingua.
- [ ] Esportazione delle prestazioni di Search Console, se disponibile.
- [ ] Lighthouse mobile, screenshot desktop e mobile, errori in console.
- [ ] Metodo di deploy, dominio, DNS, servizi di terze parti.
- [ ] File di verifica (Search Console e altri) da conservare.
- [ ] `python tools/check_site.py --report`, con `site.config.json` puntato alla **cartella di output**. Il controllo si aspetta una cartella di HTML statico con `index.html`.

### Fase 1 · Analisi delle lacune

Compila in `SITE-PROFILE.md`:

| ID | Regola | Stato attuale e prova | Esito (OK / manca / diverso / non applicabile) | Priorità | Intervento | Rischio per URL o SEO |
|---|---|---|---|---|---|---|

| Priorità | Significato | Esempi |
|---|---|---|
| **P0** | Danno in corso | Segreti esposti, `noindex` accidentale, sito rotto, violazione privacy o dei termini |
| **P1** | Blocca scoperta o uso | Contenuto solo via JS, canonical errati, link rotti, problemi gravi di accessibilità |
| **P2** | Qualità e uniformità | Social, immagini, prestazioni, controlli CI |
| **P3** | Evoluzione | Token, struttura cartelle, contenuti nuovi |

### Fase 2 · Interventi in ordine

1. P0.
2. Controllo automatico in sola lettura (`--report`).
3. Metadati, canonical, sitemap, link.
4. HTML completo senza JS.
5. Accessibilità e prestazioni.
6. Token e componenti, un gruppo alla volta.
7. Multilingua su URL separati.
8. Controllo bloccante in CI.

Una modifica logica per pull request. **Non cambiare nello stesso rilascio URL, stack e contenuti**: diventa impossibile capire la causa di un calo.

### Cosa conservare

- URL, ancore pubbliche, percorsi di file scaricabili.
- Stack, identità visiva, contenuti validi.
- File di verifica, ID di misurazione, dominio.
- `localStorage`: se rinomini una chiave, leggi quella vecchia e migra il valore.

La struttura di §3.3 è predefinita per i progetti nuovi. In un sito esistente cartelle e nomi dei file PUÒ lasciarli come sono e configurare `siteDir` e il workflow. Gli allegati sono basi da **fondere**, non file da sovrascrivere.

### Se un URL deve cambiare

- Prepara la mappa `vecchio → nuovo`, uno a uno; non mandare tutto in home.
- GitHub Pages statico non permette di definire redirect 301 per singolo percorso. Se l'host non offre alternative, lascia al vecchio URL una pagina con `<meta http-equiv="refresh" content="0; url=URL_ASSOLUTO">`, canonical al nuovo e link visibile. Google interpreta il meta refresh immediato come redirect permanente. [15]
- Il controllo riconosce le pagine con meta refresh a 0 secondi: richiede canonical assoluto e link visibile, e le esclude dalla sitemap finale. Non aggiungere `noindex`.
- Aggiorna link interni, canonical, hreflang e sitemap; mantieni i redirect a lungo, almeno un anno.
- Per cambio di dominio verifica entrambe le proprietà e il comportamento effettivo dei redirect di GitHub.

### Fase 3 · Verifica

- [ ] Ogni URL dell'inventario risponde o è reindirizzato correttamente.
- [ ] Confronto con la fotografia iniziale: nessuna regressione.
- [ ] Sitemap inviata e controllo di Search Console a 1, 2 e 4 settimane.

---

## 14. Checklist di rilascio

"Fatto" significa: controllo automatico senza errori, voci manuali pertinenti verificate, deroghe registrate. Prima di ogni commit bastano i controlli sulle parti toccate; l'elenco completo si applica al rilascio.

**Automatico** (`python tools/check_site.py`): lang, title, viewport, un `<h1>`, id duplicati, `alt` e dimensioni delle immagini, JSON-LD sintatticamente valido, riferimenti interni, description, canonical, URL social assoluti, reciprocità hreflang, allineamento della sitemap, segnaposto.

Lo script **non** controlla: ancore `#`, `srcset`, `url()` nel CSS, link esterni, contenuto di `llms.txt` oltre ai segnaposto, qualità dei testi, contrasto, prestazioni, segreti.

**Manuale:**

- [ ] Contenuto veritiero e aggiornato in tutte le lingue.
- [ ] Pagina completa con JS disattivato.
- [ ] Nessun errore in console.
- [ ] Tema chiaro e scuro; nessun lampo al caricamento.
- [ ] Selettore lingua e link corretti.
- [ ] Nessuno scorrimento orizzontale a 320 e 390 px.
- [ ] Tastiera, focus, zoom, contrasto in entrambi i temi, movimento ridotto.
- [ ] Lighthouse mobile e budget.
- [ ] Anteprima social.
- [ ] Dati strutturati con i due validatori.
- [ ] Link esterni e ancore.
- [ ] `lastmod`, `llms.txt`, contatori.
- [ ] Nessun dato sensibile, anche negli screenshot.
- [ ] Privacy coerente con i servizi realmente attivi.

**Dopo il deploy:**

- [ ] URL di produzione, asset, 404 e sitemap raggiungibili.
- [ ] Canonical e immagine social corretti online.

---

## 15. Errori da evitare

1. Mettere `robots.txt` nella sottocartella del progetto e credere che funzioni.
2. Generare navigazione o testi essenziali solo con JS.
3. Lasciare `0` nei contatori dell'HTML.
4. Due lingue sullo stesso URL come soluzione SEO.
5. Reindirizzare in base alla lingua del browser.
6. Canonical di tutte le lingue verso una sola.
7. Inventare recensioni o valutazioni nel JSON-LD.
8. Presentare `llms.txt` o lo schema come garanzia di visibilità AI.
9. Confondere bot di ricerca e bot di addestramento.
10. `lazy` sull'immagine principale.
11. `width`/`height` stimati con proporzioni sbagliate.
12. Percorsi `/assets/...` in un sito di progetto.
13. Pseudo-tag non convertiti in entità nel testo (`&lt;title&gt;`).
14. `lastmod` aggiornato in automatico senza modifiche reali.
15. Riscrivere o cambiare URL di un sito esistente senza inventario.
16. Attivare tracker prima di aver definito privacy e consenso.
17. Lanciare SEM su un sito non compatibile con i limiti di GitHub Pages.

---

# Allegati

I file seguenti sono la base di partenza. Sostituisci tutti i segnaposto. Le stringhe dell'interfaccia sono in italiano e inglese: adattale alle lingue del progetto.

**Per un progetto nuovo:** copia i file nei percorsi indicati, crea `en/index.html` da A2, aggiungi `favicon.svg`, `og-cover.png` e lo screenshot, quindi esegui il controllo. Se usi una sola lingua, elimina `en/`, gli `hreflang`, il link di cambio lingua, la riga `og:locale:alternate` e la seconda voce di sitemap e `llms.txt`.

## Allegato A · File del sito

### A1 · `site.config.json` (radice del repository)

Lo script usa `siteDir` e `baseUrl`; `update_stats.py` usa `siteDir` e, se presente, `locExtensions`. Gli altri campi documentano il progetto.

```json
{
  "standardVersion": "2.0.0",
  "projectName": "{{PROJECT_NAME}}",
  "siteDir": "docs/site",
  "baseUrl": "https://{{USER}}.github.io/{{REPO}}/",
  "languages": ["it", "en"],
  "defaultLanguage": "it",
  "conformanceTarget": 2
}
```

### A2 · `docs/site/index.html`

Per `en/index.html`: `lang="en"`, testi e segnaposto `_EN`, canonical, `og:url` e `url` del JSON-LD con `en/`, `inLanguage: "en"`, locale Open Graph invertiti, asset con `../assets/`, link di lingua verso `../` (con `lang="it"` e `hreflang="it"`), etichette tradotte. Il blocco `hreflang` resta identico. L'esempio assume software gratuito: cambia tipo e offerta se non è così. `x-default` punta qui alla versione inglese: cambialo se il ripiego internazionale è un altro.

```html
<!doctype html>
<html lang="it" data-theme="dark">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>{{PROJECT_NAME}}: {{TAGLINE_IT}}</title>
  <meta name="description" content="{{DESCRIPTION_IT}}">
  <link rel="canonical" href="https://{{USER}}.github.io/{{REPO}}/">
  <link rel="alternate" hreflang="it" href="https://{{USER}}.github.io/{{REPO}}/">
  <link rel="alternate" hreflang="en" href="https://{{USER}}.github.io/{{REPO}}/en/">
  <link rel="alternate" hreflang="x-default" href="https://{{USER}}.github.io/{{REPO}}/en/">

  <meta property="og:type" content="website">
  <meta property="og:site_name" content="{{PROJECT_NAME}}">
  <meta property="og:locale" content="it_IT">
  <meta property="og:locale:alternate" content="en_US">
  <meta property="og:title" content="{{PROJECT_NAME}}: {{TAGLINE_IT}}">
  <meta property="og:description" content="{{DESCRIPTION_IT}}">
  <meta property="og:url" content="https://{{USER}}.github.io/{{REPO}}/">
  <meta property="og:image" content="https://{{USER}}.github.io/{{REPO}}/assets/og-cover.png">
  <meta property="og:image:width" content="1200">
  <meta property="og:image:height" content="630">
  <meta property="og:image:alt" content="{{OG_IMAGE_ALT_IT}}">
  <meta name="twitter:card" content="summary_large_image">

  <link rel="icon" href="assets/favicon.svg" type="image/svg+xml">
  <script src="assets/theme-init.js"></script>
  <link rel="stylesheet" href="assets/style.css">
  <script src="assets/site.js" defer></script>

  <script type="application/ld+json">
  {
    "@context": "https://schema.org",
    "@type": "SoftwareApplication",
    "name": "{{PROJECT_NAME}}",
    "description": "{{DESCRIPTION_IT}}",
    "url": "https://{{USER}}.github.io/{{REPO}}/",
    "inLanguage": "it",
    "applicationCategory": "{{APP_CATEGORY}}",
    "operatingSystem": "{{OS}}",
    "isAccessibleForFree": true,
    "offers": { "@type": "Offer", "price": "0", "priceCurrency": "EUR" },
    "license": "{{LICENSE_URL}}",
    "sameAs": ["https://github.com/{{USER}}/{{REPO}}"],
    "author": { "@type": "Person", "name": "{{AUTHOR}}", "url": "https://github.com/{{USER}}" }
  }
  </script>
</head>
<body>
  <a class="skip-link" href="#main-content">Vai al contenuto</a>
  <header class="site-header">
    <nav class="wrap" aria-label="Principale">
      <a href="#top">{{PROJECT_NAME}}</a>
      <a href="#features">Funzionalità</a>
      <a href="https://github.com/{{USER}}/{{REPO}}">GitHub</a>
      <a href="en/" hreflang="en" lang="en">English</a>
      <button type="button" id="themeBtn" hidden>Tema</button>
    </nav>
  </header>
  <main id="main-content">
    <section class="wrap hero" id="top">
      <h1>{{H1_IT}}</h1>
      <p>{{DEFINITION_IT}}</p>
      <p><b data-stat="commits">0</b> commit</p>
    </section>
    <section class="wrap" id="features">
      <h2>Funzionalità</h2>
      <article class="reveal">
        <h3>{{FEATURE_TITLE_IT}}</h3>
        <p>{{FEATURE_TEXT_IT}}</p>
        <figure>
          <img src="assets/screenshots/main.webp" alt="{{SCREENSHOT_ALT_IT}}" width="1440" height="900" loading="lazy" decoding="async">
        </figure>
      </article>
    </section>
  </main>
  <footer class="wrap">
    <p>{{PROJECT_NAME}} · <a href="{{LICENSE_URL}}">Licenza</a> · Aggiornato il <time datetime="{{LASTMOD}}">{{LASTMOD}}</time></p>
    <p><a href="https://ko-fi.com/{{KOFI_USER}}" target="_blank" rel="noopener noreferrer">Sostieni su Ko-fi</a></p>
  </footer>
</body>
</html>
```

### A3 · `docs/site/assets/theme-init.js`

```js
// Sincrono nel <head>: evita il lampo del tema sbagliato. Deve restare minimo.
(function () {
  var root = document.documentElement;
  var saved = null;
  try { saved = localStorage.getItem('{{PREFIX}}_theme'); } catch (e) {}
  if (saved !== 'dark' && saved !== 'light') {
    saved = matchMedia('(prefers-color-scheme: light)').matches ? 'light' : 'dark';
  }
  root.dataset.theme = saved;
  root.classList.add('js');
})();
```

### A4 · `docs/site/assets/site.js`

```js
// Solo miglioramento progressivo: senza questo file la pagina resta completa.
(function () {
  var root = document.documentElement;

  var btn = document.getElementById('themeBtn');
  if (btn) {
    var sync = function () { btn.setAttribute('aria-pressed', String(root.dataset.theme === 'dark')); };
    btn.hidden = false;
    btn.setAttribute('aria-label', root.lang === 'it' ? 'Tema scuro' : 'Dark theme');
    sync();
    btn.addEventListener('click', function () {
      root.dataset.theme = root.dataset.theme === 'dark' ? 'light' : 'dark';
      try { localStorage.setItem('{{PREFIX}}_theme', root.dataset.theme); } catch (e) {}
      sync();
    });
  }

  var items = document.querySelectorAll('.reveal');
  var still = matchMedia('(prefers-reduced-motion: reduce)').matches;
  if (still || !('IntersectionObserver' in window)) return;
  var io = new IntersectionObserver(function (entries) {
    entries.forEach(function (e) {
      if (e.isIntersecting) { e.target.classList.remove('pending'); io.unobserve(e.target); }
    });
  });
  items.forEach(function (el) {
    // nasconde solo ciò che è sotto la piega, e solo se l'observer esiste
    if (el.getBoundingClientRect().top > innerHeight) { el.classList.add('pending'); io.observe(el); }
  });
})();
```

### A5 · `docs/site/assets/style.css`

Base minima: aggiungi i componenti del progetto e verifica il contrasto dopo aver cambiato i colori.

```css
/* 1. Token: identici in tutti i progetti nei nomi, personalizzati nei valori */
:root {
  color-scheme: dark;
  --accent: #35e0ff;
  --bg: #0b0f14; --surface: #131a22; --line: #25303c;
  --text: #e8eef4; --text-dim: #b4c0cc;
  --teal: #2dd4bf; --amber: #fbbf24; --red: #f87171;
  --focus: var(--accent);
  --font: system-ui, -apple-system, "Segoe UI", Roboto, sans-serif;
  --mono: ui-monospace, "Cascadia Code", Consolas, monospace;
  --max: 1200px;
}
[data-theme="light"] {
  color-scheme: light;
  --accent: #006d82;
  --bg: #f7f9fb; --surface: #ffffff; --line: #d5dde5;
  --text: #111820; --text-dim: #45515e;
  --teal: #0f766e; --amber: #92400e; --red: #b91c1c;
}
/* 2. Base */
*, *::before, *::after { box-sizing: border-box; }
body { margin: 0; background: var(--bg); color: var(--text); font: 1rem/1.6 var(--font); overflow-wrap: anywhere; }
a { color: var(--accent); }
:focus-visible { outline: 2px solid var(--focus); outline-offset: 3px; }
img, svg { max-width: 100%; }
img { height: auto; }
figure { margin: 0; }
pre { overflow-x: auto; font-family: var(--mono); }
/* 3. Layout e componenti */
.wrap { max-width: var(--max); margin-inline: auto; padding: 1rem; }
.site-header { border-bottom: 1px solid var(--line); }
.site-header nav { display: flex; flex-wrap: wrap; gap: 1rem; align-items: center; }
section { scroll-margin-top: 1rem; }
button { font: inherit; background: var(--surface); color: var(--text); border: 1px solid var(--line); border-radius: 6px; padding: .4rem .8rem; cursor: pointer; }
.skip-link { position: absolute; left: -999rem; }
.skip-link:focus { left: 1rem; top: 1rem; background: var(--surface); padding: .5rem; }
/* 4. Motion */
.js .reveal { transition: opacity .4s, transform .4s; }
.js .reveal.pending { opacity: 0; transform: translateY(12px); }
@media (prefers-reduced-motion: reduce) {
  *, *::before, *::after { animation: none !important; transition: none !important; scroll-behavior: auto !important; }
}
```

### A6 · `docs/site/sitemap.xml` e `404.html`

```xml
<?xml version="1.0" encoding="UTF-8"?>
<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">
  <url>
    <loc>https://{{USER}}.github.io/{{REPO}}/</loc>
    <lastmod>{{LASTMOD}}</lastmod>
  </url>
  <url>
    <loc>https://{{USER}}.github.io/{{REPO}}/en/</loc>
    <lastmod>{{LASTMOD}}</lastmod>
  </url>
</urlset>
```

`404.html` (con dominio proprio o sito utente, sostituisci `/{{REPO}}/` con `/`):

```html
<!doctype html>
<html lang="en" data-theme="dark">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <meta name="robots" content="noindex">
  <title>Page not found · {{PROJECT_NAME}}</title>
  <link rel="stylesheet" href="/{{REPO}}/assets/style.css">
</head>
<body>
  <main class="wrap">
    <h1>Page not found</h1>
    <p lang="it">Pagina non trovata. <a href="/{{REPO}}/">Torna alla home</a>.</p>
    <p><a href="/{{REPO}}/en/">Go to the English home page</a></p>
  </main>
</body>
</html>
```

### A7 · `docs/site/llms.txt` (opzionale)

```markdown
# {{PROJECT_NAME}}

> {{DEFINITION_EN}}

## Documentation
- [Home (English)](https://{{USER}}.github.io/{{REPO}}/en/): {{PAGE_SUMMARY_EN}}
- [Home (italiano)](https://{{USER}}.github.io/{{REPO}}/): {{PAGE_SUMMARY_IT}}

## Repository
- [Source code](https://github.com/{{USER}}/{{REPO}}): {{TECH_STACK}}
- [License]({{LICENSE_URL}}): {{LICENSE_NAME}}
```

### A8 · `robots.txt` (solo alla radice dell'host)

Va nel repository del sito utente oppure nella radice del sito con dominio proprio.

Tutto consentito:

```text
User-agent: *
Allow: /

Sitemap: https://{{USER}}.github.io/{{REPO}}/sitemap.xml
```

Variante: ricerca consentita, raccolta per addestramento rifiutata ai bot indicati. Non copre tutti i crawler esistenti.

```text
User-agent: *
Allow: /

User-agent: GPTBot
User-agent: ClaudeBot
User-agent: Google-Extended
Disallow: /

Sitemap: https://{{USER}}.github.io/{{REPO}}/sitemap.xml
```

## Allegato B · `tools/check_site.py`

Richiede Python 3 e nessuna libreria esterna. Si esegue dalla radice del repository.

```bash
python tools/check_site.py            # bloccante
python tools/check_site.py --report   # solo rapporto
```

```python
#!/usr/bin/env python3
"""Controllo statico del sito secondo lo standard. Solo libreria standard.

Uso:
  python tools/check_site.py                 # fallisce (exit 1) se ci sono errori
  python tools/check_site.py --report        # solo rapporto, exit 0 (siti esistenti)
  python tools/check_site.py --config percorso/site.config.json
"""
import argparse
import json
import re
import sys
import xml.etree.ElementTree as ET
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import unquote, urljoin, urlsplit


class Page(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.lang = None
        self.title = ""
        self.metas = {}
        self.canonical = []
        self.hreflang = {}
        self.headings = []
        self.imgs = []
        self.links = []
        self.refs = []
        self.ids = []
        self.jsonld = []
        self.scripts = []
        self.redirect = False
        self._in_title = False
        self._in_jsonld = False
        self._in_svg = 0
        self._buf = []

    def handle_starttag(self, tag, attrs):
        a = {k: (v or "") for k, v in attrs}
        if "id" in a:
            self.ids.append(a["id"])
        if tag == "svg":
            self._in_svg += 1
        if tag == "html":
            self.lang = a.get("lang")
        elif tag == "title" and not self._in_svg:
            self._in_title = True
        elif tag == "meta":
            if a.get("http-equiv", "").lower() == "refresh" and re.match(r"\s*0\s*;", a.get("content", "")):
                self.redirect = True
            key = a.get("name") or a.get("property")
            if key:
                self.metas[key.lower()] = a.get("content", "")
        elif tag == "link":
            rel = a.get("rel", "").lower().split()
            if "canonical" in rel:
                self.canonical.append(a.get("href", ""))
            elif "alternate" in rel and "hreflang" in a:
                self.hreflang[a["hreflang"].lower()] = a.get("href", "")
            if a.get("href") and set(rel) & {"stylesheet", "icon", "preload", "manifest", "apple-touch-icon"}:
                self.refs.append(a["href"])
        elif re.fullmatch(r"h[1-6]", tag):
            self.headings.append(int(tag[1]))
        elif tag == "img":
            self.imgs.append(a)
            if a.get("src"):
                self.refs.append(a["src"])
        elif tag == "source" and a.get("src"):
            self.refs.append(a["src"])
        elif tag == "a":
            self.links.append(a)
            if a.get("href"):
                self.refs.append(a["href"])
        elif tag == "script":
            if a.get("type") == "application/ld+json":
                self._in_jsonld = True
                self._buf = []
            elif a.get("src"):
                self.refs.append(a["src"])
                self.scripts.append(a)

    def handle_endtag(self, tag):
        if tag == "svg" and self._in_svg:
            self._in_svg -= 1
        elif tag == "title":
            self._in_title = False
        elif tag == "script" and self._in_jsonld:
            self._in_jsonld = False
            self.jsonld.append("".join(self._buf))

    def handle_data(self, data):
        if self._in_title:
            self.title += data
        if self._in_jsonld:
            self._buf.append(data)


def page_url(base, rel):
    if rel == "index.html":
        return base
    if rel.endswith("/index.html"):
        return base + rel[: -len("index.html")]
    return base + rel


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--config", default="site.config.json")
    ap.add_argument("--report", action="store_true")
    args = ap.parse_args()

    cfg_path = Path(args.config).resolve()
    cfg = json.loads(cfg_path.read_text(encoding="utf-8"))
    root = (cfg_path.parent / cfg["siteDir"]).resolve()
    base = cfg["baseUrl"].rstrip("/") + "/"
    base_path = urlsplit(base).path
    errors, warnings = [], []

    if not root.is_dir():
        print(f"ERRORE: cartella del sito non trovata: {root}")
        return 1

    pages = {}
    for f in sorted(root.rglob("*.html")):
        rel = f.relative_to(root).as_posix()
        if re.fullmatch(r"google[0-9a-f]+\.html", rel):
            continue  # file di verifica Search Console
        p = Page()
        p.feed(f.read_text(encoding="utf-8"))
        pages[rel] = (f, p)

    if "index.html" not in pages:
        errors.append("manca index.html nella radice del sito")
    if "404.html" not in pages:
        warnings.append("manca 404.html")

    indexable = {}
    titles, descriptions = {}, {}
    for rel, (f, p) in pages.items():
        def err(msg, rel=rel):
            errors.append(f"{rel}: {msg}")

        def warn(msg, rel=rel):
            warnings.append(f"{rel}: {msg}")

        noindex = "noindex" in p.metas.get("robots", "").lower()
        is_404 = rel == "404.html"
        if p.redirect:  # pagina di reindirizzamento (§13): non indicizzabile, non in sitemap
            if len(p.canonical) != 1 or not p.canonical[0].startswith("https://"):
                err("redirect senza canonical assoluto verso il nuovo URL")
            if not p.links:
                err("redirect senza link visibile")
            continue
        if not p.lang:
            err("manca <html lang>")
        if not p.title.strip():
            err("manca <title>")
        if "viewport" not in p.metas:
            err("manca meta viewport")
        if p.headings.count(1) != 1:
            err(f"servono esattamente un <h1>, trovati {p.headings.count(1)}")
        for prev, cur in zip(p.headings, p.headings[1:]):
            if cur > prev + 1:
                warn(f"salto di heading h{prev} -> h{cur}")
        dup = sorted({i for i in p.ids if p.ids.count(i) > 1})
        if dup:
            err(f"id duplicati: {', '.join(dup)}")
        for img in p.imgs:
            src = img.get("src", "?")
            if "alt" not in img:
                err(f"img senza alt: {src}")
            if not (img.get("width") and img.get("height")):
                err(f"img senza width/height: {src}")
        for a in p.links:
            if a.get("target") == "_blank" and "noopener" not in a.get("rel", ""):
                warn(f"target=_blank senza rel=noopener: {a.get('href')}")
        for s in p.scripts:
            blocking = not ({"defer", "async"} & set(s)) and s.get("type") != "module"
            if blocking and not s["src"].endswith("theme-init.js"):
                warn(f"script bloccante: {s['src']}")
        for raw in p.jsonld:
            try:
                json.loads(raw)
            except json.JSONDecodeError as e:
                err(f"JSON-LD non valido: {e}")

        # link e asset interni
        here = page_url(base, rel)
        for ref in p.refs:
            if ref.startswith(("#", "mailto:", "tel:", "data:", "javascript:")):
                continue
            target = urlsplit(urljoin(here, ref))
            if target.netloc != urlsplit(base).netloc:
                continue
            if not target.path.startswith(base_path):
                if not urlsplit(ref).netloc:
                    err(f"percorso fuori dal sito (base path {base_path}): {ref}")
                continue
            local = root / unquote(target.path[len(base_path):])
            if local.is_dir():
                local = local / "index.html"
            if not local.is_file():
                err(f"riferimento interno inesistente: {ref}")

        if noindex or is_404:
            continue
        indexable[here] = (rel, p)
        desc = p.metas.get("description", "").strip()
        if not desc:
            err("manca meta description")
        titles.setdefault(p.title.strip(), []).append(rel)
        if desc:
            descriptions.setdefault(desc, []).append(rel)
        if len(p.canonical) != 1:
            err(f"serve un solo canonical, trovati {len(p.canonical)}")
        elif not p.canonical[0].startswith(base):
            err(f"canonical non assoluto o fuori da baseUrl: {p.canonical[0]}")
        elif p.canonical[0] != here:
            warn(f"canonical diverso dall'URL della pagina: {p.canonical[0]}")
        for key in ("og:title", "og:description", "og:url", "og:image", "twitter:card"):
            if not p.metas.get(key):
                warn(f"manca {key}")
        for key in ("og:url", "og:image", "twitter:image"):
            value = p.metas.get(key)
            if value and not value.startswith("https://"):
                err(f"{key} deve essere un URL https assoluto")

    for label, table in (("title", titles), ("description", descriptions)):
        for value, where in table.items():
            if len(where) > 1:
                warnings.append(f"{label} duplicato in: {', '.join(where)}")

    # reciprocità hreflang
    for url, (rel, p) in indexable.items():
        if not p.hreflang:
            continue
        if url not in p.hreflang.values():
            errors.append(f"{rel}: hreflang senza riferimento a se stessa")
        for code, other in p.hreflang.items():
            if other not in indexable:
                errors.append(f"{rel}: hreflang {code} punta a pagina non indicizzabile: {other}")
            elif url not in indexable[other][1].hreflang.values():
                errors.append(f"{rel}: hreflang non reciproco con {other}")

    sitemap = root / "sitemap.xml"
    if not sitemap.is_file():
        errors.append("manca sitemap.xml")
    else:
        try:
            tree = ET.parse(sitemap)
            ns = {"s": "http://www.sitemaps.org/schemas/sitemap/0.9"}
            locs = [(e.text or "").strip() for e in tree.findall("s:url/s:loc", ns)]
            for loc in locs:
                if loc not in indexable:
                    errors.append(f"sitemap.xml: URL senza pagina indicizzabile: {loc}")
            for url in indexable:
                if url not in locs:
                    errors.append(f"sitemap.xml: pagina mancante: {url}")
        except ET.ParseError as e:
            errors.append(f"sitemap.xml non valido: {e}")

    # segnaposto rimasti
    for f in root.rglob("*"):
        if f.suffix.lower() in {".html", ".xml", ".txt", ".json"} and f.is_file():
            found = sorted(set(re.findall(r"\{\{[A-Z0-9_]+\}\}", f.read_text(encoding="utf-8"))))
            if found:
                errors.append(f"{f.relative_to(root).as_posix()}: segnaposto: {', '.join(found)}")

    for w in warnings:
        print(f"AVVISO  {w}")
    for e in errors:
        print(f"ERRORE  {e}")
    print(f"\n{len(pages)} pagine, {len(errors)} errori, {len(warnings)} avvisi")
    return 0 if args.report or not errors else 1


if __name__ == "__main__":
    sys.exit(main())
```

## Allegato C · Automazioni

### C1 · `.github/workflows/pages.yml`

Presuppone sito senza build in `docs/site`. Se cambi cartella, aggiorna `paths`, `path` e `siteDir`. Con un generatore, aggiungi la build prima del controllo e passa lo stesso output al deploy (job unico o artifact). Le versioni principali delle azioni sono quelle rilevate a novembre 2026: ricontrollale nei repository ufficiali quando adotti il file. Con i filtri `paths`, se rendi `check` obbligatorio nelle pull request, rimuovi il filtro di `pull_request`: altrimenti le PR che non toccano il sito restano in attesa.

```yaml
name: Site

on:
  push:
    branches: [main]
    paths: ['docs/site/**', 'site.config.json', 'tools/check_site.py', '.github/workflows/pages.yml']
  pull_request:
    paths: ['docs/site/**', 'site.config.json', 'tools/check_site.py', '.github/workflows/pages.yml']
  workflow_dispatch:

permissions:
  contents: read

jobs:
  check:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v6
      - run: python3 tools/check_site.py

  deploy:
    if: github.event_name != 'pull_request' && github.ref == 'refs/heads/main'
    needs: check
    runs-on: ubuntu-latest
    permissions:
      contents: read
      pages: write
      id-token: write
    concurrency:
      group: pages
      cancel-in-progress: false
    environment:
      name: github-pages
      url: ${{ steps.deployment.outputs.page_url }}
    steps:
      - uses: actions/checkout@v6
      - uses: actions/configure-pages@v6
      - uses: actions/upload-pages-artifact@v5
        with:
          path: docs/site
      - id: deployment
        uses: actions/deploy-pages@v5
```

### C2 · `tools/update_stats.py` (opzionale)

```python
#!/usr/bin/env python3
"""Scrive i contatori direttamente nell'HTML (elementi con data-stat).

Uso: python tools/update_stats.py [--tests N]
"""
import argparse
import json
import re
import subprocess
from pathlib import Path


def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True, text=True).stdout


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tests", type=int, help="numero di test, preso dal tuo test runner")
    args = ap.parse_args()
    cfg = json.loads(Path("site.config.json").read_text(encoding="utf-8"))
    if git("rev-parse", "--is-shallow-repository").strip() == "true":
        raise SystemExit("clone shallow: il conteggio dei commit sarebbe errato")

    site = Path(cfg["siteDir"]).as_posix().rstrip("/") + "/"
    files = [f for f in git("ls-files", "-z").split("\0") if f and not f.startswith(site)]
    ext = tuple(cfg.get("locExtensions", [".ts", ".tsx", ".js", ".py", ".rs", ".kt", ".css", ".html"]))
    loc = sum(
        len(Path(f).read_text(encoding="utf-8", errors="ignore").splitlines())
        for f in files if f.endswith(ext) and Path(f).is_file()
    )
    stats = {"commits": int(git("rev-list", "--count", "HEAD")), "files": len(files), "loc": loc}
    if args.tests is not None:
        stats["tests"] = args.tests

    for page in Path(cfg["siteDir"]).rglob("*.html"):
        old = new = page.read_text(encoding="utf-8")
        for key, value in stats.items():
            new = re.sub(rf'(data-stat="{key}"[^>]*>)[^<]*(<)', rf"\g<1>{value}\g<2>", new)
        if new != old:
            page.write_text(new, encoding="utf-8")
    print(stats)


if __name__ == "__main__":
    main()
```

## Allegato D · Istruzioni per un assistente AI

Da incollare nella richiesta o da richiamare in `AGENTS.md` / file equivalente.

```text
Riferimento: docs/SITE-STANDARD.md. Dati e deroghe: docs/SITE-PROFILE.md, site.config.json.

1. Leggi i tre file e ispeziona il repository.
2. Stabilisci se il sito è nuovo o esistente.
3. Se esiste: esegui solo le fasi 0 e 1 di §13, consegna inventario URL e
   analisi delle lacune, poi FERMATI e attendi approvazione.
4. Se è nuovo: segui §1-§12 e usa gli allegati come base.
5. Non inventare funzionalità, numeri, recensioni, URL o dati legali.
   Elenca le informazioni mancanti e chiedile.
6. Non cambiare URL, stack, dominio, licenza, tracciamento o politica dei
   crawler senza approvazione.
7. Non fare push, deploy o invii a servizi esterni senza autorizzazione.
8. Esegui tools/check_site.py e le prove di §14.
9. Riporta: modifiche, controlli eseguiti con esito, controlli non eseguiti,
   deroghe e rischi residui. Non dichiarare superato ciò che non hai provato.
```

## Allegato E · Modello di `docs/SITE-PROFILE.md`

```markdown
# Profilo del sito

Standard adottato: 2.0.0 · Livello obiettivo: 2 · Ultima revisione: AAAA-MM-GG

## Scheda progetto
(campi di §1)

## Pagine e intenti
| URL | Lingua | Domanda dell'utente | Azione |
|---|---|---|---|

## Crawler AI
Scelta, data, motivazione.

## Terze parti e privacy
| Servizio | Scopo | Dati | Consenso necessario |
|---|---|---|---|

## Analisi delle lacune (siti esistenti)
| ID | Regola | Stato e prova | Esito | Priorità | Intervento | Rischio |
|---|---|---|---|---|---|---|

## Mappa URL (solo se cambiano)
| Vecchio | Nuovo | Metodo | Verificato |
|---|---|---|---|

## Deroghe
| ID | Regola | Motivo | Rischio | Revisione entro |
|---|---|---|---|---|

## SEM (solo se attivo)
(piano di §11.2)
```

---

## Fonti

Consultate il 28 novembre 2026. Le regole di piattaforme e motori cambiano.

1. [Google: specifica robots.txt](https://developers.google.com/search/reference/robots_txt)
2. [Google: favicon nei risultati](https://developers.google.com/search/docs/appearance/favicon-in-search)
3. [Search Engine Roundtable: livelli supportati per nome sito e favicon](https://www.seroundtable.com/google-site-name-favicons-domains-34296.html) (fonte secondaria)
4. [Google: creare e inviare una sitemap](https://developers.google.com/search/docs/crawling-indexing/sitemaps/build-sitemap)
5. [GitHub: limiti di GitHub Pages](https://docs.github.com/en/pages/getting-started-with-github-pages/github-pages-limits)
6. [Google: siti multilingua e multiregionali](https://developers.google.com/search/docs/advanced/crawling/managing-multi-regional-sites)
7. [Google: versioni localizzate e hreflang](https://developers.google.com/search/docs/specialty/international/localized-versions)
8. [Google: dati strutturati per app software](https://developers.google.com/search/docs/appearance/structured-data/software-app)
9. [Search Engine Roundtable: fine dei risultati FAQ](https://www.seroundtable.com/google-drops-faq-rich-results-41298.html) (fonte secondaria)
10. [IndexNow: documentazione](https://www.indexnow.org/documentation)
11. [Google: guida alle funzioni AI di Search](https://developers.google.com/search/docs/fundamentals/ai-optimization-guide), contenuto verificato tramite la [sintesi di Search Engine Journal](https://www.searchenginejournal.com/googles-new-ai-search-guide-calls-aeo-and-geo-still-seo/575026/)
12. [OpenAI: crawler](https://developers.openai.com/api/docs/bots)
13. [Anthropic: crawler e preferenze](https://support.claude.com/en/articles/8896518); per Perplexity: [Search Engine Journal](https://www.searchenginejournal.com/anthropic-claude-bots-robots-txt-ai-decisions/568253/) (fonte secondaria)
14. Garante per la protezione dei dati personali, *Linee guida cookie e altri strumenti di tracciamento*, 10 giugno 2021 ([sintesi Deloitte](https://www.deloitte.com/content/dam/Deloitte/it/Documents/legal/DeloitteLegal-BreakingNews-Cookies24.01.2022.pdf))
15. [Google: reindirizzamenti](https://developers.google.com/search/docs/crawling-indexing/301-redirects)
16. [Search Engine Roundtable: Google-Extended non influisce su Search](https://www.seroundtable.com/google-extended-seo-36865.html) (fonte secondaria)
17. [Google: elenco dei crawler comuni](https://developers.google.com/crawling/docs/crawlers-fetchers/google-common-crawlers)

Altri riferimenti: [Core Web Vitals](https://web.dev/articles/vitals) · [WCAG 2.2](https://www.w3.org/TR/WCAG22/) · [Proposta llms.txt](https://llmstxt.org/)

## Registro versioni

| Versione | Data | Modifiche |
|---|---|---|
| 2.0.0 | 2026-11-28 | Guida resa neutra e riusabile; livelli di conformità; vincoli di hosting; HTML completo senza JS; un URL per lingua; SEO, AI, privacy e SEM rivisti; percorso per siti esistenti; controllo automatico e CI |
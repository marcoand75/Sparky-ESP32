# La faccia: il firmware e la pagina, a confronto

La pagina del robot disegna il viso in JavaScript (`src/web/assets/face/face.js`) e deve
mostrare **la stessa faccia del vetro**. Questo strumento lo verifica invece di sperarlo:
compila il vero renderer del firmware su Windows, ne salva il fotogramma in un BMP e lo
mette accanto a quello che disegna la pagina, pixel per pixel.

Non fa parte del firmware: è uno strumento di misura.

## Costruire

Serve Visual Studio con i tool C++ (`cl.exe`). Lo script trova la suite da solo.

```powershell
.\build.ps1                 # -> host_face.exe
.\build.ps1 -Run Normal     # costruisce e disegna "Normal"
```

Il programma usa il codice del firmware così com'è: `core/Canvas.cpp`,
`face/FaceRenderer.cpp`, `face/Decor.cpp`, `face/Expressions.cpp`,
`face/ExpressionGraph.cpp`, `face/FaceEngine.cpp`. Due soli pezzi sono finti, e solo
perché sul PC non esistono:

- `stub/esp_heap_caps.h`: sul robot i buffer grandi stanno in PSRAM, qui sono `malloc`;
- gli atti (`Acts::`): servono alla recitazione, non a disegnare un viso fermo.

## Usare

```powershell
.\host_face.exe dump exprs.json          # la tabella delle espressioni, come la serve /api/face/exprs
.\host_face.exe Happy face-happy.bmp     # un'espressione, fotogramma a t = 0

py -3 serve.py                           # http://127.0.0.1:8124/?expr=Happy
```

La pagina di confronto mostra il fotogramma del firmware, quello della pagina e la
differenza (×4), più un ingrandimento ×3 della zona del viso. Sotto c'è la misura:
differenza media su 255, percentuale di pixel con scarto maggiore di 24, pixel accesi.

`?t=0.7` confronta un istante diverso (il soffio, il battito, la rotazione della spirale).

## Il confronto del 18/11/2026

Tutte e 56 le espressioni della tabella, a t = 0, contro il BMP del firmware:

| espressione | differenza media /255 | pixel con scarto > 24 |
|---|---|---|
| Normal | 0,78 | 0,00% |
| Curious | 0,74 | 0,00% |
| Focused | 0,64 | 0,02% |
| Squint | 0,52 | 0,00% |
| Happy | 0,64 | 0,03% |
| Love | 0,31 | 0,02% |
| Dizzy | 0,56 | 0,05% |
| Angry | 0,59 | 0,00% |
| Surprised | 1,54 | 0,30% |
| Sad | 0,46 | 0,00% |
| Sleepy | 0,50 | 0,00% |
| Wink | 0,60 | 0,08% |
| Singing | 0,60 | 0,10% |
| Crosseyed | 0,84 | 0,03% |
| Hypno | 0,78 | 0,14% |
| Starstruck | 0,26 | 0,08% |

Le differenze che restano sono la sfumatura ai bordi e la quantizzazione a 565 del
pannello: i due rasterizzatori antialias non sono lo stesso codice. Forme, palpebre,
pupilla, bocca, alone e decorazioni sono gli stessi numeri.

Il giro completo si ripete così:

```powershell
foreach ($n in @('Normal','Curious','Happy','Love','Dizzy','Hypno')) {
  .\host_face.exe $n ("face-" + $n.ToLower() + ".bmp") 0
}
# poi apri http://127.0.0.1:8124/?expr=<nome> per ognuna
```
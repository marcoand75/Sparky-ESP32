# Strumenti

Quattro script Python, senza dipendenze oltre la standard library. Vanno lanciati con
l'interprete di PlatformIO (`C:\Users\marco\.platformio\penv\Scripts\python.exe`): `python` non
è nel PATH di PowerShell.

| Script | Cosa fa |
|---|---|
| `boot_test.py <n> <secs>` | n reset, n finestre di log: cerca `robot ready` e `panic`; esito `n/n boots clean` |
| `serial_log.py log <secs>` | N secondi di log (senza reset) |
| `serial_log.py reset <secs>` | reset + N secondi di log |
| `serial_log.py send "<cmd>" <secs>` | un comando alla console, poi N secondi di log |
| `shot.py <app> <nome>` | apre l'app, cattura `/api/screen.bmp`, stampa la mappa ASCII, le bande, le statistiche; salva il BMP in `out/` |
| `shot.py -raw <nome>` | solo cattura (per la faccia, che non è un'app) |
| `shot.py -lum <nome>` | mappa di luminanza (per le foto) |
| `api_sweep.py <ip>` | tutte le route di lettura + le 8 app: `N ok, M not ok` |

## Uso tipico

```powershell
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\boot_test.py 5 10
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\shot.py launcher launcher
& "C:\Users\marco\.platformio\penv\Scripts\python.exe" E:\PWA\AIesp32\tools\api_sweep.py 192.168.100.59
```

## Note

- **Le gesture sono in face unit**: `shot.py` apre le app, ma per toccare un punto del vetro
  serve `POST /api/input/tap?x=&y=` in FU (non in pixel).
- I BMP sono grandi (494 KB): `out/` è gitignorato.
- `boot_test.py` usa un timeout di `secs` per finestra: un boot lento (SD grande) può dare
  `ready=False` senza panic — si riprova con più secondi.
- `serial_log.py` apre la porta a 115200 e **non** azzera DTR/RTS: attaccare il monitor non
  resetta la scheda (con `Serial.setTxTimeoutMs(0)` il frame non rallenta).
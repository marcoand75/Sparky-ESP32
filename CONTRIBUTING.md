# Contributing / Contribuzione

Grazie per il tempo che dedichi a **Sparky-ESP32**!
Thanks for taking the time to contribute to **Sparky-ESP32**!

Il progetto mantiene documentazione e interfacce **bilingui (IT / EN)** sia sul
display AMOLED del robot sia nella Web UI e nel sito di progetto (`site/`).

---

## IT

### Ambiente consigliato

- **Firmware ESP32-S3:** PlatformIO (`pio run -e sparky_amoled` in `sparky-amoled/`).
- **Web UI (`sparky-amoled/src/web/assets/`):** Node.js 20/22 per controlli sintassi
  (`node --check`). Gli asset sono compressi automaticamente in PROGMEM da
  `extra_script.py` durante la build PlatformIO (nessun build step npm richiesto).
- **Sito di progetto (`site/`):** Python 3.12+ standard library per `tools/check_site.py`.
- **Emulatore desktop (`sparky-amoled/emulator/`):** MinGW-w64 (`g++`, `mingw32-make`)
  + `raylib` 6.2 tramite `sparky-amoled/tools/emu_build.ps1`.

### Controlli prima di una Pull Request

```powershell
cd sparky-amoled
pio run -e sparky_amoled
cd ..
node tests/test_web_assets.mjs
py tests/test_repo_consistency.py
py tools/check_site.py --config site.config.json
```

Linee guida essenziali:

- **Memoria interna ESP32-S3:** rispetta il budget SRAM interna (~320 KB totale,
  almeno ~40 KB liberi con Wi-Fi + face loop); alloca buffer grandi in PSRAM (`ps_malloc`).
- **Vetro AMOLED I18n (`src/core/I18n.h`):** aggiungi ogni nuova etichetta sia in
  `lang/it.cpp` sia in `lang/en.cpp` usando solo caratteri ASCII (font bitmap 5x5).
- **Web UI I18n (`src/web/assets/i18n.js` e `radar/index.html`):** mantieni la parità IT/EN.
- **Sicurezza e pulizia diff:** MAI committare `secrets.h`, credenziali Wi-Fi, chiavi
  Gemini, IP privati reali o ROM commerciali in `temp/` / `emulator/sdcard/`.

### Stile commit

Conventional Commits (es. `feat(radar): ...`, `fix(ui): ...`, `docs(api): ...`),
uno per modifica logica.

### Rilasci

Versioning SemVer tramite [`VERSION`](VERSION) e [`CHANGELOG.md`](CHANGELOG.md). Vedi
[`docs/RELEASE.md`](docs/RELEASE.md).

---

## EN

### Recommended environment

- **ESP32-S3 Firmware:** PlatformIO (`pio run -e sparky_amoled` inside `sparky-amoled/`).
- **Web UI (`sparky-amoled/src/web/assets/`):** Node.js 20/22 (`node --check`). Assets are
  gzipped at build time into `WebAssets.h` by `extra_script.py` with zero npm dependencies.
- **Project Website (`site/`):** Python 3.12+ standard library for `tools/check_site.py`.
- **Desktop Emulator (`sparky-amoled/emulator/`):** MinGW-w64 + raylib 6.2 via
  `sparky-amoled/tools/emu_build.ps1`.

### Pre-PR checklist

- Firmware builds with zero errors (`pio run -e sparky_amoled`).
- Offline tests (`node tests/test_web_assets.mjs`, `py tests/test_repo_consistency.py`)
  and `py tools/check_site.py --config site.config.json` pass with 0 errors and 0 warnings.
- No secrets, real Wi-Fi credentials, personal local paths, private LAN captures or ROMs.
- Bilingual parity (IT/EN) across firmware UI, Web UI, READMEs and `site/`.

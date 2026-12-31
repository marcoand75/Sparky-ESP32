# RELEASE.md — Processo di rilascio / Release Process

Versioning **SemVer** (`MAJOR.MINOR.PATCH`). La versione canonica è in
[`VERSION`](../VERSION); `sparky-amoled/extra_script.py` la legge automaticamente a
tempo di compilazione e la espone come `FW_VERSION` via `GET /api/version` insieme
al commit hash `BUILD_VERSION`.

## 1. Preparazione

1. Aggiorna [`VERSION`](../VERSION) e [`CHANGELOG.md`](../CHANGELOG.md).
2. Crea o aggiorna le note di rilascio **bilingui** in
   `docs/RELEASE_NOTES/<versione>.md`.
3. Aggiorna contatori e pagine del sito (`site/`) se necessario:

```powershell
pwsh tools/site_update.ps1
```

4. Esegui tutti i controlli locali:

```powershell
cd sparky-amoled
pio run -e sparky_amoled
cd ..
node tests/test_web_assets.mjs
py tests/test_repo_consistency.py
py tools/check_site.py --config site.config.json
```

## 2. Build pacchetti e checksum locali

```powershell
pwsh tools/build_release.ps1 -BuildEmulator
```

Lo script genera in `dist/` (escluso da git) e aggiorna `release/`:

- `Sparky-ESP32-<v>-firmware-kit.zip` (immagine unificata `-merged.bin`, binari singoli
  `bootloader.bin` / `partitions.bin` / `firmware.bin`, script `flash.bat` / `flash.ps1` /
  `flash.sh`, licenza e attribuzioni)
- `Sparky-ESP32-<v>-esp32s3-merged.bin` (immagine unica flashabile a `0x0`)
- `Sparky-ESP32-<v>-firmware.bin` (immagine applicativa a `0x10000`)
- `Sparky-ESP32-<v>-emulator-win64.zip` (`robot_emu.exe` standalone Windows x64)
- `SHA256SUMS.txt`

## 3. Tag e pubblicazione GitHub

```powershell
$version = (Get-Content VERSION -Raw).Trim()
git add -A
git commit -m "release: v$version"
git tag -a "v$version" -m "Sparky-ESP32 $version"
git push origin main --tags
```

Il push del tag `v*` attiva `.github/workflows/release.yml`:

1. verifica che `VERSION` corrisponda al tag;
2. esegue i test offline e verifica `site/` (`check_site.py`);
3. compila il firmware ESP32-S3 con PlatformIO e genera il Firmware Kit + `merged.bin`;
4. compila l'emulatore Windows x64 (`robot_emu.exe`) con `raylib` 6.2;
5. pubblica la GitHub Release con le note `docs/RELEASE_NOTES/<v>.md` e tutti i binari + `SHA256SUMS.txt`.

> Nota sul dispositivo: con schema partizioni singolo `app0` da 6 MB l'OTA wireless non
> è attivo; gli utenti verificano nuove release direttamente dalla Web UI (scheda
> **Informazioni → Aggiornamenti GitHub**) o da `site/download.html` ed eseguono il
> flash USB.

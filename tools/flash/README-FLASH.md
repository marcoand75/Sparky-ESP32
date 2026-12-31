# Sparky-ESP32 — USB Flash Guide / Guida Flash USB

> Nota: lo schema partizioni singolo `app0` (6 MB) non usa partizioni OTA wireless.
> Gli aggiornamenti firmware si caricano via USB-C con questi script o PlatformIO.
> Single-slot `app0` (6 MB) disables wireless OTA; update over USB-C using these scripts or PlatformIO.

## Windows (PowerShell o CMD / Doppio click)

1. Collega Sparky al PC tramite porta USB-C.
2. Esegui `flash.bat` (oppure `pwsh -ExecutionPolicy Bypass -File flash.ps1`).
3. Lo script rileva automaticamente l'immagine `-merged.bin` (`0x0`) oppure i singoli
   `bootloader.bin` (`0x0`), `partitions.bin` (`0x8000`) e `firmware.bin` (`0x10000`).

Per specificare la porta o aggiornare solo l'app mantenendo NVS/dati:

```powershell
.\flash.ps1 -Port COM3
.\flash.ps1 -Port COM3 -AppOnly
```

## Linux / macOS

```bash
chmod +x flash.sh
./flash.sh /dev/ttyACM0
```

## Verifica integrità (SHA-256)

Controlla `SHA256SUMS.txt` nella release GitHub:

```powershell
Get-FileHash Sparky-ESP32-*-firmware-kit.zip -Algorithm SHA256
```

- Autore / Author: **Marco Andreacchio** ([@marcoand75](https://github.com/marcoand75))
- Repository: <https://github.com/marcoand75/Sparky-ESP32>
- Sito / Docs: <https://marcoand75.github.io/Sparky-ESP32/>

# Documentazione

Indice della documentazione del progetto. La sintesi per chi arriva è nel
[README](../README.md).

| # | Documento | Cosa contiene |
|---|---|---|
| 1 | [Architettura](1-Architettura.md) | modello, contratto App, loop, task, RAM, pannello, risparmio, notificatore, lingue |
| 2 | [Hardware](2-Hardware.md) | scheda, pin, PMU, IMU, touch, codec, schermo |
| 3 | [Compilazione e flash](3-Compilazione-e-flash.md) | PlatformIO, env, partizioni, console seriale |
| 4 | [Standard di sviluppo](4-Standard-di-sviluppo.md) | regole del codice, errori da non ripetere |
| 5 | [API HTTP](5-API-HTTP.md) | tutti gli endpoint, esempi, notifiche, Wi-Fi |
| 6 | [Rete](6-Rete.md) | Wi-Fi, radio spenta, BLE, stream |
| 7 | [Testing](7-Testing.md) | procedure di verifica sul device |
| 8 | [Limiti e lavoro aperto](8-Limiti-e-aperto.md) | limiti strutturali, OTA, scelte |
| 9 | [Lingua](9-Lingua.md) | notificatore multilingua, vetro e web |

## Rilascio

- Versione: file [`VERSION`](../VERSION) (semver); il firmware la espone in
  `/api/info` come `fw`, con `build` = hash del commit.
- Artefatti: `firmware.bin` in `.pio/build/sparky_amoled/` (non tracciato).
- OTA: non attivo con la tabella partizioni attuale (un solo slot app); vedi
  [8-Limiti](8-Limiti-e-aperto.md#ota) e `partitions_ota.csv` come esempio.
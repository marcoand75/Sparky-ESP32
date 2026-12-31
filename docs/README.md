# Documentazione

Indice della documentazione del progetto. La sintesi per chi arriva è nel
[README](../README.md).

| # | Documento | Cosa contiene |
|---|---|---|
| 1 | [Architettura](1-Architettura.md) | modello, contratto App, loop, task, RAM, pannello, risparmio, notificatore, lingue, CSI Radar |
| 2 | [Hardware](2-Hardware.md) | scheda, pin, PMU, IMU, touch, codec, schermo |
| 3 | [Compilazione e flash](3-Compilazione-e-flash.md) | PlatformIO, env, partizioni, console seriale, Release Kit e emulatore |
| 4 | [Standard di sviluppo](4-Standard-di-sviluppo.md) | regole del codice, errori da non ripetere |
| 5 | [API HTTP](5-API-HTTP.md) | tutti gli endpoint, /radar, WebSocket :81, notifiche, Wi-Fi |
| 6 | [Rete](6-Rete.md) | Wi-Fi, radio spenta, BLE, stream |
| 7 | [Testing](7-Testing.md) | procedure di verifica sul device e suite offline |
| 8 | [Limiti e lavoro aperto](8-Limiti-e-aperto.md) | limiti strutturali, OTA, scelte |
| 9 | [Lingua](9-Lingua.md) | notificatore multilingua, vetro, Web UI e CSI Radar |
| 10 | [La sintesi vocale locale](10-Sintesi-vocale-locale.md) | il server vocale self-hosted (anche su Android), la catena voce senza cloud e senza costi |
| 11 | [Sparky-CSI Radar Spec](sparky_csi_radar_spec.md) | rilevamento RF multi-piano Wi-Fi CSI, DSP respiro e architettura PSRAM |
| 12 | [Processo di rilascio](RELEASE.md) | SemVer, build pacchetti, checksum, tag e workflow GitHub |

## Progetti collegati

La catena voce (LLM, STT, TTS) del robot è servita da un server esterno: il firmware
chiama endpoint REST e non contiene modelli. Per un percorso **self-hosted, offline e senza
servizi a pagamento** la scelta documentata è
[AiLocalVoiceServer](https://github.com/marcoand75/AiLocalVoiceServer) (C#/.NET 10, API
OpenAI-compatible e Voicebox-compatible, app Android nativa): come metterlo in funzione,
come puntare il robot a `http://<ip>:17500` e come verificarlo è in
[10-Sintesi-vocale-locale.md](10-Sintesi-vocale-locale.md).

## Rilascio

- Versione: file [`VERSION`](../VERSION) (SemVer, attualmente `1.2.0`); il firmware la espone
  in `GET /api/version` (`version`, `build`) e in `/api/info` (`fw`, `build`).
- Artefatti: `pwsh tools/build_release.ps1` genera in `dist/` e `release/` l'immagine unica
  `-merged.bin`, il Firmware Kit con script `flash.*`, il pacchetto emulatore Windows e `SHA256SUMS.txt`.
- OTA: non attivo con la tabella partizioni attuale (`partitions.csv`, singolo slot app da 6 MB); vedi
  [8-Limiti](8-Limiti-e-aperto.md#ota) e [RELEASE.md](RELEASE.md). La Web UI controlla comunque le
  nuove release su GitHub nella scheda **Informazioni → Aggiornamenti GitHub**.
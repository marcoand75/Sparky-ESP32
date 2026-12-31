# Security Policy / Politica di sicurezza

## Segnalare una vulnerabilità / Reporting a vulnerability

**Non aprire una issue pubblica per un problema di sicurezza.**
**Do not open a public issue for a security vulnerability.**

Usa la segnalazione privata GitHub (**Security → Report a vulnerability**) su
<https://github.com/marcoand75/Sparky-ESP32/security/advisories/new>, oppure contatta il
manutentore (`marcoand75@gmail.com`) indicando componente interessato, passi per
riprodurre, impatto e hash/versione firmware.

## Modello di sicurezza del dispositivo / Device security model

- **Rete locale:** Sparky-ESP32 è progettato per **LAN domestica privata** o AP
  dedicato di prima configurazione. Il server HTTP (:80) e il WebSocket CSI Radar
  (:81) **non usano TLS né autenticazione**: non esporre mai la porta del robot
  direttamente su Internet (port forwarding).
- **Credenziali Wi-Fi e chiavi API:** le password Wi-Fi salvate (`/wifi.json`) e
  l'API Key Gemini/OpenAI restano sul device e vengono redatte (`hasPassword`) nelle
  risposte JSON di sola lettura (`Config::toJson(..., includeSecrets=false)`).
- **File `secrets.h`:** opzionale per sviluppo locale, rigorosamente escluso da git e
  mai distribuito in binari pubblici senza consenso.
- **Integrità binari di rilascio:** ogni release ufficiale pubblica `SHA256SUMS.txt`
  per verificare firmware e pacchetto emulatore prima del flash USB.

## Versioni supportate / Supported versions

Solo l'ultima release (`VERSION`) riceve correzioni di sicurezza.

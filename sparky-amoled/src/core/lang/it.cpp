// Italiano: tutte le parole del vetro. L'ordine è quello di `Str` (core/I18n.h).
//
// Il font del vetro è un bitmap ASCII 5x5: niente accenti ("Luminosita", "Attivita").
// I valori con numeri tengono il segnaposto identico nelle altre lingue ("%d min").
// Per aggiungere una parola: una riga in Str, una qui e una nel file dell'altra lingua;
// se una tabella non ha lo stesso numero di voci il firmware non compila.
#include "../I18n.h"
#include "Tables.h"  // the extern declaration: without it a const table has internal linkage

const char *const kLanIT[] = {
    // ---- impostazioni: sezioni ----------------------------------------------------
    "Audio",
    "Assistente",
    "Rete",
    "Sistema",
    "Statusbar",
    // ---- impostazioni: righe ------------------------------------------------------
    "Volume",
    "Luminosita",
    "Suoni",
    "Fine dialogo",
    "PTT max",
    "Voce",
    "Hi ESP",
    "Autonomo",
    "Reazioni audio",
    "IMU",
    "Wi-Fi",
    "Risparmio",
    "Schermo off",
    "CSV log (SD)",
    "BLE",
    "Eco 15fps",
    "WiFi sleep",
    "WiFi off",
    "Notifiche",
    "Voce notifiche",
    "Pila",
    "Rete",
    "Attivita",
    "Risparmio",
    "Mic home",
    "Lingua",
    // ---- valori -------------------------------------------------------------------
    "si",
    "no",
    "on",
    "off",
    "mai",
    // ---- titoli e piede di pagina -------------------------------------------------
    "IMPOSTAZIONI",
    "tap: cambia",
    "Italiano",
    "English",
    // ---- nomi delle app -----------------------------------------------------------
    "Informazioni",
    "Impostazioni",
    "Assistente AI",
    "MP3 player",
    "Foto",
    "Verifica globale",
    "App",
    "Wi-Fi",
    "News",
    "Camera",
    "Game Boy",
    "Strumenti di rete",
    "BLE Scanner",
    "CSI Radar",
};

static_assert(sizeof(kLanIT) / sizeof(kLanIT[0]) == (size_t)Str::COUNT,
              "kLanIT: manca o avanza una voce rispetto a Str");

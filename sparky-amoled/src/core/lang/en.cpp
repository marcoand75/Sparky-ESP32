// English: every word of the glass. The order is the one of `Str` (core/I18n.h).
//
// The glass font is a 5x5 ASCII bitmap, so no accents are needed here. Entries with
// numbers keep the same placeholder as the other languages ("%d min"). To add a word:
// one row in Str, one here and one in the other language's file; a table of a different
// length does not compile.
#include "../I18n.h"
#include "Tables.h"  // the extern declaration: without it a const table has internal linkage

const char *const kLanEN[] = {
    // ---- settings: sections -------------------------------------------------------
    "Audio",
    "Assistant",
    "Network",
    "System",
    "Status bar",
    // ---- settings: rows -----------------------------------------------------------
    "Volume",
    "Brightness",
    "Sounds",
    "Talk end",
    "PTT max",
    "Voice",
    "Hi ESP",
    "Autonomous",
    "Audio reactions",
    "IMU",
    "Wi-Fi",
    "Low power",
    "Screen off",
    "CSV log (SD)",
    "BLE",
    "Eco 15fps",
    "WiFi sleep",
    "WiFi off",
    "Notifications",
    "Notification voice",
    "Battery",
    "Network",
    "Activity",
    "Low power",
    "Mic home",
    "Language",
    // ---- values -------------------------------------------------------------------
    "yes",
    "no",
    "on",
    "off",
    "never",
    // ---- chrome -------------------------------------------------------------------
    "SETTINGS",
    "tap: change",
    "Italiano",
    "English",
    // ---- app names ----------------------------------------------------------------
    "Information",
    "Settings",
    "AI assistant",
    "MP3 player",
    "Photos",
    "Global check",
    "Apps",
    "Wi-Fi",
    "News",
    "Camera",
    "Game Boy",
    "Network tools",
    "BLE Scanner",
    "CSI Radar",
};

static_assert(sizeof(kLanEN) / sizeof(kLanEN[0]) == (size_t)Str::COUNT,
              "kLanEN: one entry missing or extra compared to Str");

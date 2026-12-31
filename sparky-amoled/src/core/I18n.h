// The words the glass shows, in one place.
//
// WHY THIS SHAPE (and not gettext / JSON on the SD)
// The firmware has ~60 KB of internal heap and the face is drawn every frame: a
// translation system must not touch the heap. So the strings are plain `const char*`
// tables: ESP32 maps .rodata (flash) with XIP, reading a table costs nothing in RAM,
// a lookup is one branch plus one array index. No String, no map, no allocation, no
// fragmentation. A new language is one more table and one more enum value: the EN table
// is the fallback, and a missing entry is a compile-time error (different table sizes
// fail the static_assert in I18n.cpp).
//
// Keys are enums, not strings: a typo is a compile error and there is no O(n) search
// per label drawn. Values that contain numbers keep a format string in the table
// ("%d min") so the placeholder stays identical across languages.
//
// Font note: the glass font is a 5x5 ASCII bitmap, so Italian strings are written
// without accents ("Luminosita", "Attivita"). The web page has real UTF-8.
#ifndef CORE_I18N_H
#define CORE_I18N_H

#include <stddef.h>
#include <stdint.h>

#include "../app/AppId.h"

// The languages, in the same order as Settings.lang (persisted as an index).
enum class Lang : uint8_t { IT = 0, EN = 1, COUNT = 2 };

enum class Str : uint16_t {
  // ---- settings: section titles -------------------------------------------------
  SEC_AUDIO,
  SEC_ASSISTANT,
  SEC_NET,
  SEC_SYSTEM,
  SEC_STATUSBAR,
  // ---- settings: rows ------------------------------------------------------------
  SET_VOLUME,
  SET_BRIGHT,
  SET_SOUNDS,
  SET_TALK_END,
  SET_PTT_MAX,
  SET_VOICE,
  SET_WAKE,
  SET_AUTO,
  SET_AUDIO,
  SET_IMU,
  SET_WIFI,
  SET_DIM,
  SET_OFF,
  SET_CSV,
  SET_BLE,
  SET_ECO,
  SET_WIFI_SLEEP,
  SET_WIFI_OFF,
  SET_NOTIFY,
  SET_NOTIFY_TTS,
  SET_ST_BATT,
  SET_ST_NET,
  SET_ST_ACT,
  SET_ST_PWR,
  SET_MIC_HOME,
  SET_LANG,
  // ---- values (short, so the value column never truncates) ----------------------
  YES,
  NO,
  ON,
  OFF,
  NEVER,
  // ---- page chrome ---------------------------------------------------------------
  TITLE_SETTINGS,
  FOOTER_TAP,
  LANG_IT,  // the language names stay in their own language, as everywhere
  LANG_EN,
  // ---- the app names (launcher, /api/apps, the web rail) ------------------------
  APP_INFO,
  APP_SETTINGS,
  APP_ASSISTANT,
  APP_MUSIC,
  APP_GALLERY,
  APP_DIAG,
  APP_LAUNCHER,
  APP_WIFI,
  APP_NEWS,
  APP_STREAM,
  APP_GBC,
  APP_BRUCE,
  APP_BLE,
  APP_RADAR,
  TITLE_INFO,
  TITLE_DIAG,
  TITLE_NET_TOOLS,
  TITLE_BLE_SRV,
  INFO_CHARGING,
  INFO_BATTERY,
  INFO_FREE_RAM,
  INFO_UPTIME,
  ABSENT,
  NOT_MOUNTED,
  WAITING,
  UNREAD,
  DIAG_OUT,
  DIAG_MIC,
  DIAG_BATT,
  DIAG_TEMP,
  DIAG_CLOCK,
  DIAG_BLOCK,
  FOOT_OPEN,
  FOOT_BACK,
  BLE_SERVICES,
  BLE_SCAN,
  BLE_OK_ACTIVATE,
  NET_ACTIVE,
  RAD_CALIB_BTN,
  RAD_BREATH_FMT,
  RAD_WEB_DASH,
  RAD_SPARKY_POS,
  RAD_SENS_LBL,
  RAD_SENS_LOW,
  RAD_SENS_MED,
  RAD_SENS_HIGH,
  RAD_SEC_PING,
  RAD_BACK,
  COUNT
};

extern Lang gLang;

// From Settings.lang (index). Clamped; safe to call every frame.
void langSet(uint8_t index);
uint8_t langIndex();

// The string for `s` in the current language. Never null.
const char *T(Str s);

// The name of an app in the current language.
const char *appTitle(AppId id);

#endif

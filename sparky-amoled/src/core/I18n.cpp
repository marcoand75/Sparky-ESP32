// The mechanism, not the words: the words are in lang/<code>.cpp, one file per language.
//
// Nothing here allocates. The tables are `const char *const` arrays in .rodata: the
// ESP32 executes in place from flash, so N languages cost flash and zero RAM -- which
// matters on a board that draws the face every frame with ~60 KB of internal heap.
#include "I18n.h"

#include "lang/Tables.h"

Lang gLang = Lang::IT;

namespace {

// In the order of Lang. Adding a language: one table file, one extern in Tables.h and
// one entry here; the static_assert below catches a forgotten entry.
const char *const *const kTables[(int)Lang::COUNT] = {kLanIT, kLanEN};

static_assert(sizeof(kTables) / sizeof(kTables[0]) == (size_t)Lang::COUNT,
              "kTables: one table per language, in the order of Lang");

// AppId -> key. A new app with no name is a compile error here (the array is sized on
// APP_COUNT, which lives in AppId.h).
const Str kAppStr[(int)AppId::APP_COUNT] = {
    Str::APP_INFO,       // APP_FACE (never drawn, but the slot exists)
    Str::APP_INFO,       // APP_INFO
    Str::APP_SETTINGS,   // APP_SETTINGS
    Str::APP_ASSISTANT,  // APP_ASSISTANT
    Str::APP_MUSIC,      // APP_MUSIC
    Str::APP_GALLERY,    // APP_GALLERY
    Str::APP_DIAG,       // APP_DIAGNOSTICS
    Str::APP_LAUNCHER,   // APP_LAUNCHER
    Str::APP_WIFI,       // APP_WIFI
    Str::APP_NEWS,       // APP_NEWS
    Str::APP_STREAM,     // APP_STREAM
    Str::APP_GBC,        // APP_GBC
    Str::APP_BRUCE,      // APP_BRUCE_MENU
    Str::APP_BLE,        // APP_BLE_SCANNER
    Str::APP_RADAR,      // APP_CSI_RADAR
};

}  // namespace

void langSet(uint8_t index) {
  if (index >= (uint8_t)Lang::COUNT) index = 0;
  gLang = (Lang)index;
}

uint8_t langIndex() { return (uint8_t)gLang; }

const char *T(Str s) {
  const size_t i = (size_t)s;
  if (i >= (size_t)Str::COUNT) return "";
  return kTables[(int)gLang][i];
}

const char *appTitle(AppId id) {
  const int i = (int)id;
  if (i < 0 || i >= (int)AppId::APP_COUNT) return "";
  return T(kAppStr[i]);
}

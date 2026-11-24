#include "InputMap.h"

#include <string.h>

namespace InputMap {
namespace {

// One row of the table: the key, its canonical name and the spellings the web API
// accepts (the first one is the canonical). The table is the only place where a key is
// named, so the console, the API and the shell cannot disagree.
struct Row {
  AppKey key;
  const char *name;
  const char *aliases;  // '|' separated, lower case
  Meaning meaning;
};

const Row kRows[] = {
    {KEY_LEFT, "left", "prev|previous|less|vol-", InputMap::Meaning::PREV},
    {KEY_UP, "up", "up|vol-|dec|decrease", InputMap::Meaning::PREV},
    {KEY_OK, "ok", "ok|confirm|play|pause|toggle", InputMap::Meaning::CONFIRM},
    {KEY_RIGHT, "right", "next|more|vol+", InputMap::Meaning::NEXT},
    {KEY_DOWN, "down", "down|vol+|inc|increase", InputMap::Meaning::NEXT},
    {KEY_BACK, "back", "back|home", InputMap::Meaning::HOME},
};

const int kRowCount = (int)(sizeof(kRows) / sizeof(kRows[0]));

// Case-insensitive, and it ignores '-' and '_' so "vol-" and "vol" are the same thing
// only where they are declared to be: the comparison is exact after lowering.
bool sameName(const char *a, const char *b) {
  while (*a && *b) {
    char ca = *a, cb = *b;
    if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
    if (ca != cb) return false;
    a++;
    b++;
  }
  return !*a && !*b;
}

}  // namespace

Meaning meaning(AppKey k) {
  for (int i = 0; i < kRowCount; i++)
    if (kRows[i].key == k) return kRows[i].meaning;
  return Meaning::APP;
}

const char *name(AppKey k) {
  for (int i = 0; i < kRowCount; i++)
    if (kRows[i].key == k) return kRows[i].name;
  return k == KEY_NONE ? "none" : "?";
}

AppKey fromName(const char *s) {
  if (!s || !*s) return KEY_NONE;
  for (int i = 0; i < kRowCount; i++) {
    if (sameName(s, kRows[i].name)) return kRows[i].key;
    // the aliases, one by one (the list is short: a linear scan with strtok-free
    // splitting keeps this header-only and avoids a static buffer)
    const char *p = kRows[i].aliases;
    while (*p) {
      const char *e = p;
      while (*e && *e != '|') e++;
      size_t n = (size_t)(e - p);
      char buf[12];
      if (n > 0 && n < sizeof(buf)) {
        memcpy(buf, p, n);
        buf[n] = 0;
        if (sameName(s, buf)) return kRows[i].key;
      }
      p = (*e == '|') ? e + 1 : e;
    }
  }
  return KEY_NONE;
}

const char *name(Meaning m) {
  switch (m) {
    case Meaning::PREV: return "prev";
    case Meaning::NEXT: return "next";
    case Meaning::CONFIRM: return "ok";
    case Meaning::HOME: return "back";
    default: return "app";
  }
}

}  // namespace InputMap
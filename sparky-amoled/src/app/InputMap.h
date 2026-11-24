// The key standard, as data.
//
// WHY THIS EXISTS
// The meaning of a key was written twice: once as an if/else chain in the shell (what
// happens when the app ignores it) and once as an if/else chain in the web API (which
// verb is which key). Two spellings of one rule drift apart, and the second one was
// already a translation of the first.
//
// Here the rule is one table: a key has a meaning (previous, next, confirm, home) and a
// name ("left", "ok", ...). The shell uses the meaning to apply its defaults, the web
// API uses the name to accept a command, the console uses both. An app that wants a key
// to mean something else just returns false from onKey and implements the rest itself.
#ifndef APP_INPUTMAP_H
#define APP_INPUTMAP_H

#include "App.h"

namespace InputMap {

// What a key means, before the app decides what to do with it.
enum class Meaning : uint8_t {
  APP = 0,  // the key has no default: only the app can answer it
  PREV,     // KEY_LEFT, KEY_UP
  NEXT,     // KEY_RIGHT, KEY_DOWN
  CONFIRM,  // KEY_OK
  HOME      // KEY_BACK
};

// The meaning of a key, from the one table (see the .cpp for the spellings).
Meaning meaning(AppKey k);

// The canonical name ("left".."back"), for the web API and the console.
const char *name(AppKey k);

// The key with this name, or KEY_NONE. Accepted spellings, all lower case:
//   left, prev, previous, up, less, vol-, down, right, next, more, vol+, ok, confirm,
//   play, pause, toggle, back, home
// `steps` is not a key: the API passes it as "arg" (how many steps of PREV/NEXT).
AppKey fromName(const char *s);

const char *name(Meaning m);

}  // namespace InputMap

#endif
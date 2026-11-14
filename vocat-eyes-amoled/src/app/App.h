// The contract every on-glass application implements.
//
// WHY THIS EXISTS
// Before, main.cpp held a 9-way switch for the input and another one for the
// drawing, plus a hand-made "close everything" list. Adding a screen meant editing
// main.cpp in four places, and the rule "one app at a time" was a convention nobody
// enforced: the order in which the screens were closed decided which one won.
//
// Now the shell (main.cpp) owns the frame loop, the input routing, the "back home"
// rule and the order of the draw. An app owns its content and nothing else.
// To add one: write the class, add one row to kApps in main.cpp.
//
// LIFECYCLE
//   onOpen()   allocate what the app needs (buffers, tasks, SD scans). Called after
//              every other app has been closed.
//   onUpdate() read the sensors / poll the services, once per frame.
//   onDraw()   draw the whole page into the canvas.
//   onClose()  RELEASE everything. Called by the shell before switching app, and
//              never skipped.
//
// DRAWING
// The canvas is NOT cleared by the shell: a full clear costs a 320 KB memset and the
// apps already repaint what they cover (UiKit::beginPage or a full-bleed blit). An
// app that does not repaint the whole glass would leave the previous page behind,
// which is why every page starts with UiKit::beginPage.
//
// INPUT
// The shell turns the three glass thirds into KEY_* and hands them over; the app
// returns true when it used the key, so the shell knows whether to apply its own
// defaults. That is what makes the same button do the same thing on every screen.
// KEY_BACK is offered to the app too: a page with a sub-state (a keyboard, a
// slideshow) may want to consume it, and the standard ("a long press is home") applies
// only to the apps that let it through.
// Gestures that are not buttons (a swipe, a drag, a double tap) are read in
// onUpdate from the SensorState the shell already provides: the sensors are the one
// source of truth for "what the finger did".
#ifndef APP_APP_H
#define APP_APP_H

#include <stdint.h>

#include "AppId.h"
#include "../brain/Sensors.h"
#include "../core/Canvas.h"

// The logical keys, derived from the hardware by the shell only.
//
// THE STANDARD (app/InputMap.h turns it into a table the shell and the web read):
//   LEFT  / KEY_UP     previous / less      (glass left third, BOOT side button)
//   RIGHT / KEY_DOWN   next     / more      (glass right third, PWR side button)
//   OK                 confirm  / play-pause (glass centre third)
//   BACK               home                (a long press on either side)
//
// The two axes are the same axis: the side buttons are the keyboard's "previous" and
// "next" for a page whose primary axis is vertical, and "less" and "more" for a page
// whose primary axis is a level (the player's volume, the gallery's zoom). An app that
// has nothing on that axis returns false and the key falls through to the shell.
enum AppKey : uint8_t {
  KEY_NONE = 0,  // no key (the answer of InputMap::fromName for an unknown name)
  KEY_LEFT,      // glass left third: previous item / cursor up / less
  KEY_OK,        // glass centre third: confirm / play-pause
  KEY_RIGHT,     // glass right third: next item / cursor down / more
  KEY_UP,        // side BOOT (short): the same direction as KEY_LEFT
  KEY_DOWN,      // side PWR (short): the same direction as KEY_RIGHT
  KEY_BACK,      // long press on either side: "home" (the shell asks the app first)
  KEY_COUNT
};

struct App {
  // ---- identity (read by the launcher and by the web API) --------------------
  AppId id;
  const char *title;   // "MP3 player": the launcher and the web
  const char *apiPath; // "music": /api/app/music
  uint8_t icon;        // one of the UiKit icons

  // ---- shape of the page -----------------------------------------------------
  bool hidden;       // not listed in the launcher (the Wi-Fi setup)
  bool overFace;     // the face is drawn (and updated) underneath: the info page and
                     // the Wi-Fi setup, which use the face as a backdrop
  bool playerBar;    // the centre glass button is play/pause, not "confirm"
  uint16_t frameMs;  // 0 = the shell's frame; the player and the gallery are slower

  // ---- lifecycle -------------------------------------------------------------
  bool (*isActive)();
  void (*onOpen)();
  void (*onClose)();
  void (*onUpdate)(const SensorState &s, uint32_t nowMs);
  void (*onDraw)(Canvas &c, uint32_t nowMs);

  // ---- input -----------------------------------------------------------------
  // Return true if the key was used (the shell then skips its defaults).
  bool (*onKey)(AppKey key);
};

#endif
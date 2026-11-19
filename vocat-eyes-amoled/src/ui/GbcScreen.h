// "Game Boy (concept)": a playable mock of the GBC app, on the glass only.
//
// WHY THIS EXISTS
// Before writing a single line of an emulator we need to know whether this hardware
// can be played at all: the glass is 368x448 and touch is SINGLE POINT, so a finger on
// the D-pad cannot also press A. This page is a fake game with the real layout (screen
// on top, D-pad bottom-left, A/B bottom-right) and the two side buttons wired to the
// page, so the layout can be tested with the thumbs, not on paper.
//
// Two mappings can be compared at runtime (the "SPEC" / "HYBRID" pill):
//   SPEC   (the requested one)  D-pad + A/B on the glass, BOOT=START, PWR=SELECT.
//                               Faithful, but one finger cannot hold a direction and
//                               press A: the game shows it at once.
//   HYBRID                      D-pad on the glass, BOOT=A, PWR=B, START/SELECT as two
//                               small glass pills. Direction + A is possible, but a
//                               hold longer than 0.5 s is the shell's "home" and closes
//                               the page (that limit is real, not a bug of this page).
//
// A long press on either side button always closes the page: it is the shell's
// standard and this page deliberately does not consume KEY_BACK.
//
// The page is a full-bleed app: no status bar, no bottom button bar. The bar's three
// zones would sit on top of the pad and the A/B buttons, so the shell's keys are
// consumed here and the raw touch point is read from SensorState instead.
#ifndef UI_GBCSCREEN_H
#define UI_GBCSCREEN_H

#include <stdint.h>

#include "../brain/Sensors.h"
#include "../core/Canvas.h"

class GbcScreen {
 public:
  void open();
  void close() { open_ = false; }
  bool active() const { return open_; }
  bool fullBleed() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  // A SHORT press of a side button (the long one is the shell's home). What it means
  // depends on the mapping on the glass: START/SELECT in SPEC, A/B in HYBRID.
  void sideButton(bool boot);

  bool hybrid() const { return hybrid_; }

 private:
  struct In {
    bool up = false, down = false, left = false, right = false;
    bool a = false, b = false, start = false, select = false;
  };

  void tapA(uint32_t now);
  void tapB(uint32_t now);
  void tapStart(uint32_t now);
  void tapSelect(uint32_t now);
  void tapMode(uint32_t now);

  void drawFrame(Canvas &c);
  void drawGame(Canvas &c, uint32_t now);
  void drawPad(Canvas &c, uint32_t now);
  void drawAb(Canvas &c, uint32_t now);
  void drawCenter(Canvas &c, uint32_t now);
  void drawDebug(Canvas &c, uint32_t now);
  void drawPause(Canvas &c);
  In currentInputs(uint32_t now) const;

  bool open_ = false;
  bool hybrid_ = false;  // the alternative mapping (BOOT/PWR = A/B)
  bool debug_ = false;   // SELECT: the input matrix over the game
  bool paused_ = false;  // START
  uint8_t palette_ = 0;  // B cycles the four colours of the fake game

  bool touching_ = false;  // the finger was down on the frame before this one

  In held_;  // what the finger on the glass is holding right now

  uint32_t aFlash_ = 0, bFlash_ = 0, startFlash_ = 0, selectFlash_ = 0, modeFlash_ = 0;

  // The fake game: one sprite in a 160x144 stage, in Game Boy pixels.
  float gx_ = 72.0f, gy_ = 112.0f, vy_ = 0.0f;
  bool airborne_ = false;
  uint32_t lastMs_ = 0;
  float animMs_ = 0.0f;
};

extern GbcScreen gbcScreen;

#endif

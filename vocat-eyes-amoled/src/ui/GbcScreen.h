// Game Boy / Game Boy Color player as a proper App.
//
// Layout (portrait 368×448): the emulated 160×144 LCD is rendered 2× at pixels
// (24,10)..(344,298). Controls sit below the panel. The CST8xx touch controller is
// single-point, so the D-pad (bottom-left) and A/B (bottom-right) share the glass;
// the physical BOOT and PWR side-buttons are wired to START and SELECT respectively
// (short press = event, long press = shell home).
//
// On open the page scans /sdcard for .gb/.gbc files and shows a simple list; tap a
// row or confirm it with the centre-glass button to load it into PSRAM and start
// emulation. A long press on either side-button closes the page as usual.
#ifndef UI_GBCSCREEN_H
#define UI_GBCSCREEN_H

#include <stdint.h>
#include <stddef.h>

#include "../brain/Sensors.h"
#include "../core/Canvas.h"

struct RomEntry {
  char path[80] = {};
  char name[32] = {};
  size_t size = 0;
  uint8_t *data = nullptr;
};

class GbcScreen {
 public:
  void open();
  void close();
  bool active() const { return open_; }
  bool fullBleed() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  // SHORT press of a side button: BOOT -> START, PWR -> SELECT.
  // Long presses are consumed by the shell as KEY_BACK and never reach here.
  void sideButton(bool boot);

  // Navigation helpers for the ROM picker, wired to the glass thirds in main.cpp.
  void navKey(int dir);
  void activateSelection();
  bool browsing() const { return browsing_; }

 private:
  void reset();
  void loadSelected();
  void unloadCurrent();
  void scanRomList();
  static int cmpRom(const void *a, const void *b);

  void drawChassis(Canvas &c);
  void drawPanel(Canvas &c, uint32_t now);
  void drawPad(Canvas &c);
  void drawAb(Canvas &c, uint32_t now);
  void drawHints(Canvas &c, uint32_t now);
  void drawSelector(Canvas &c, uint32_t now);

  struct TouchState {
    bool up = false, down = false, left = false, right = false;
    bool a = false, b = false;
  };
  TouchState sampleTouch(const SensorState &s) const;
  void pushSideButton(bool pressed);

  static constexpr int kMaxRomEntries = 12;
  RomEntry roms_[kMaxRomEntries] = {};
  int romCount_ = 0;
  int selRow_ = 0;
  int scrollOff_ = 0;

  bool open_ = false;
  bool running_ = false;
  bool browsing_ = true;
  uint32_t lastMs_ = 0;
  float animMs_ = 0.0f;

  TouchState held_;
  uint32_t aFlash_ = 0, bFlash_ = 0;
  uint32_t startFlash_ = 0, selectFlash_ = 0;
};

extern GbcScreen gbcScreen;

#endif

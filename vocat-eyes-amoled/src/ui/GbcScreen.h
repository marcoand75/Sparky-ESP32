// Game Boy / Game Boy Color player as a proper App.
//
// Layout (portrait 368x448): emulated 160x144 LCD rendered 2x at pixels
// (24,10)..(344,298). Controls sit below the panel.
//
// Control mapping:
//   BOOT short press = A button
//   PWR  short press = B button
//   Touch START/SEL pills = START / SELECT
//   D-pad (touch, left third) and A/B circles (touch, right side) remain
//   as secondary inputs when physical buttons are not used.
//   LEFT/RIGHT glass thirds navigate the ROM picker; CENTER confirms.
//
// Long press on either side-button closes the page (shell home).
// Save state persists in LittleFS under /sparky/gbc/<title>.sav.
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
  // ---- save-state constants (must be first so arrays below compile) -----------
  static constexpr int kMaxSaveBytes = 32 * 1024;
  static constexpr int kDirtyThreshold = 64;

  void open();
  void close();
  bool active() const { return open_; }
  bool fullBleed() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  // SHORT press of a side button: BOOT -> A, PWR -> B.
  void sideButton(bool boot);

  // Navigation helpers for the ROM picker.
  void navKey(int dir);
  void activateSelection();
  bool browsing() const { return browsing_; }

  // Exposed for Peanut-GB callbacks via gbcActive().
  uint8_t *cartRam_ = nullptr;
  uint8_t cartRamBackup_[kMaxSaveBytes] = {};
  bool cartRamDirty_ = false;
  int dirtyCount_ = 0;
  bool saveScheduled_ = false;

 private:
  void reset();
  void loadSelected();
  void unloadCurrent();
  void scanRomList();
  static int cmpRom(const void *a, const void *b);
  bool tryLoadSave(const char *romName);
  void scheduleSave() { saveScheduled_ = true; }
  void flushSaveIfNeeded();

  // ---- drawing ---------------------------------------------------------------
  void drawChassis(Canvas &c);
  void drawPanel(Canvas &c, uint32_t now);
  void drawPad(Canvas &c);
  void drawAb(Canvas &c, uint32_t now);
  void drawStartSel(Canvas &c, uint32_t now);
  void drawHints(Canvas &c, uint32_t now);
  void drawSelector(Canvas &c, uint32_t now);

  // ---- input -----------------------------------------------------------------
  struct TouchState {
    bool up = false, down = false, left = false, right = false;
    bool a = false, b = false;
  };
  TouchState sampleTouch(const SensorState &s) const;
  void pushSideButton(bool pressed);

  // ---- state -----------------------------------------------------------------
  static constexpr int kMaxRomEntries = 16;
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
GbcScreen *gbcActive();

#endif


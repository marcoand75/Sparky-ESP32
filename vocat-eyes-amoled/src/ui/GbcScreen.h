// Game Boy / Game Boy Color player as a proper App.
//
// Layout (portrait 368x448):
//   [y=8 .. 296]  emulated 160×144 LCD rendered 2× (full-bleed, zero gap below)
//   [y=296]       thin separator line
//   [y=300..324]  START / SEL touch-pills   (right side, above d-pad)
//   [y=284..420]  D-pad cross               (left side, large)
//   [y=432..444]  hint text                 (bottom centre)
//
// Control mapping:
//   Physical BOOT short press = A     (confirm / action in-game)
//   Physical PWR  short press = B     (back / cancel in browsing; map in game)
//   Touch START pill            = START
//   Touch SEL   pill            = SELECT
//   D-pad touch                 = direction keys
//   Long press BOOT/PWR         = close page (shell home)
//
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
  // ---- save-state constants --------------------------------------------------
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
  void backToLibrary();           // save + return to the ROM list (in-game back)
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
  void drawStartSel(Canvas &c, uint32_t now);
  void drawHints(Canvas &c);
  void drawSelector(Canvas &c, uint32_t now);
  void drawLoading(Canvas &c, uint32_t now);

  // ---- input -----------------------------------------------------------------
  struct TouchState {
    bool up = false, down = false, left = false, right = false;
    bool start = false, select = false;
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
  bool loading_ = false;        // ROM is being read from the card
  bool pendingLoad_ = false;    // overlay drawn once before the blocking read
  uint32_t loadStartMs_ = 0;

  uint32_t lastMs_ = 0;
  float animMs_ = 0.0f;
  float emuAccumMs_ = 0.0f;   // real time owed to the emulator (frame catch-up)

  TouchState held_;
  int8_t navDir_ = 0;
  uint32_t navNextMs_ = 0;
  uint32_t aFlash_ = 0, bFlash_ = 0;
  uint32_t startFlash_ = 0, selectFlash_ = 0;
};

extern GbcScreen gbcScreen;
GbcScreen *gbcActive();

#endif






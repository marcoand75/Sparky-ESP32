// Game Boy / Game Boy Color player as a proper App.
//
// Layout (portrait 368x448):
//   [y=0 .. 331]   emulated 160×144 LCD stretched full width (full-bleed)
//                  split into four touch zones:
//                    top-left    = hold 3x speed
//                    top-right   = hold 6x speed
//                    bottom-left = A
//                    bottom-right= B
//   [y=8 .. 66]    START top-left, SELECT top-right, over the emulated screen
//   [y=331]        thin separator line
//   [y=342 .. 444] four-direction D-pad: wide LEFT/RIGHT, stacked UP/DOWN
//
// Control mapping:
//   Physical BOOT short press (<1 s) = A
//   Physical PWR  short press (<1 s) = B
//   Physical BOOT/PWR hold >=1 s    = return to the shell home page
//   Touch START pill                 = game START (immediate)
//   Touch SELECT pill                = game SELECT; hold >=1 s returns to ROM list
//   Touch D-pad                      = direction keys
//   Touch top-left / top-right       = temporary 3x / 6x fast-forward
//   Touch bottom-left / bottom-right = A / B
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

class Player;

class GbcScreen {
 public:
  // ---- save-state constants --------------------------------------------------
  static constexpr int kMaxSaveBytes = 32 * 1024;
  static constexpr int kDirtyThreshold = 64;

  void begin(Player *player);
  void open();
  void close();
  bool active() const { return open_; }
  bool fullBleed() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  // Audio diagnostics: NR52 state and the samples produced by the APU.
  bool apuEnabled() const;
  uint32_t audioFrames() const;
  uint32_t audioNonZeroFrames() const;
  uint32_t audioPeak() const;
  const char *title() const;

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
  void drawGameControls(Canvas &c, uint32_t now);
  void drawPad(Canvas &c);
  void drawStartSel(Canvas &c, uint32_t now);
  void drawSelector(Canvas &c, uint32_t now);
  void drawLoading(Canvas &c, uint32_t now);

  // ---- input -----------------------------------------------------------------
  struct TouchState {
    bool up = false, down = false, left = false, right = false;
    bool start = false, select = false;
    bool speed3 = false, speed6 = false;
    bool a = false, b = false;
  };
  TouchState sampleTouch(const SensorState &s) const;
  void pushSideButton(bool boot);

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
  // Physical BOOT/PWR generate a short A/B pulse. Touch buttons are held in
  // held_ for exactly as long as the finger stays on the glass.
  uint32_t aFlash_ = 0, bFlash_ = 0;
  bool selectHeld_ = false, selectFired_ = false;
  uint32_t selectPressMs_ = 0;
  uint8_t speedMultiplier_ = 1;       // 1x normally, 3x/6x while its zone is held
};

extern GbcScreen gbcScreen;
GbcScreen *gbcActive();

#endif




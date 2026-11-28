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
//   Touch START pill                 = game START (a short pulse)
//   Touch SELECT pill                = game SELECT; hold >=1 s returns to ROM list
//   Touch D-pad                      = direction keys (held while the finger rests)
//   Touch top-left / top-right       = temporary 3x / 6x fast-forward
//   Touch bottom-left / bottom-right = A / B
//
// The web tab and the HTTP API drive the same buttons (pulseButton): a key pressed
// there is a short pulse, because the browser sends a click, not a held finger.
//
// The save state lives in LittleFS. Its name is the name of the ROM file (the same
// key for reading and for writing, so a save is always found again):
//   /sparky/gbc/<rom>.sav      the default
//   /sparky/saves/<rom>.sav    the older place, still read (and written back)
// If the file was found in one of them, the save goes back to the same place.
#ifndef UI_GBCSCREEN_H
#define UI_GBCSCREEN_H

#include <stdint.h>
#include <stddef.h>

#include "../brain/Sensors.h"
#include "../core/Canvas.h"

// The eight buttons of the joypad. The web tab and the HTTP API use the same names.
enum GbcButton : uint8_t {
  GBC_BTN_A = 0,
  GBC_BTN_B,
  GBC_BTN_START,
  GBC_BTN_SELECT,
  GBC_BTN_UP,
  GBC_BTN_DOWN,
  GBC_BTN_LEFT,
  GBC_BTN_RIGHT,
  GBC_BTN_COUNT
};

// What the screen is doing: the web tab shows it, the API answers with it.
enum GbcState : uint8_t { GBC_STATE_LOADING = 0, GBC_STATE_BROWSING, GBC_STATE_PLAYING };

// One ROM of the library: the name and the size only. The file itself is read when
// the game starts: a card with many ROMs would not fit in the memory of the board.
struct RomEntry {
  char path[96] = {};
  char name[48] = {};
  size_t size = 0;
};

class Player;

class GbcScreen {
 public:
  // The biggest cart RAM of the Game Boy family (128 KB, MBC5).
  static constexpr uint32_t kMaxSaveBytes = 128 * 1024;
  static constexpr int kMaxRomEntries = 24;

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

  // ---- the library, for the API and the web tab ---------------------------------
  int romCount() const { return romCount_; }
  int selectedRom() const { return selRow_; }
  const char *romNameAt(int i) const;
  size_t romSizeAt(int i) const;
  const char *error() const { return error_; }
  const char *state() const;
  bool loadRom(int index);     // false: there is no such ROM
  void rescan();               // read the card again (the library)
  void pulseButton(GbcButton b);
  void setTurbo(int multiplier, uint32_t ms);
  // Back to the library, asked from another task: the flag is consumed by the loop
  // task, the only one that may touch the emulator.
  void requestBack();

  // SHORT press of a side button: BOOT -> A, PWR -> B.
  void sideButton(bool boot);

  // Navigation helpers for the ROM picker.
  void navKey(int dir);
  void activateSelection();
  void backToLibrary();           // save + return to the ROM list (in-game back)
  bool browsing() const { return browsing_; }
  // A game in progress: the glass must stay awake, or the idle timer would stop the
  // emulator (and a few minutes later the radio would go off too).
  bool running() const { return running_; }

  // Exposed for Peanut-GB callbacks via gbcActive().
  uint8_t *cartRam_ = nullptr;
  uint32_t cartRamSize_ = 0;      // the bytes the cartridge really has
  bool cartRamDirty_ = false;
  bool saveScheduled_ = false;

 private:
  void reset();
  void loadSelected();
  void unloadCurrent();
  void scanRomList();
  static int cmpRom(const void *a, const void *b);
  bool tryLoadSave(const char *key, const char *title);
  void flushSave(bool force);
  void setError(const char *msg);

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
  bool buttonDown(GbcButton b, uint32_t nowMs) const;

  // ---- state -----------------------------------------------------------------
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
  char error_[64] = "";

  // The requests of the web task, consumed by the loop task (never the other way
  // round: the loop draws while the web answers).
  volatile int8_t requestedRom_ = -1;
  volatile bool rescanRequested_ = false;
  volatile bool backRequested_ = false;

  uint32_t lastMs_ = 0;
  float animMs_ = 0.0f;
  double emuAccumMs_ = 0.0;    // real time owed to the emulator (frame catch-up)
  uint32_t turboUntil_ = 0;    // until when the speed boost lasts
  uint8_t turboMult_ = 1;
  // The buttons pressed from outside the glass (the web, the API): each one lasts
  // a few hundred milliseconds, then it is released by itself.
  uint32_t virtualUntil_[GBC_BTN_COUNT] = {};

  TouchState held_;
  int8_t navDir_ = 0;
  uint32_t navNextMs_ = 0;
  // Physical BOOT/PWR generate a short A/B pulse. Touch buttons are held in
  // held_ for exactly as long as the finger stays on the glass.
  uint32_t aFlash_ = 0, bFlash_ = 0;
  bool selectHeld_ = false, selectFired_ = false;
  uint32_t selectPressMs_ = 0;
  uint8_t speedMultiplier_ = 1;       // 1x normally, 3x/6x while its zone is held
  char savePath_[128] = "";           // where the save of the running game lives
};

extern GbcScreen gbcScreen;
GbcScreen *gbcActive();

#endif

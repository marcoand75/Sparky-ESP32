#include "GbcScreen.h"
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <Arduino.h>
#include <FS.h>
#include <SD_MMC.h>
#include <LittleFS.h>
#if !defined(EMULATOR)
#include <esp_heap_caps.h>
#endif
#include "../audio/Player.h"
#include "../emulator/minigb_apu.h"

#define ENABLE_SOUND 1

// The Game Boy runs at 59.7275 Hz: a frame every 16.7427 ms. The core is much
// slower than that, so the frames are counted and the emulator catches up.
static constexpr double kFrameMs = 1000.0 / 59.7275;

namespace {
MinigbApu::Context sApu;
Player *sPlayer = nullptr;
// The counters are written by the loop task and read by the web task, so they
// are volatile like the other cross-task diagnostics of the firmware.
volatile uint32_t sAudioFrames = 0;
volatile uint32_t sAudioNonZeroFrames = 0;
volatile uint32_t sAudioPeak = 0;
volatile bool sApuEnabled = false;

void resetAudioDiagnostics() {
  sAudioFrames = 0;
  sAudioNonZeroFrames = 0;
  sAudioPeak = 0;
  sApuEnabled = false;
}
}  // namespace

static uint8_t audio_read(uint32_t addr) {
  if (addr < 0xFF10 || addr > 0xFF3F) return 0xFF;
  return MinigbApu::readRegister(&sApu, (uint16_t)addr);
}
static void audio_write(uint32_t addr, uint8_t val) {
  if (addr < 0xFF10 || addr > 0xFF3F) return;
  MinigbApu::writeRegister(&sApu, (uint16_t)addr, val);
}

#ifdef LCD_WIDTH
#undef LCD_WIDTH
#endif
#ifdef LCD_HEIGHT
#undef LCD_HEIGHT
#endif
#include "../emulator/peanut_gb.h"

GbcScreen gbcScreen;
GbcScreen *gbcActive() { return &gbcScreen; }

namespace {
static void *emuMalloc(size_t n) {
#if defined(EMULATOR)
  return malloc(n);
#else
  return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
}
static void emuFree(void *p) {
#if defined(EMULATOR)
  free(p);
#else
  heap_caps_free(p);
#endif
}

constexpr int EMU_W = LCD_WIDTH;
constexpr int EMU_H = LCD_HEIGHT;

// Layout: schermo emulatore 0..331 (full width), controlli sotto y 331..448.
// START / SELECT restano nei vertici dello schermo, sopra le quattro zone di gioco.
constexpr int PANEL_X = 0, PANEL_Y = 0, PANEL_W = 368, PANEL_H = 331;
constexpr int QUAD_X = PANEL_W / 2;
constexpr int QUAD_Y = PANEL_H / 2;

// START / SELECT: leggermente più grandi della versione precedente e più trasparenti.
constexpr int SS_Y0 = 8, SS_Y1 = 66;
constexpr int START_X = 10, START_W = 100;
constexpr int SELECT_X = 258, SELECT_W = 100;

// Riquadri dei comandi dentro le quattro zone dello schermo emulato.
// Le zone touch sono gli interi quadranti; i riquadri sono le etichette visibili.
constexpr int SPEED3_X = 114, SPEED3_Y = 12, SPEED3_W = 64, SPEED3_H = 50;
constexpr int SPEED6_X = 190, SPEED6_Y = 12, SPEED6_W = 64, SPEED6_H = 50;
constexpr int TOUCH_A_X = 12, TOUCH_A_Y = 255, TOUCH_A_W = 66, TOUCH_A_H = 60;
constexpr int TOUCH_B_X = 290, TOUCH_B_Y = 255, TOUCH_B_W = 66, TOUCH_B_H = 60;

// Il picker vive nella fascia centrale libera: sopra ci sono START/SELECT e
// velocità, sotto A/B. Così i controlli restano presenti senza coprire i nomi.
constexpr int SELECTOR_TOP = 74, SELECTOR_ROW_H = 36, SELECTOR_MAX_VISIBLE = 5;

// D-pad a croce, come nella seconda reference: LEFT/RIGHT larghi ai lati,
// UP/DOWN sovrapposti al centro. Due pixel di separazione rendono leggibile
// ciascuna direzione senza aggiungere un nuovo tasto.
constexpr int PAD_LEFT_X = 0,   PAD_LEFT_W = 118;
constexpr int PAD_CENTER_X = 120, PAD_CENTER_W = 127;
constexpr int PAD_RIGHT_X = 249, PAD_RIGHT_W = 119;
constexpr int PAD_UP_Y = 342, PAD_UP_H = 50;
constexpr int PAD_DOWN_Y = 394, PAD_DOWN_H = 50;
constexpr int PAD_RADIUS = 12;

// Il save si scrive ogni 5 secondi: abbastanza spesso da non perdere niente,
// abbastanza di rado da non scrivere la flash 12 volte al secondo.
constexpr uint32_t kSavePeriodMs = 5000;

const Rgb DMG_PAL[4][4] = {
  {0x0B1B0F, 0x123B1C, 0x2F6B2A, 0x9BBC4A},
  {0x1A1024, 0x3A1F52, 0x8A4AA8, 0xF0C060},
  {0x101C28, 0x1C3A54, 0x2E7C8A, 0xBFE8C8},
  {0x000000, 0x000000, 0x000000, 0x000000},
};

static struct gb_s *sGb = nullptr;
static uint8_t *sRom = nullptr;
static size_t sRomSize = 0;
static uint16_t *sFb = nullptr;
static char sTitle[21] = "";
static bool sCgb = false;

static uint8_t romRead(struct gb_s *, const uint_fast32_t addr) {
  return (sRom && addr < sRomSize) ? sRom[addr] : 0xFF;
}

// The core subtracts the bank-adjusted offset before calling us (MBC1 in mode
// 1, MBC3 and MBC5), so the address we receive is already the place of the
// byte in the save file: the banks of a 32 KB cart do not overlap. The only
// exception is the MBC2, whose 512 bytes of RAM are repeated over the whole
// window: only the first 512 bytes are the real ones.
static uint32_t cartRamOffset(struct gb_s *gb, uint_fast32_t addr) {
  if (gb && gb->mbc == 2) return (uint32_t)addr & 0x1FFu;
  return (uint32_t)addr;
}

static uint8_t cramRead(struct gb_s *gb, const uint_fast32_t addr) {
  auto *st = gbcActive();
  if (!st || !st->cartRam_) return 0xFF;
  const uint32_t off = cartRamOffset(gb, addr);
  return off < st->cartRamSize_ ? st->cartRam_[off] : 0xFF;
}
static void cramWrite(struct gb_s *gb, const uint_fast32_t addr, const uint8_t val) {
  auto *st = gbcActive();
  if (!st || !st->cartRam_) return;
  const uint32_t off = cartRamOffset(gb, addr);
  if (off >= st->cartRamSize_) return;
  if (st->cartRam_[off] != val) {
    st->cartRam_[off] = val;
    st->cartRamDirty_ = true;
    st->saveScheduled_ = true;   // the game uses a save: it must not be lost
  }
}

static void lcdLine(struct gb_s *gb, const uint8_t *pixels, const uint_fast8_t line) {
  uint16_t *dst = &sFb[line * EMU_W];
  const bool useCgb = gb && gb->cgb.cgbMode && sCgb;
  for (uint8_t x = 0; x < EMU_W; x++) {
    const uint8_t v = pixels[x];
    uint16_t c = 0;
    if (useCgb) {
      const uint16_t raw = gb->cgb.fixPalette[v & 0x3F];
      const uint8_t b5 = raw & 0x1F, g5 = (raw >> 5) & 0x1F, r5 = (raw >> 10) & 0x1F;
      c = to565((Rgb)((uint32_t)(r5 << 3) << 16 | (uint32_t)(g5 << 3) << 8 |
                      (uint32_t)(b5 << 3)));
    } else {
      const uint8_t layer = (v >> 4) & 0x03;
      c = to565(DMG_PAL[layer > 3 ? 3 : layer][v & 0x03]);
    }
    dst[x] = c;
  }
}

static void errorCb(struct gb_s *, const enum gb_error_e e, const uint16_t) {
  Serial.printf("peanut error %u\n", (unsigned)e);
}

static void stripExt(char *dst, const char *src) {
  size_t n = strlen(src);
  const char *dot = strrchr(src, '.');
  if (dot && dot > src) n = (size_t)(dot - src);
  memmove(dst, src, n);
  dst[n] = '\0';
}

// The name of the save: only the characters a file system accepts without
// surprises. The same key is used to read and to write, so a save is always
// found again (the title of the header is only a fallback).
static void sanitizeKey(char *dst, size_t cap, const char *src) {
  size_t n = 0;
  if (!dst || cap == 0) return;
  for (size_t i = 0; src && src[i] && n + 1 < cap; i++) {
    const char c = src[i];
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
    dst[n++] = ok ? c : '_';
  }
  dst[n] = '\0';
}

static bool isValidExt(const char *name) {
  const size_t n = strlen(name);
  if (n >= 4 && strcasecmp(name + n - 4, ".gbc") == 0) return true;
  if (n >= 4 && strcasecmp(name + n - 4, ".rom") == 0) return true;
  if (n >= 3 && strcasecmp(name + n - 3, ".gb") == 0) return true;
  return false;
}

// How many bytes of cart RAM the cartridge has. The header says it (0x0149):
// 0 = none, 1 = 2 KB, 2 = 8 KB, 3 = 32 KB, 4 = 128 KB, 5 = 64 KB.
// The MBC2 has 512 bytes of RAM but no code for it in the header.
static uint32_t detectSaveSize(const uint8_t *rom, size_t size) {
  if (!rom || size < 0x0150) return 0;
  const uint8_t cartType = rom[0x0147];
  if (cartType == 0x05 || cartType == 0x06) return 0x200;
  const uint8_t code = rom[0x0149];
  static const uint32_t sizes[6] = {0, 0x800, 0x2000, 0x8000, 0x20000, 0x10000};
  if (code >= 6) return 0;
  return sizes[code] > GbcScreen::kMaxSaveBytes ? GbcScreen::kMaxSaveBytes : sizes[code];
}

// Creates every directory of a path ("/sparky/gbc" -> /sparky, then /sparky/gbc):
// the mkdir of the ESP32 does not create the parents.
static void makeParents(const char *path) {
  char buf[128];
  snprintf(buf, sizeof(buf), "%s", path);
  for (char *p = buf + 1; *p; p++) {
    if (*p != '/') continue;
    *p = '\0';
    LittleFS.mkdir(buf);
    *p = '/';
  }
}

inline float ux(float px) { return Canvas::fromPxX(px); }
inline float uy(float py) { return Canvas::fromPxY(py); }
inline float uw(float px) { return px / FU_PX; }

void textPx(Canvas &c, int cx, int y, const char *s, int dot, Rgb color, float alpha = 1.0f) {
  int w = (int)strlen(s) * 6 * dot - dot;
  c.textDot(ux((float)(cx - w / 2)), uy((float)y), s, dot, Paint(color, alpha));
}
void textLeft(Canvas &c, int x, int y, const char *s, int dot, Rgb color, float alpha = 1.0f) {
  c.textDot(ux((float)x), uy((float)y), s, dot, Paint(color, alpha));
}

#if !defined(EMULATOR)
// Renders the elapsed wall time into 16 kHz mono samples and hands them to the
// shared Player queue: one I2S writer, one PA state, no second audio path.
// The APU renders stereo; the little speaker of the robot is mono, so the two
// channels are averaged (and clipped, just in case).
void apuRender(uint32_t dtMs) {
  if (!sPlayer || !sPlayer->ok() || dtMs == 0) return;

  sApuEnabled = (MinigbApu::readRegister(&sApu, 0xFF26) & 0x80) != 0;
  if (!sApuEnabled) return;

  size_t remaining = (size_t)MinigbApu::kSampleRate * dtMs / 1000u;
  if (!remaining) return;

  static int16_t stereo[320 * 2];
  static int16_t mono[320];
  while (remaining) {
    const size_t count = remaining > 320 ? 320 : remaining;
    MinigbApu::render(&sApu, stereo, count);
    for (size_t i = 0; i < count; i++) {
      int32_t sample = ((int32_t)stereo[i * 2] + stereo[i * 2 + 1]) / 2;
      if (sample > INT16_MAX) sample = INT16_MAX;
      if (sample < INT16_MIN) sample = INT16_MIN;
      mono[i] = (int16_t)sample;
      if (sample) sAudioNonZeroFrames = sAudioNonZeroFrames + 1;
      const uint32_t magnitude = sample < 0 ? (uint32_t)(-sample) : (uint32_t)sample;
      if (magnitude > sAudioPeak) sAudioPeak = magnitude;
    }
    sPlayer->push16k(mono, count);
    sAudioFrames += count;
    remaining -= count;
  }
}
#endif
}  // namespace

void GbcScreen::begin(Player *player) {
  sPlayer = player;
  MinigbApu::init(&sApu);
  resetAudioDiagnostics();
}

bool GbcScreen::apuEnabled() const { return sApuEnabled; }
uint32_t GbcScreen::audioFrames() const { return sAudioFrames; }
uint32_t GbcScreen::audioNonZeroFrames() const { return sAudioNonZeroFrames; }
uint32_t GbcScreen::audioPeak() const { return sAudioPeak; }
const char *GbcScreen::title() const { return sTitle; }

const char *GbcScreen::state() const {
  if (loading_) return "loading";
  return browsing_ ? "browsing" : "playing";
}

const char *GbcScreen::romNameAt(int i) const {
  if (i < 0 || i >= romCount_) return "";
  return roms_[i].name;
}

size_t GbcScreen::romSizeAt(int i) const {
  if (i < 0 || i >= romCount_) return 0;
  return roms_[i].size;
}

void GbcScreen::setError(const char *msg) {
  if (!msg) {
    error_[0] = '\0';
    return;
  }
  snprintf(error_, sizeof(error_), "%s", msg);
  Serial.printf("gbc: %s\n", error_);
}

bool GbcScreen::tryLoadSave(const char *key, const char *title) {
  char keySafe[64], titleSafe[64];
  sanitizeKey(keySafe, sizeof(keySafe), key);
  sanitizeKey(titleSafe, sizeof(titleSafe), title);

  // The same key first (the name of the file), the title of the header second:
  // a save written by an older firmware (named after the title) is still found.
  static const char *dirs[] = {"/sparky/gbc/", "/sparky/saves/"};
  const char *keys[2] = {keySafe, titleSafe};
  for (int k = 0; k < 2; k++) {
    if (k == 1 && strcmp(keys[0], keys[1]) == 0) continue;   // the same key twice
    for (int d = 0; d < 2; d++) {
      char fname[160];
      snprintf(fname, sizeof(fname), "%s%s.sav", dirs[d], keys[k]);
      fs::File f = LittleFS.open(fname, "r");
      if (!f) continue;
      const size_t rd = f.read(cartRam_, cartRamSize_);
      f.close();
      if (!rd) continue;
      if (rd < cartRamSize_) memset(cartRam_ + rd, 0, cartRamSize_ - rd);
      cartRamDirty_ = false;
      saveScheduled_ = false;
      snprintf(savePath_, sizeof(savePath_), "%s", fname);
      Serial.printf("gbc: loaded save '%s' (%u bytes)\n", fname, (unsigned)rd);
      return true;
    }
  }
  // No save yet: the default place, used from now on.
  snprintf(savePath_, sizeof(savePath_), "/sparky/gbc/%s.sav", keySafe);
  return false;
}

void GbcScreen::flushSave(bool force) {
  (void)force;
  if (!cartRam_ || !cartRamSize_ || !cartRamDirty_) return;
  if (!savePath_[0]) return;

  char dir[128];
  snprintf(dir, sizeof(dir), "%s", savePath_);
  char *slash = strrchr(dir, '/');
  if (slash) {
    *slash = '\0';
    makeParents(dir);
  }
  fs::File f = LittleFS.open(savePath_, "w");
  if (!f) {
    setError("the save could not be written");
    return;
  }
  const size_t n = f.write(cartRam_, cartRamSize_);
  f.close();
  if (n != cartRamSize_) {
    setError("the save was written short");
    return;
  }
  cartRamDirty_ = false;
  saveScheduled_ = false;
}

void GbcScreen::open() {
  // Already on the glass: the page is only brought to the front (the web's "open",
  // or the shell that comes back from another app). The game that is running must
  // NOT be wiped: the remote control and the glass share the same page, and a
  // remote "open" while a game runs would throw the save away.
  if (open_) return;
  open_ = true;
  if (sPlayer) sPlayer->clear();
  reset();
  scanRomList();
}

void GbcScreen::close() {
  flushSave(true);
  if (sPlayer) sPlayer->clear();
  unloadCurrent();
  open_ = false;
}

void GbcScreen::reset() {
  running_ = false;
  browsing_ = true;
  selRow_ = 0;
  scrollOff_ = 0;
  lastMs_ = 0;
  animMs_ = 0.0f;
  held_ = TouchState();
  aFlash_ = bFlash_ = 0;
  selectHeld_ = selectFired_ = false;
  speedMultiplier_ = 1;
  turboMult_ = 1;
  turboUntil_ = 0;
  memset(virtualUntil_, 0, sizeof(virtualUntil_));
  unloadCurrent();
  emuFree(sGb); sGb = nullptr;
  emuFree(sFb); sFb = nullptr;
  sTitle[0] = '\0';
  sCgb = false;
  saveScheduled_ = false;
  cartRamDirty_ = false;
  emuAccumMs_ = 0.0;
  savePath_[0] = '\0';
  error_[0] = '\0';
  requestedRom_ = -1;
  rescanRequested_ = false;
  backRequested_ = false;
  MinigbApu::init(&sApu);
  resetAudioDiagnostics();
}

void GbcScreen::unloadCurrent() {
  flushSave(true);
  emuFree(sRom); sRom = nullptr;
  sRomSize = 0;
  emuFree(cartRam_); cartRam_ = nullptr;
  cartRamSize_ = 0;
  savePath_[0] = '\0';
}

// The library: the name and the size of every ROM on the card. The files
// themselves are not read (a card can hold hundreds of games).
void GbcScreen::scanRomList() {
  const int wasSel = selRow_;
  romCount_ = 0;
  for (RomEntry &r : roms_) r = RomEntry();
  static const char *dirs[] = {"/sparky/gbc"};
  for (const char *dir : dirs) {
    if (romCount_ >= kMaxRomEntries) break;
    SD_MMC.mkdir(dir);
    fs::File d = SD_MMC.open(dir);
    if (!d) continue;
    char fname[64];
    while (romCount_ < kMaxRomEntries) {
      fs::File f = d.openNextFile();
      if (!f) break;
      String n = f.name();
      n.toCharArray(fname, sizeof(fname));
      const size_t size = f.size();
      f.close();
      if (!isValidExt(fname)) continue;
      RomEntry &e = roms_[romCount_];
      snprintf(e.path, sizeof(e.path), "%s/%s", dir, fname);
      snprintf(e.name, sizeof(e.name), "%s", fname);
      stripExt(e.name, e.name);
      if (e.name[0] == '\0') snprintf(e.name, sizeof(e.name), "%s", fname);
      e.size = size;
      romCount_++;
      Serial.printf("gbc: found '%s' [%s] (%u B)\n", e.name, e.path, (unsigned)e.size);
    }
    d.close();
  }
  qsort(roms_, (size_t)romCount_, sizeof(RomEntry), cmpRom);
  // The selection follows the name it had, not the row: a new card can sort
  // the games in another order.
  selRow_ = 0;
  if (wasSel >= 0 && wasSel < romCount_) selRow_ = wasSel;
  Serial.printf("gbc: scanned %d ROMs total\n", romCount_);
}

void GbcScreen::loadSelected() {
  if (selRow_ < 0 || selRow_ >= romCount_) return;
  unloadCurrent();
  setError("");
  RomEntry &e = roms_[selRow_];
  fs::File f = SD_MMC.open(e.path);
  if (!f) {
    setError("the ROM could not be opened");
    return;
  }
  sRomSize = (size_t)f.size();
  if (sRomSize < 32u * 1024u || sRomSize > 8u * 1024u * 1024u) {
    setError("the ROM has a wrong size");
    f.close();
    return;
  }
  sRom = (uint8_t *)emuMalloc(sRomSize);
  if (!sRom) {
    setError("not enough memory for the ROM");
    f.close();
    return;
  }
  const size_t rd = f.read(sRom, sRomSize);
  f.close();
  if (rd != sRomSize) {
    setError("the ROM was read short");
    emuFree(sRom); sRom = nullptr; return;
  }

  // The cart RAM is allocated before the core starts: its size is in the header
  // and the core writes into it from the very first frame.
  const uint32_t saveBytes = detectSaveSize(sRom, sRomSize);
  cartRamSize_ = saveBytes;
  if (saveBytes) {
    cartRam_ = (uint8_t *)emuMalloc(saveBytes);
    if (!cartRam_) {
      setError("not enough memory for the save");
      emuFree(sRom); sRom = nullptr; return;
    }
    memset(cartRam_, 0, saveBytes);
  }

  sGb = (struct gb_s *)emuMalloc(sizeof(struct gb_s));
  if (!sGb) {
    setError("not enough memory for the core");
    emuFree(sRom); sRom = nullptr;
    emuFree(cartRam_); cartRam_ = nullptr; cartRamSize_ = 0;
    return;
  }
  memset(sGb, 0, sizeof(*sGb));
  sGb->direct.priv = &gbcScreen;
  sFb = (uint16_t *)emuMalloc((size_t)EMU_W * EMU_H * sizeof(uint16_t));
  if (!sFb) {
    setError("not enough memory for the screen");
    emuFree(sGb); sGb = nullptr; emuFree(sRom); sRom = nullptr;
    emuFree(cartRam_); cartRam_ = nullptr; cartRamSize_ = 0;
    return;
  }
  memset(sFb, 0, (size_t)EMU_W * EMU_H * sizeof(uint16_t));
  cartRamDirty_ = false; saveScheduled_ = false;
  MinigbApu::init(&sApu);
  resetAudioDiagnostics();
  enum gb_init_error_e err = gb_init(sGb, romRead, cramRead, cramWrite, errorCb, &gbcScreen);
  if (err != GB_INIT_NO_ERROR) {
    setError("the ROM is not a valid cartridge");
    emuFree(sGb); sGb = nullptr; emuFree(sRom); sRom = nullptr;
    emuFree(cartRam_); cartRam_ = nullptr; cartRamSize_ = 0;
    return;
  }
#if ENABLE_LCD
  gb_init_lcd(sGb, lcdLine);
#endif
  sCgb = (bool)sGb->cgb.cgbMode;
  gb_get_rom_name(sGb, sTitle);
  if (sTitle[0] == '\0') strncpy(sTitle, e.name, sizeof(sTitle) - 1);
  sTitle[sizeof(sTitle) - 1] = '\0';
  tryLoadSave(e.name, sTitle);
  running_ = true;
  browsing_ = false;
  emuAccumMs_ = 0.0;
  Serial.printf("gbc: loaded '%s' (%u bytes, save %u)\n", sTitle, (unsigned)sRomSize,
                (unsigned)cartRamSize_);
}

int GbcScreen::cmpRom(const void *a, const void *b) {
  const RomEntry *x = (const RomEntry *)a;
  const RomEntry *y = (const RomEntry *)b;
  return strcasecmp(x->name, y->name);
}

void GbcScreen::pulseButton(GbcButton b) {
  if (b >= GBC_BTN_COUNT) return;
  const uint32_t now = millis();
  // START and SELECT are pressed and released by the game in one go: a short
  // pulse. A and B are held a little longer, so a game that reads them twice
  // still sees them.
  const uint32_t hold = (b == GBC_BTN_START || b == GBC_BTN_SELECT) ? 80u : 120u;
  virtualUntil_[b] = now + hold;
  if (b == GBC_BTN_A) aFlash_ = now ? now : 1;
  if (b == GBC_BTN_B) bFlash_ = now ? now : 1;
}

void GbcScreen::setTurbo(int multiplier, uint32_t ms) {
  if (multiplier < 1) multiplier = 1;
  if (multiplier > 6) multiplier = 6;
  turboMult_ = (uint8_t)multiplier;
  turboUntil_ = millis() + (ms ? ms : 2000u);
}

bool GbcScreen::loadRom(int index) {
  if (index < 0 || index >= romCount_) return false;
  requestedRom_ = (int8_t)index;   // the loop task does the reading
  return true;
}

void GbcScreen::rescan() { rescanRequested_ = true; }

// Asked from the web task: the loop task does the work (the emulator belongs to it).
void GbcScreen::requestBack() { backRequested_ = true; }

bool GbcScreen::buttonDown(GbcButton b, uint32_t nowMs) const {
  if (b >= GBC_BTN_COUNT) return false;
  return (int32_t)(nowMs - virtualUntil_[b]) < 0;
}

void GbcScreen::pushSideButton(bool boot) {
  if (!open_) return;
  if (browsing_) {
    // Nel picker A/B sono i pulsanti del gioco: A conferma la ROM scelta,
    // B non ha una funzione di navigazione. HOME richiede una pressione lunga.
    if (boot) activateSelection();
    return;
  }
  pulseButton(boot ? GBC_BTN_A : GBC_BTN_B);
}

GbcScreen::TouchState GbcScreen::sampleTouch(const SensorState &s) const {
  TouchState t{};
  if (!s.touching) return t;
  const int tx = (int)(Canvas::toPxX(s.touchX) + 0.5f);
  const int ty = (int)(Canvas::toPxY(s.touchY) + 0.5f);
  auto inRect = [](int x, int y, int x0, int y0, int x1, int y1) {
    return x >= x0 && x <= x1 && y >= y0 && y <= y1;
  };

  // START / SELECT hanno la precedenza sulle zone veloce sottostanti.
  if (inRect(tx, ty, START_X, SS_Y0, START_X + START_W, SS_Y1)) {
    t.start = true;
  } else if (inRect(tx, ty, SELECT_X, SS_Y0, SELECT_X + SELECT_W, SS_Y1)) {
    t.select = true;
  } else if (tx >= PANEL_X && tx < PANEL_X + PANEL_W &&
             ty >= PANEL_Y && ty < PANEL_Y + PANEL_H) {
    // Quattro zone dello schermo emulato:
    //   alto-sinistra=3x, alto-destra=6x, basso-sinistra=A, basso-destra=B.
    if (ty < PANEL_Y + QUAD_Y) {
      if (tx < PANEL_X + QUAD_X) t.speed3 = true;
      else                       t.speed6 = true;
    } else {
      if (tx < PANEL_X + QUAD_X) t.a = true;
      else                       t.b = true;
    }
  }

  // D-pad a croce: 4 tasti direzionali sotto lo schermo.
  if (inRect(tx, ty, PAD_LEFT_X, PAD_UP_Y, PAD_LEFT_X + PAD_LEFT_W, PAD_UP_Y + PAD_UP_H + (PAD_DOWN_H + 2)))
    t.left = true;
  else if (inRect(tx, ty, PAD_CENTER_X, PAD_UP_Y, PAD_CENTER_X + PAD_CENTER_W, PAD_UP_Y + PAD_UP_H))
    t.up = true;
  else if (inRect(tx, ty, PAD_CENTER_X, PAD_DOWN_Y, PAD_CENTER_X + PAD_CENTER_W, PAD_DOWN_Y + PAD_DOWN_H))
    t.down = true;
  else if (inRect(tx, ty, PAD_RIGHT_X, PAD_UP_Y, PAD_RIGHT_X + PAD_RIGHT_W, PAD_UP_Y + PAD_UP_H + (PAD_DOWN_H + 2)))
    t.right = true;
  return t;
}

void GbcScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;

  // The requests of the web task: they are consumed here, in the loop task.
  if (rescanRequested_) {
    rescanRequested_ = false;
    scanRomList();
    if (!running_) browsing_ = true;
  }
  if (requestedRom_ >= 0) {
    const int idx = requestedRom_;
    requestedRom_ = -1;
    if (idx < romCount_) {
      selRow_ = idx;
      activateSelection();
    }
  }
  if (backRequested_) {
    // "Back to the library", asked from the web: the same thing the long press on
    // SELECT does on the glass.
    backRequested_ = false;
    backToLibrary();
  }

  uint32_t dt = lastMs_ ? (nowMs - lastMs_) : 0;
  lastMs_ = nowMs;
  // The core is slower than a real Game Boy. Keep the full elapsed time (up to
  // a quarter second) so the APU produces enough samples to cover the pause.
  if (dt > 250) dt = 250;
  animMs_ += (float)dt;

  auto flashActive = [nowMs](uint32_t t) {
    return t != 0 && (uint32_t)(nowMs - t) < 160;
  };

  if (loading_) {
    if (pendingLoad_) {
      pendingLoad_ = false;
      return;
    }
    loadSelected();
    loading_ = false;
    return;
  }

  if (browsing_) {
    const TouchState t = sampleTouch(s);
    const int dir = (t.up ? -1 : 0) + (t.down ? 1 : 0);
    if (dir != 0) {
      if (dir != navDir_) {
        navKey(dir);
        navNextMs_ = nowMs + 420;
      } else if ((int32_t)(nowMs - navNextMs_) >= 0) {
        navKey(dir);
        navNextMs_ = nowMs + 260;
      }
    } else {
      navNextMs_ = 0;
    }
    navDir_ = (int8_t)dir;

    // Nel picker la zona A conferma la ROM; RIGHT mantiene la conferma classica.
    if ((t.a && !held_.a) || (t.right && !held_.right)) activateSelection();
    held_ = t;
    return;
  } else {
    const TouchState t = sampleTouch(s);

    // A/B from the physical BOOT/PWR buttons are short pulses. Touch A/B, START
    // and SELECT live in held_ instead: they stay pressed only while the finger
    // is on the glass and are released on the very first lift-off frame.
    if (!flashActive(aFlash_)) aFlash_ = 0;
    if (!flashActive(bFlash_)) bFlash_ = 0;

    // START and SELECT are a tap: the game sees them for a moment, not held.
    if (t.start && !held_.start) pulseButton(GBC_BTN_START);
    if (t.select && !held_.select) pulseButton(GBC_BTN_SELECT);

    // Le due zone superiori sono velocità momentanee: releasing ritorna a 1x.
    speedMultiplier_ = t.speed6 ? 6 : (t.speed3 ? 3 : 1);

    // SELECT: hold >= 1 s per tornare alla libreria ROM.
    if (t.select) {
      if (!selectHeld_) {
        selectHeld_ = true;
        selectPressMs_ = nowMs;
        selectFired_ = false;
      } else if (!selectFired_ && (uint32_t)(nowMs - selectPressMs_) >= 1000) {
        selectFired_ = true;
        backToLibrary();
        return;
      }
    } else {
      selectHeld_ = false;
      selectFired_ = false;
    }

    held_ = t;

    // Binding joypad Peanut-GB (active low). The touch keeps the button down,
    // the buttons sent from the web last only their pulse.
    uint8_t j = 0xFF;
    if (held_.up || buttonDown(GBC_BTN_UP, nowMs)) j &= ~(1u << 6);
    if (held_.down || buttonDown(GBC_BTN_DOWN, nowMs)) j &= ~(1u << 7);
    if (held_.left || buttonDown(GBC_BTN_LEFT, nowMs)) j &= ~(1u << 5);
    if (held_.right || buttonDown(GBC_BTN_RIGHT, nowMs)) j &= ~(1u << 4);
    if (held_.a || flashActive(aFlash_) || buttonDown(GBC_BTN_A, nowMs)) j &= ~(1u << 0);   // A
    if (held_.b || flashActive(bFlash_) || buttonDown(GBC_BTN_B, nowMs)) j &= ~(1u << 1);   // B
    if (buttonDown(GBC_BTN_SELECT, nowMs)) j &= ~(1u << 2);                                // SELECT
    if (buttonDown(GBC_BTN_START, nowMs)) j &= ~(1u << 3);                                 // START

    sGb->direct.joypad = j;

    // The core runs at 59.7275 Hz: the frames are counted, not the loop. A long
    // pause (a menu, a slow draw) is caught up, but never more than a dozen
    // frames at once: a flood would freeze the glass.
    uint8_t speed = speedMultiplier_;
    if ((int32_t)(nowMs - turboUntil_) < 0 && turboMult_ > speed) speed = turboMult_;
    emuAccumMs_ += (double)dt * (double)speed;
    const double maxBacklog = kFrameMs * 12.0;
    if (emuAccumMs_ > maxBacklog) emuAccumMs_ = maxBacklog;

    uint32_t _t0 = micros();
    int frames = 0;
    while (emuAccumMs_ >= kFrameMs && frames < 12) {
      emuAccumMs_ -= kFrameMs;
      gb_run_frame(sGb);
      frames++;
    }
    // The audio follows the real time, not the emulated one: at 3x the game runs
    // faster but the speaker does not produce three times the samples.
#if !defined(EMULATOR)
    apuRender(dt);
#endif
    const uint32_t _emu = micros() - _t0;

    static uint32_t emuSum = 0, emuN = 0, emuReport = 0;
    emuSum += _emu;
    if (++emuN >= 30) {
      const uint32_t nowUs = micros();
      if (nowUs - emuReport > 2000000u) {
        Serial.printf("gbc emu: avg %lu us, %d frames\n", (unsigned long)(emuSum / emuN),
                      frames);
        emuSum = 0;
        emuN = 0;
        emuReport = nowUs;
      }
    }

    // The save goes to the flash every few seconds, and for sure when the game
    // is left: nothing is lost when the battery dies.
    static uint32_t lastSaveMs = 0;
    if (nowMs - lastSaveMs >= kSavePeriodMs) {
      lastSaveMs = nowMs;
      flushSave(false);
    }
  }
}

void GbcScreen::draw(Canvas &c, uint32_t now) {
  if (!open_) return;
  c.fillRectPx(0, 0, SCREEN_W, SCREEN_H, 0x05070B);
  drawChassis(c);
  if (loading_)       drawLoading(c, now);
  else if (browsing_) drawSelector(c, now);
  else                drawPanel(c, now);

  // Separatore tra schermo e controlli
  c.fillRectPx(PANEL_X, PANEL_H, PANEL_W, 1, 0x2A3440);

  drawGameControls(c, now);
  drawStartSel(c, now);
  drawPad(c);
}

void GbcScreen::drawChassis(Canvas &c) {
  c.fillRectPx(0, PANEL_H, PANEL_W, 1, 0x2A3440);
}

void GbcScreen::drawPanel(Canvas &c, uint32_t /*now*/) {
  if (!sRom) {
    c.fillRectPx(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, 0x101418);
    textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H / 2 - 14, "NO ROM", 3, 0x5A7A44);
    textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H / 2 + 8,
           "place a .gb/.gbc on the card", 1, 0x8A93A6);
    return;
  }
  c.blit565Stretch(ux((float)PANEL_X), uy((float)PANEL_Y), PANEL_W, PANEL_H,
                   (const uint16_t *)sFb, EMU_W, EMU_H);
}

void GbcScreen::drawGameControls(Canvas &c, uint32_t now) {
  // Il divisore delle quattro zone ha senso sopra il frame del gioco. Nel
  // picker e durante il caricamento i comandi restano visibili, ma le linee
  // non attraversano più la lista dei nomi.
  if (running_) {
    c.fillRectPx(QUAD_X, PANEL_Y, 1, PANEL_H, 0xC8D2DE, 0.14f);
    c.fillRectPx(PANEL_X, QUAD_Y, PANEL_W, 1, 0xC8D2DE, 0.14f);
  }

  const Rgb base = 0x101722, lit = 0x2C4A63, rim = 0x7890A8;
  auto flashActive = [now](uint32_t t) {
    return t != 0 && (uint32_t)(now - t) < 160;
  };
  auto drawButton = [&](int x, int y, int w, int h, const char *label, int dot, bool active) {
    c.fillRectPx(x, y, w, h, active ? lit : base, active ? 0.88f : 0.46f);
    c.rect(ux((float)x), uy((float)y), uw((float)w), uw((float)h), uw(1.2f),
           Paint(rim, active ? 0.85f : 0.58f));
    textPx(c, x + w / 2, y + h / 2 - (dot * 3), label, dot,
           active ? 0xFFFFFF : 0xE3ECF5, active ? 1.0f : 0.90f);
  };

  drawButton(SPEED3_X, SPEED3_Y, SPEED3_W, SPEED3_H, "3x SPEED", 1,
             held_.speed3 || speedMultiplier_ == 3);
  drawButton(SPEED6_X, SPEED6_Y, SPEED6_W, SPEED6_H, "6x SPEED", 1,
             held_.speed6 || speedMultiplier_ == 6);
  drawButton(TOUCH_A_X, TOUCH_A_Y, TOUCH_A_W, TOUCH_A_H, "A", 3,
             held_.a || flashActive(aFlash_));
  drawButton(TOUCH_B_X, TOUCH_B_Y, TOUCH_B_W, TOUCH_B_H, "B", 3,
             held_.b || flashActive(bFlash_));
}

void GbcScreen::drawPad(Canvas &c) {
  const Rgb base = 0x34383D, lit = 0x4A5868, rim = 0x66717D;

  struct PadBtn { int x, y, w, h; bool held; };
  const PadBtn btns[4] = {
    {PAD_LEFT_X, PAD_UP_Y, PAD_LEFT_W, PAD_UP_H + PAD_DOWN_H + 2, held_.left},
    {PAD_CENTER_X, PAD_UP_Y, PAD_CENTER_W, PAD_UP_H, held_.up},
    {PAD_CENTER_X, PAD_DOWN_Y, PAD_CENTER_W, PAD_DOWN_H, held_.down},
    {PAD_RIGHT_X, PAD_UP_Y, PAD_RIGHT_W, PAD_UP_H + PAD_DOWN_H + 2, held_.right},
  };

  for (const PadBtn &b : btns) {
    c.fillRoundRect(ux((float)b.x), uy((float)b.y), uw((float)b.w), uw((float)b.h),
                    uw((float)PAD_RADIUS), Paint(b.held ? lit : base, b.held ? 0.98f : 0.96f));
    c.roundRect(ux((float)b.x), uy((float)b.y), uw((float)b.w), uw((float)b.h),
                uw((float)PAD_RADIUS), uw(1.0f), Paint(rim, b.held ? 0.80f : 0.42f));
  }

  // Triangoli bianchi, centrati nei quattro tasti.
  const Rgb ink = 0xE6EEF7;
  const float triW = uw(10.0f), triH = uw(8.0f);
  {
    const float cx = ux((float)(PAD_LEFT_X + PAD_LEFT_W / 2));
    const float cy = uy((float)(PAD_UP_Y + (PAD_UP_H + PAD_DOWN_H + 2) / 2));
    c.fillTriangle(cx + triW, cy - triH, cx + triW, cy + triH, cx - triW, cy, Paint(ink, 0.96f));
  }
  {
    const float cx = ux((float)(PAD_CENTER_X + PAD_CENTER_W / 2));
    const float cy = uy((float)(PAD_UP_Y + PAD_UP_H / 2));
    c.fillTriangle(cx - triW, cy + triH, cx + triW, cy + triH, cx, cy - triH, Paint(ink, 0.96f));
  }
  {
    const float cx = ux((float)(PAD_CENTER_X + PAD_CENTER_W / 2));
    const float cy = uy((float)(PAD_DOWN_Y + PAD_DOWN_H / 2));
    c.fillTriangle(cx - triW, cy - triH, cx + triW, cy - triH, cx, cy + triH, Paint(ink, 0.96f));
  }
  {
    const float cx = ux((float)(PAD_RIGHT_X + PAD_RIGHT_W / 2));
    const float cy = uy((float)(PAD_UP_Y + (PAD_UP_H + PAD_DOWN_H + 2) / 2));
    c.fillTriangle(cx - triW, cy - triH, cx - triW, cy + triH, cx + triW, cy, Paint(ink, 0.96f));
  }
}

void GbcScreen::drawStartSel(Canvas &c, uint32_t /*now*/) {
  const Rgb base = 0x1B222C, lit = 0x2C4A63, rim = 0x3A4757;
  const bool st = held_.start;
  const bool se = held_.select;

  // START: top-left, sovrapposto allo schermo emulato, semitrasparente.
  // Tap = game START button. Flashes while touched.
  c.fillRectPx(START_X, SS_Y0, START_W, SS_Y1 - SS_Y0, st ? lit : base, st ? 0.95f : 0.38f);
  c.rect(ux((float)START_X), uy((float)SS_Y0), uw((float)START_W), uw((float)(SS_Y1 - SS_Y0)), uw(1.2f), Paint(rim, 0.58f));
  textPx(c, START_X + START_W / 2, SS_Y0 + 16, "START", 2, st ? 0xFFFFFF : 0xEAF2FA, st ? 1.0f : 0.88f);

  // SELECT: top-right, sovrapposto allo schermo emulato, semitrasparente.
  // Hold ≥1 s to leave the game. Progress bar shown below it.
  c.fillRectPx(SELECT_X, SS_Y0, SELECT_W, SS_Y1 - SS_Y0, se ? lit : base, se ? 0.95f : 0.38f);
  c.rect(ux((float)SELECT_X), uy((float)SS_Y0), uw((float)SELECT_W), uw((float)(SS_Y1 - SS_Y0)), uw(1.2f), Paint(rim, 0.58f));
  textPx(c, SELECT_X + SELECT_W / 2, SS_Y0 + 16, "SELECT", 2, se ? 0xFFFFFF : 0xEAF2FA, se ? 1.0f : 0.88f);

  // Barra progresso SELECT hold
  if (selectHeld_ && !selectFired_) {
    int w = (int)(SELECT_W * (millis() - selectPressMs_) / 1000);
    if (w > SELECT_W) w = SELECT_W;
    c.fillRectPx(SELECT_X, SS_Y1 + 2, w, 3, 0x35E0FF, 0.9f);
  }
}

void GbcScreen::drawLoading(Canvas &c, uint32_t now) {
  c.fillRectPx(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, 0x05070B);
  const bool on = (now / 250) & 1;
  const Rgb ink = on ? 0xFFFFFF : 0x3A4757;
  const int dx = PANEL_X + PANEL_W / 2 - 44, dy = PANEL_Y + 48;
  c.fillRectPx(dx, dy, 88, 88, on ? 0xE8EEF7 : 0x141B2B, 0.95f);
  c.fillRectPx(dx + 8, dy + 8, 72, 26, 0x05070B);
  c.fillRectPx(dx + 58, dy + 52, 22, 28, 0x05070B);
  textPx(c, PANEL_X + PANEL_W / 2, dy + 100, "LOADING", 3, ink, on ? 1.0f : 0.7f);
  if (selRow_ >= 0 && selRow_ < romCount_)
    textPx(c, PANEL_X + PANEL_W / 2, dy + 128, roms_[selRow_].name, 2, 0xC7D2DE);
  if (error_[0])
    textPx(c, PANEL_X + PANEL_W / 2, dy + 156, error_, 1, 0xFF8060);
}

void GbcScreen::drawSelector(Canvas &c, uint32_t now) {
  (void)now;
  c.fillRectPx(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, 0x0B0F18);
  const int rowH = SELECTOR_ROW_H;
  const int maxVisible = SELECTOR_MAX_VISIBLE;
  int first = scrollOff_;
  if (first < 0) first = 0;
  if (first + maxVisible > romCount_) first = romCount_ - maxVisible;
  if (first < 0) first = 0;
  scrollOff_ = first;

  for (int i = 0; i < maxVisible && (first + i) < romCount_; i++) {
    const RomEntry &e = roms_[first + i];
    const int y = PANEL_Y + SELECTOR_TOP + i * rowH;
    const bool sel = (first + i) == selRow_;
    c.fillRectPx(PANEL_X + 8, y, PANEL_W - 16, rowH - 5, sel ? 0x1E4B60 : 0x141B2B);
    if (sel) c.fillRectPx(PANEL_X + 8, y, 6, rowH - 5, 0x35E0FF);
    char label[22];
    strncpy(label, e.name, sizeof(label) - 1);
    label[sizeof(label) - 1] = '\0';
    textLeft(c, PANEL_X + 30, y + 9, label, 3, sel ? 0xFFFFFF : 0xC7D2DE);
  }
  if (romCount_ == 0)
    textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H / 2, "NO ROMS", 3, 0xFF5040);
  else if (error_[0])
    textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H - 40, error_, 1, 0xFF8060);
}

void GbcScreen::backToLibrary() {
  if (!open_ || browsing_) return;
  flushSave(true);
  if (sPlayer) sPlayer->clear();
  MinigbApu::init(&sApu);
  resetAudioDiagnostics();
  unloadCurrent();
  emuFree(sGb); sGb = nullptr;
  emuFree(sFb); sFb = nullptr;
  running_ = false;
  browsing_ = true;
  sTitle[0] = '\0';
  sCgb = false;
  held_ = TouchState();
  aFlash_ = bFlash_ = 0;
  selectHeld_ = selectFired_ = false;
  speedMultiplier_ = 1;
  emuAccumMs_ = 0.0;
  Serial.println("gbc: back to library");
}

void GbcScreen::sideButton(bool boot) {
  if (!open_) return;
  pushSideButton(boot);
}

void GbcScreen::navKey(int dir) {
  if (!open_ || !browsing_) return;
  selRow_ += dir;
  if (selRow_ < 0) selRow_ = 0;
  if (selRow_ >= romCount_) selRow_ = romCount_ - 1;
  if (selRow_ < scrollOff_) scrollOff_ = selRow_;
  if (selRow_ >= scrollOff_ + SELECTOR_MAX_VISIBLE)
    scrollOff_ = selRow_ - (SELECTOR_MAX_VISIBLE - 1);
}

void GbcScreen::activateSelection() {
  if (!open_ || !browsing_ || loading_) return;
  loading_ = true;
  pendingLoad_ = true;
  loadStartMs_ = millis();
}

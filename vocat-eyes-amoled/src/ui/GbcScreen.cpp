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

#define ENABLE_SOUND 0
static uint8_t audio_read(uint32_t) { return 0; }
static void audio_write(uint32_t, uint8_t) {}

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

// Panel occupies y=8..296 (288 px tall). Controls begin immediately after.
constexpr int PANEL_X = 24, PANEL_Y = 8, PANEL_W = 320, PANEL_H = 288;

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

static uint8_t romRead(struct gb_s *, const uint_fast32_t addr) { return sRom[addr]; }
static uint8_t cramRead(struct gb_s *, const uint_fast32_t addr) {
  auto *st = gbcActive();
  return st ? st->cartRam_[addr] : 0xFF;
}
static void cramWrite(struct gb_s *, const uint_fast32_t addr, const uint8_t val) {
  auto *st = gbcActive();
  if (!st) return;
  if (addr < st->kMaxSaveBytes) {
    if (st->cartRam_[addr] != val) {
      st->cartRam_[addr] = val;
      st->cartRamDirty_ = true;
      st->dirtyCount_++;
      if (st->dirtyCount_ >= GbcScreen::kDirtyThreshold) st->saveScheduled_ = true;
    }
  }
}
static void lcdLine(struct gb_s *gb, const uint8_t *pixels, const uint_fast8_t line) {
  uint16_t *dst = &sFb[line * EMU_W];
  const bool useCgb = gb && gb->cgb.cgbMode && sCgb;
  for (uint8_t x = 0; x < EMU_W; x++) {
    const uint8_t v = pixels[x];
    const uint8_t shade = v & 0x03;
    const uint8_t layer = (v >> 4) & 0x03;
    uint16_t c = 0;
    if (useCgb) {
      // Raw CGB palette RAM: 8 palettes × 4 colours × 2 bytes (BGR555 little endian).
      const uint8_t *pal = (layer <= 1) ? gb->cgb.OAMPalette : gb->cgb.BGPalette;
      const int pnum = (layer == 1) ? 1 : 0;
      const int off = pnum * 8 + shade * 2;
      const uint16_t raw = (uint16_t)(pal[off] | (pal[off + 1] << 8));
      const uint8_t r5 = raw & 0x1F, g5 = (raw >> 5) & 0x1F, b5 = (raw >> 10) & 0x1F;
      c = to565((Rgb)((uint32_t)(r5 << 3) << 16 | (uint32_t)(g5 << 3) << 8 |
                      (uint32_t)(b5 << 3)));
    } else {
      c = to565(DMG_PAL[layer > 3 ? 3 : layer][shade]);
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
  memcpy(dst, src, n);
  dst[n] = '\0';
}
static bool isValidExt(const char *name) {
  const size_t n = strlen(name);
  if (n >= 4 && strcasecmp(name + n - 4, ".gbc") == 0) return true;
  if (n >= 3 && strcasecmp(name + n - 3, ".gb") == 0) return true;
  return false;
}

inline float ux(float px) { return Canvas::fromPxX(px); }
inline float uy(float py) { return Canvas::fromPxY(py); }
inline float uw(float px) { return px / FU_PX; }
void textPx(Canvas &c, int cx, int y, const char *s, int dot, Rgb color,
            float alpha = 1.0f) {
  int w = (int)strlen(s) * 6 * dot - dot;
  c.textDot(ux((float)(cx - w / 2)), uy((float)y), s, dot, Paint(color, alpha));
}

}  // namespace

bool GbcScreen::tryLoadSave(const char *romName) {
  char key[64];
  strncpy(key, romName, sizeof(key) - 1);
  key[sizeof(key) - 1] = '\0';
  static const char *dirs[] = {"/sparky/gbc/", "/sparky/saves/"};
  for (const char *base : dirs) {
    char fname[128];
    snprintf(fname, sizeof(fname), "%s%s.sav", base, key);
    fs::File f = LittleFS.open(fname, "r");
    if (!f) continue;
    const uint32_t sz = gb_get_save_size(sGb);
    const size_t rd = f.read(cartRam_, (sz < kMaxSaveBytes) ? sz : kMaxSaveBytes);
    f.close();
    if (rd > 0) {
      memset(cartRam_ + rd, 0, kMaxSaveBytes - rd);
      memcpy(cartRamBackup_, cartRam_, kMaxSaveBytes);
      dirtyCount_ = 0;
      cartRamDirty_ = false;
      saveScheduled_ = false;
      Serial.printf("gbc: loaded save '%s' (%u bytes)\n", fname, (unsigned)rd);
      return true;
    }
  }
  return false;
}
void GbcScreen::flushSaveIfNeeded() {
  if (!saveScheduled_ || !cartRamDirty_) return;
  saveScheduled_ = false;
  cartRamDirty_ = false;
  dirtyCount_ = 0;
  char fname[128];
  snprintf(fname, sizeof(fname), "/sparky/gbc/%s.sav", sTitle);
  LittleFS.mkdir("/sparky/gbc");
  fs::File f = LittleFS.open(fname, "w");
  if (!f) return;
  const uint32_t sz = gb_get_save_size(sGb);
  f.write(cartRam_, (sz < kMaxSaveBytes) ? sz : kMaxSaveBytes);
  f.close();
  memcpy(cartRamBackup_, cartRam_, kMaxSaveBytes);
}

void GbcScreen::open() {
  open_ = true;
  reset();
  scanRomList();
}
void GbcScreen::close() {
  flushSaveIfNeeded();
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
  startFlash_ = selectFlash_ = aFlash_ = bFlash_ = 0;
  unloadCurrent();
  emuFree(sGb); sGb = nullptr;
  emuFree(sFb); sFb = nullptr;
  sTitle[0] = '\0';
  sCgb = false;
  saveScheduled_ = false;
  cartRamDirty_ = false;
  dirtyCount_ = 0;
}
void GbcScreen::unloadCurrent() {
  flushSaveIfNeeded();
  emuFree(sRom); sRom = nullptr;
  sRomSize = 0;
  emuFree(cartRam_); cartRam_ = nullptr;
}
void GbcScreen::scanRomList() {
  romCount_ = 0;
  selRow_ = 0;
  scrollOff_ = 0;
  browsing_ = true;
  running_ = false;
  sTitle[0] = '\0';
  sCgb = false;
  memset(roms_, 0, sizeof(roms_));
  unloadCurrent();
  static const char *dirs[] = {"/", "/roms", "/games", "/sparky"};
  for (const char *dir : dirs) {
    if (romCount_ >= kMaxRomEntries) break;
    fs::File d = SD_MMC.open(dir);
    if (!d) continue;
    char fname[64];
    while (romCount_ < kMaxRomEntries) {
      fs::File f = d.openNextFile();
      if (!f) break;
      String n = f.name();
      n.toCharArray(fname, sizeof(fname));
      f.close();
      if (!isValidExt(fname)) continue;
      RomEntry &e = roms_[romCount_];
      const char *p = (dir[0] == '/') ? dir + 1 : dir;
      snprintf(e.path, sizeof(e.path), "%s/%s", p, fname);
      strncpy(e.name, fname, sizeof(e.name) - 1);
      e.name[sizeof(e.name) - 1] = '\0';
      stripExt(e.name, e.name);
      if (e.name[0] == '\0') strncpy(e.name, fname, sizeof(e.name) - 1);
      fs::File f2 = SD_MMC.open(e.path);
      e.size = f2 ? (size_t)f2.size() : 0;
      if (f2) f2.close();
      e.data = nullptr;
      romCount_++;
      Serial.printf("gbc: found '%s' [%s] (%u B)\n", e.name, e.path, (unsigned)e.size);
    }
    d.close();
  }
  qsort(roms_, (size_t)romCount_, sizeof(RomEntry), cmpRom);
  Serial.printf("gbc: scanned %d ROMs total\n", romCount_);
}
void GbcScreen::loadSelected() {
  if (selRow_ < 0 || selRow_ >= romCount_) return;
  unloadCurrent();
  RomEntry &e = roms_[selRow_];
  fs::File f = SD_MMC.open(e.path);
  if (!f) { Serial.printf("gbc: cannot open %s\n", e.path); return; }
  sRomSize = (size_t)f.size();
  if (sRomSize < 32u * 1024u || sRomSize > 8u * 1024u * 1024u) {
    Serial.printf("gbc: ROM size %u out of range\n", (unsigned)sRomSize);
    f.close();
    return;
  }
  sRom = (uint8_t *)emuMalloc(sRomSize);
  if (!sRom) { Serial.printf("gbc: alloc fail sz=%u\n", (unsigned)sRomSize); f.close(); return; }
  size_t rd = f.read(sRom, sRomSize);
  f.close();
  if (rd != sRomSize) {
    Serial.printf("gbc: short read %u/%u\n", (unsigned)rd, (unsigned)sRomSize);
    emuFree(sRom); sRom = nullptr; return;
  }
  sGb = (struct gb_s *)emuMalloc(sizeof(struct gb_s));
  if (!sGb) { Serial.println("gbc: alloc gb_s failed"); emuFree(sRom); sRom = nullptr; return; }
  memset(sGb, 0, sizeof(*sGb));
  sGb->direct.priv = &gbcScreen;
  sFb = (uint16_t *)emuMalloc((size_t)EMU_W * EMU_H * sizeof(uint16_t));
  if (!sFb) {
    Serial.println("gbc: alloc fb failed");
    emuFree(sGb); sGb = nullptr; emuFree(sRom); sRom = nullptr; return;
  }
  memset(sFb, 0, (size_t)EMU_W * EMU_H * sizeof(uint16_t));
  cartRam_ = (uint8_t *)emuMalloc(kMaxSaveBytes);
  if (!cartRam_) {
    Serial.println("gbc: alloc cart ram failed");
    emuFree(sGb); sGb = nullptr; emuFree(sRom); sRom = nullptr; return;
  }
  memset(cartRam_, 0, kMaxSaveBytes);
  cartRamDirty_ = false; dirtyCount_ = 0; saveScheduled_ = false;
  enum gb_init_error_e err = gb_init(sGb, romRead, cramRead, cramWrite, errorCb, nullptr);
  if (err != GB_INIT_NO_ERROR) {
    Serial.printf("gbc: init err %d\n", (int)err);
    emuFree(sGb); sGb = nullptr; emuFree(sRom); sRom = nullptr; return;
  }
#if ENABLE_LCD
  gb_init_lcd(sGb, lcdLine);
#endif
  sCgb = (bool)sGb->cgb.cgbMode;
  gb_get_rom_name(sGb, sTitle);
  if (sTitle[0] == '\0') strncpy(sTitle, e.name, sizeof(sTitle) - 1);
  sTitle[sizeof(sTitle) - 1] = '\0';
  tryLoadSave(e.name);
  running_ = true; browsing_ = false;
  Serial.printf("gbc: loaded '%s' (%u bytes)\n", sTitle, (unsigned)sRomSize);
}
int GbcScreen::cmpRom(const void *a, const void *b) {
  const RomEntry *x = (const RomEntry *)a;
  const RomEntry *y = (const RomEntry *)b;
  return strcasecmp(x->name, y->name);
}

void GbcScreen::pushSideButton(bool pressed) {
  if (!open_) return;
  if (browsing_) {
    // In the picker A (BOOT) confirms, B (PWR) goes back one level (here: no
    // parent, so it only flashes the hint). Navigation itself is on the d-pad.
    if (pressed) { activateSelection(); }
    return;
  }
  const uint32_t now = millis();
  if (pressed) aFlash_ = now ? now : 1;  // BOOT = A
  else         bFlash_ = now ? now : 1;  // PWR  = B
}

GbcScreen::TouchState GbcScreen::sampleTouch(const SensorState &s) const {
  TouchState t{};
  if (!s.touching) return t;
  const int tx = (int)(Canvas::toPxX(s.touchX) + 0.5f);
  const int ty = (int)(Canvas::toPxY(s.touchY) + 0.5f);

  auto inRect = [](int x, int y, int x0, int y0, int x1, int y1) {
    return x >= x0 && x <= x1 && y >= y0 && y <= y1;
  };

  // D-pad cross: horizontal x=14..142 y=341..401; vertical x=48..108 y=307..435.
  const bool onPad =
      inRect(tx, ty, 14, 341, 142, 401) || inRect(tx, ty, 48, 307, 108, 435);
  if (onPad) {
    if (tx < 78 - 17) t.left = true;
    if (tx > 78 + 17) t.right = true;
    if (ty < 371 - 17) t.up = true;
    if (ty > 371 + 17) t.down = true;
  }
  // START / SELECT pills, right side above the pad's right arm.
  if (inRect(tx, ty, 232, 298, 290, 328)) t.start = true;
  if (inRect(tx, ty, 296, 298, 354, 328)) t.select = true;
  return t;
}

void GbcScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;
  uint32_t dt = lastMs_ ? (nowMs - lastMs_) : 0;
  lastMs_ = nowMs;
  if (dt > 100) dt = 100;
  animMs_ += (float)dt;
  auto flashActive = [nowMs](uint32_t t) {
    return t != 0 && (uint32_t)(nowMs - t) < 160;
  };

  if (browsing_) {
    // D-pad drives the list on press edges (single touch, so holding would
    // otherwise scroll at frame rate). RIGHT = confirm, LEFT = back to top.
    const TouchState t = sampleTouch(s);
    if (t.up && !held_.up) navKey(-1);
    if (t.down && !held_.down) navKey(1);
    if (t.left && !held_.left) navKey(-scrollOff_ - selRow_);
    if (t.right && !held_.right) activateSelection();
    held_ = t;
    return;
  } else {
    const TouchState t = sampleTouch(s);
    if (t.start && !held_.start) startFlash_ = nowMs ? nowMs : 1;
    if (t.select && !held_.select) { backToLibrary(); return; }
    held_ = t;
    uint8_t j = 0xFF;
    if (held_.up) j &= ~(1u << 6);
    if (held_.down) j &= ~(1u << 7);
    if (held_.left) j &= ~(1u << 5);
    if (held_.right) j &= ~(1u << 4);
    if (flashActive(aFlash_)) j &= ~(1u << 0);
    if (flashActive(bFlash_)) j &= ~(1u << 1);
    if (flashActive(startFlash_)) j &= ~(1u << 3);
    if (flashActive(selectFlash_)) j &= ~(1u << 2);
    sGb->direct.joypad = j;
    gb_run_frame(sGb);
    if (saveScheduled_) flushSaveIfNeeded();
  }
}

void GbcScreen::draw(Canvas &c, uint32_t now) {
  if (!open_) return;
  c.clear();
  c.fillRectPx(0, 0, SCREEN_W, SCREEN_H, 0x05070B);
  drawChassis(c);
  if (browsing_) drawSelector(c, now);
  else           drawPanel(c, now);
  // Separator between panel and controls (tight fit — no black band).
  c.fillRectPx(PANEL_X, PANEL_Y + PANEL_H, PANEL_W, 1, 0x2A3440);
  drawStartSel(c, now);
  drawPad(c);
  drawHints(c);
}

void GbcScreen::drawChassis(Canvas &c) {
  c.fillRoundRect(ux(14), uy(0), uw(340), uw(302), uw(13), Paint(0x11151C));
  c.fillRoundRect(ux(18), uy(3), uw(332), uw(296), uw(11), Paint(0x1D232C));
  c.roundRect(ux(18), uy(3), uw(332), uw(296), uw(11), uw(0.8f),
              Paint(0x3A4757, 0.75f));
  c.fillRectPx(PANEL_X - 2, PANEL_Y - 2, PANEL_W + 4, PANEL_H + 4, 0x05070A);
  textPx(c, 92, 1, "GAME BOY COLOR", 1, 0x5C6B5A);
  if (sTitle[0]) textPx(c, 310, 1, sTitle, 1, 0x5C6B5A);
  c.fillCircle(ux(343), uy(5), uw(2.2f), Paint(0x50FFBE, 0.9f));
}

void GbcScreen::drawPanel(Canvas &c, uint32_t /*now*/) {
  if (!sRom) {
    c.fillRectPx(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, 0x101418);
    textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H / 2 - 14, "NO ROM", 3, 0x5A7A44);
    textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H / 2 + 8,
           "place a .gb/.gbc on the card", 1, 0x8A93A6);
    return;
  }
  c.blit565Region(
      ux((float)PANEL_X), uy((float)PANEL_Y),
      uw((float)PANEL_W), uw((float)PANEL_H),
      (const uint16_t *)sFb, EMU_W, 0, 0, EMU_W, EMU_H);

  c.fillRectPx(PANEL_X, PANEL_Y, PANEL_W, 2, 0x2A3440);
  c.fillRectPx(PANEL_X, PANEL_Y + PANEL_H - 2, PANEL_W, 2, 0x2A3440);
  c.fillRectPx(PANEL_X, PANEL_Y, 2, PANEL_H, 0x2A3440);
  c.fillRectPx(PANEL_X + PANEL_W - 2, PANEL_Y, 2, PANEL_H, 0x2A3440);
}

void GbcScreen::drawPad(Canvas &c) {
  // D-pad centred at (78, 371); arm half-thickness 30px, arm half-length 64px.
  const float cx = ux(78), cy = uy(371);
  const float th = uw(30), len = uw(64);
  const Rgb base = 0x1B222C, lit = 0x2C4A63, rim = 0x3A4757;
  c.fillRoundRect(cx - len, cy - th, len - th + 1.0f, th * 2.0f, uw(8),
                  Paint(held_.left ? lit : base));
  c.fillRoundRect(cx + th - 1.0f, cy - th, len - th + 1.0f, th * 2.0f, uw(8),
                  Paint(held_.right ? lit : base));
  c.fillRoundRect(cx - th, cy - len, th * 2.0f, len - th + 1.0f, uw(8),
                  Paint(held_.up ? lit : base));
  c.fillRoundRect(cx - th, cy + th - 1.0f, th * 2.0f, len - th + 1.0f, uw(8),
                  Paint(held_.down ? lit : base));
  c.fillRect(cx - th, cy - th, th * 2.0f, th * 2.0f, Paint(base));
  c.fillCircle(cx, cy, uw(10.0f), Paint(0x232C38));
  c.ring(cx, cy, uw(10.0f), uw(1.2f), Paint(rim, 0.85f));
  const Rgb ink = 0xB7C2D0;
  const float h = uw(5.0f), w = uw(6.0f);
  const float upY = cy - len + uw(16.0f);
  const float dnY = cy + len - uw(16.0f);
  const float ltX = cx - len + uw(16.0f);
  const float rtX = cx + len - uw(16.0f);
  c.fillTriangle(cx - w, upY + h, cx + w, upY + h, cx, upY - h, Paint(ink, 0.9f));
  c.fillTriangle(cx - w, dnY - h, cx + w, dnY - h, cx, dnY + h, Paint(ink, 0.9f));
  c.fillTriangle(ltX - h, cy - w, ltX - h, cy + w, ltX + h, cy, Paint(ink, 0.9f));
  c.fillTriangle(rtX + h, cy - w, rtX + h, cy + w, rtX - h, cy, Paint(ink, 0.9f));
}

// START / SELECT touch-active pills placed directly above the d-pad's top arm
// (which extends to y≈282), avoiding any visual clash.
void GbcScreen::drawStartSel(Canvas &c, uint32_t now) {
  const Rgb base = 0x1B222C, lit = 0x2C4A63, rim = 0x3A4757;
  const bool st = startFlash_ != 0 && (uint32_t)(now - startFlash_) < 160;
  const bool se = selectFlash_ != 0 && (uint32_t)(now - selectFlash_) < 160;

  c.fillRoundRect(ux(232), uy(298), uw(58), uw(30), uw(7), Paint(st ? lit : base));
  c.roundRect(ux(232), uy(298), uw(58), uw(30), uw(7), uw(0.8f), Paint(rim, 0.7f));
  textPx(c, 261, 308, "START", 1, st ? 0x9FE9FF : 0xAAB6C4);

  c.fillRoundRect(ux(296), uy(298), uw(58), uw(30), uw(7), Paint(se ? lit : base));
  c.roundRect(ux(296), uy(298), uw(58), uw(30), uw(7), uw(0.8f), Paint(rim, 0.7f));
  textPx(c, 325, 308, "SEL", 1, se ? 0x9FE9FF : 0xAAB6C4);
}

void GbcScreen::drawHints(Canvas &c) {
  textPx(c, SCREEN_W / 2, 440, "BOOT=A  ·  PWR=B  ·  SEL=back  ·  HOLD=EXIT", 1, 0x8A93A6, 0.85f);
}

void GbcScreen::drawSelector(Canvas &c, uint32_t now) {
  (void)now;
  c.fillRectPx(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, 0x0B0F18, 0.92f);
  const int rowH = 24;
  const int maxVisible = 6;
  int first = scrollOff_;
  if (first < 0) first = 0;
  if (first + maxVisible > romCount_) first = romCount_ - maxVisible;
  if (first < 0) first = 0;
  scrollOff_ = first;
  for (int i = 0; i < maxVisible && (first + i) < romCount_; i++) {
    const RomEntry &e = roms_[first + i];
    const int y = PANEL_Y + 12 + i * rowH;
    const bool sel = (first + i) == selRow_;
    c.fillRectPx(PANEL_X + 12, y, PANEL_W - 24, rowH - 2, sel ? 0x1E4B60 : 0x141B2B);
    if (sel) c.fillRectPx(PANEL_X + 12, y, 3, rowH - 2, 0x35E0FF);
    textPx(c, PANEL_X + 24, y + 5, e.name, 1, sel ? 0x9FE9FF : 0xAAB6C4);
    char key[40];
    strncpy(key, e.name, sizeof(key) - 1);
    key[sizeof(key) - 1] = '\0';
    char sf[80];
    snprintf(sf, sizeof(sf), "/sparky/gbc/%s.sav", key);
    if (LittleFS.exists(sf))
      textPx(c, PANEL_X + PANEL_W - 50, y + 5, "[S]", 1, 0x50FFBE, 0.8f);
  }
  textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H - 40,
         "UP/DOWN navigate  ·  BOOT=A confirm", 1, 0x6E7C90);
  if (romCount_ == 0)
    textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H / 2, "NO ROMS FOUND", 2, 0xFF4030);
}

void GbcScreen::backToLibrary() {
  if (!open_ || browsing_) return;
  flushSaveIfNeeded();
  unloadCurrent();
  emuFree(sGb); sGb = nullptr;
  emuFree(sFb); sFb = nullptr;
  running_ = false;
  browsing_ = true;
  sTitle[0] = '\0';
  sCgb = false;
  held_ = TouchState();
  startFlash_ = selectFlash_ = 0;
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
  if (selRow_ >= scrollOff_ + 6) scrollOff_ = selRow_ - 5;
}
void GbcScreen::activateSelection() {
  if (!open_ || !browsing_) return;
  loadSelected();
}




#include "GbcScreen.h"

// Standard headers first — peanut_gb.h relies on them.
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

// Peanut-GB single-header fork with CGB colour support. Sound disabled for now.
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

// ---- memory helpers -----------------------------------------------------------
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

// ---- emulator display coordinates ---------------------------------------------
constexpr int EMU_W = LCD_WIDTH;   // 160
constexpr int EMU_H = LCD_HEIGHT;  // 144

constexpr int PANEL_X = 24, PANEL_Y = 10, PANEL_W = 320, PANEL_H = 288;

// DMG green fallback palette indexed by [layer][shade].
const Rgb DMG_PAL[4][4] = {
    {0x0B1B0F, 0x123B1C, 0x2F6B2A, 0x9BBC4A}, // OBJ0
    {0x1A1024, 0x3A1F52, 0x8A4AA8, 0xF0C060}, // OBJ1
    {0x101C28, 0x1C3A54, 0x2E7C8A, 0xBFE8C8}, // BG
    {0x000000, 0x000000, 0x000000, 0x000000},
};

// Global emulator state shared with callbacks. All large buffers live in PSRAM.
static struct gb_s *sGb = nullptr;
static uint8_t *sRom = nullptr;
static size_t sRomSize = 0;
static uint16_t *sFb = nullptr;   // flat [EMU_H * EMU_W] RGB565 framebuffer
static char sTitle[21] = "";
static bool sCgb = false;

// ---- Peanut-GB callbacks (free functions, access GbcScreen via gbcActive()) ----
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
      const uint8_t id =
          (layer <= 1) ? gb->cgb.OAMPaletteID : gb->cgb.BGPaletteID;
      c = gb->cgb.fixPalette[id];
    } else {
      c = to565(DMG_PAL[layer > 3 ? 3 : layer][shade]);
    }
    dst[x] = c;
  }
}

static void errorCb(struct gb_s *, const enum gb_error_e e, const uint16_t) {
  Serial.printf("peanut error %u\n", (unsigned)e);
}

// ---- ROM helpers ---------------------------------------------------------------
static void stripExt(char *dst, const char *src) {
  size_t n = strlen(src);
  const char *dot = strrchr(src, '.');
  if (dot && dot > src) n = (size_t)(dot - src);
  memcpy(dst, src, n);
  dst[n] = '\0';
}

static bool isValidExt(const char *name) {
  const size_t n = strlen(name);
  if (n < 3) return false;
  const char *ext = name + n - 3;
  return (strcasecmp(ext, ".gb") == 0) || (strcasecmp(ext, ".gbc") == 0);
}

// ---- text helpers --------------------------------------------------------------
inline float ux(float px) { return Canvas::fromPxX(px); }
inline float uy(float py) { return Canvas::fromPxY(py); }
inline float uw(float px) { return px / FU_PX; }

void textPx(Canvas &c, int cx, int y, const char *s, int dot, Rgb color,
            float alpha = 1.0f) {
  int w = (int)strlen(s) * 6 * dot - dot;
  c.textDot(ux((float)(cx - w / 2)), uy((float)y), s, dot, Paint(color, alpha));
}

}  // namespace

// ---- save-state persistence ---------------------------------------------------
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
  // Ensure dir exists
  LittleFS.mkdir("/sparky/gbc");
  fs::File f = LittleFS.open(fname, "w");
  if (!f) {
    Serial.printf("gbc: cannot open %s for writing\n", fname);
    return;
  }
  const uint32_t sz = gb_get_save_size(sGb);
  f.write(cartRam_, (sz < kMaxSaveBytes) ? sz : kMaxSaveBytes);
  f.close();
  memcpy(cartRamBackup_, cartRam_, kMaxSaveBytes);
  Serial.printf("gbc: saved '%s'\n", fname);
}

// ---- lifecycle -----------------------------------------------------------------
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
  aFlash_ = bFlash_ = startFlash_ = selectFlash_ = 0;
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

  // Scan multiple candidate directories for GB/GBC ROMs.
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
      const char *p = (dir[0]=="/"[0])?dir+1:dir; snprintf(e.path, sizeof(e.path), "%s%s", p, fname);
      strncpy(e.name, fname, sizeof(e.name) - 1);
      e.name[sizeof(e.name) - 1] = '\0';
      stripExt(e.name, e.name);
      if (e.name[0] == '\0') strncpy(e.name, fname, sizeof(e.name) - 1);
      fs::File f2 = SD_MMC.open(e.path);
      e.size = f2 ? (size_t)f2.size() : 0;
      if (f2) f2.close();
      e.data = nullptr;
      romCount_++;
      Serial.printf("gbc: found '%s' [%s] (%u B)\n", e.name, e.path,
                    (unsigned)e.size);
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
  if (!f) {
    Serial.printf("gbc: cannot open %s\n", e.path);
    return;
  }
  sRomSize = (size_t)f.size();
  if (sRomSize == 0 || sRomSize > 32u * 1024u * 1024u) {
    Serial.printf("gbc: bad size %u\n", (unsigned)sRomSize);
    f.close();
    return;
  }
  sRom = (uint8_t *)emuMalloc(sRomSize);
  if (!sRom) {
    Serial.printf("gbc: alloc fail sz=%u\n", (unsigned)sRomSize);
    f.close();
    return;
  }
  size_t rd = f.read(sRom, sRomSize);
  f.close();
  if (rd != sRomSize) {
    Serial.printf("gbc: short read %u/%u\n", (unsigned)rd, (unsigned)sRomSize);
    emuFree(sRom); sRom = nullptr;
    return;
  }

  sGb = (struct gb_s *)emuMalloc(sizeof(struct gb_s));
  if (!sGb) {
    Serial.println("gbc: alloc gb_s failed");
    emuFree(sRom); sRom = nullptr;
    return;
  }
  memset(sGb, 0, sizeof(*sGb));
  sGb->direct.priv = &gbcScreen;  // self-reference so callbacks can reach us

  sFb = (uint16_t *)emuMalloc((size_t)EMU_W * EMU_H * sizeof(uint16_t));
  if (!sFb) {
    Serial.println("gbc: alloc fb failed");
    emuFree(sGb); sGb = nullptr;
    emuFree(sRom); sRom = nullptr;
    return;
  }
  memset(sFb, 0, (size_t)EMU_W * EMU_H * sizeof(uint16_t));

  // Allocate cart RAM buffer (dual-copy for crash-safe saves).
  cartRam_ = (uint8_t *)emuMalloc(kMaxSaveBytes);
  if (!cartRam_) {
    Serial.println("gbc: alloc cart ram failed");
    emuFree(sGb); sGb = nullptr;
    emuFree(sRom); sRom = nullptr;
    return;
  }
  memset(cartRam_, 0, kMaxSaveBytes);
  cartRamDirty_ = false;
  dirtyCount_ = 0;
  saveScheduled_ = false;

  enum gb_init_error_e err =
      gb_init(sGb, romRead, cramRead, cramWrite, errorCb, nullptr);
  if (err != GB_INIT_NO_ERROR) {
    Serial.printf("gbc: init err %d\n", (int)err);
    emuFree(sGb); sGb = nullptr;
    emuFree(sRom); sRom = nullptr;
    return;
  }
#if ENABLE_LCD
  gb_init_lcd(sGb, lcdLine);
#endif
  sCgb = (bool)sGb->cgb.cgbMode;
  gb_get_rom_name(sGb, sTitle);
  if (sTitle[0] == '\0') strncpy(sTitle, e.name, sizeof(sTitle) - 1);
  sTitle[sizeof(sTitle) - 1] = '\0';

  // Try loading a previously-saved game state.
  tryLoadSave(e.name);

  running_ = true;
  browsing_ = false;
  Serial.printf("gbc: loaded '%s' (%u bytes)\n", sTitle, (unsigned)sRomSize);
}

int GbcScreen::cmpRom(const void *a, const void *b) {
  const RomEntry *x = (const RomEntry *)a;
  const RomEntry *y = (const RomEntry *)b;
  return strcasecmp(x->name, y->name);
}

// ---- input -------------------------------------------------------------------
void GbcScreen::pushSideButton(bool pressed) {
  if (!open_ || !running_) return;
  const uint32_t now = millis();
  if (pressed) {
    // BOOT -> A
    aFlash_ = now ? now : 1;
  } else {
    // PWR -> B
    bFlash_ = now ? now : 1;
  }
}

GbcScreen::TouchState GbcScreen::sampleTouch(const SensorState &s) const {
  TouchState t{};
  if (!s.touching) return t;
  const int tx = (int)(Canvas::toPxX(s.touchX) + 0.5f);
  const int ty = (int)(Canvas::toPxY(s.touchY) + 0.5f);

  auto inRect = [](int x, int y, int x0, int y0, int x1, int y1) {
    return x >= x0 && x <= x1 && y >= y0 && y <= y1;
  };
  auto inCircle = [](int x, int y, int cx, int cy, int r) {
    int dx = x - cx, dy = y - cy;
    return dx * dx + dy * dy <= r * r;
  };

  // D-pad cross shape.
  const bool onPad =
      inRect(tx, ty, 22, 357, 154, 383) || inRect(tx, ty, 75, 304, 101, 436);
  if (onPad) {
    if (tx < 88 - 15) t.left = true;
    if (tx > 88 + 15) t.right = true;
    if (ty < 370 - 15) t.up = true;
    if (ty > 370 + 15) t.down = true;
  }
  // A / B glass circles (secondary to physical buttons).
  if (inCircle(tx, ty, 326, 346, 28)) t.a = true;
  if (inCircle(tx, ty, 252, 408, 28)) t.b = true;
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
    if (s.gesture == G_TAP && s.touching) {
      const int ty = (int)(Canvas::toPxY(s.touchY) + 0.5f);
      if (ty >= PANEL_Y && ty < PANEL_Y + PANEL_H) {
        const int row = (ty - PANEL_Y - 12) / 24 + scrollOff_;
        selRow_ = constrain(row, 0, romCount_ - 1);
        if (selRow_ < scrollOff_) scrollOff_ = selRow_;
        if (selRow_ >= scrollOff_ + 6) scrollOff_ = selRow_ - 5;
      }
    }
  } else {
    const TouchState t = sampleTouch(s);
    if (t.a && !held_.a) aFlash_ = nowMs ? nowMs : 1;
    if (t.b && !held_.b) bFlash_ = nowMs ? nowMs : 1;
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

// ---- rendering ---------------------------------------------------------------
void GbcScreen::draw(Canvas &c, uint32_t now) {
  if (!open_) return;
  c.clear();
  c.fillRectPx(0, 0, SCREEN_W, SCREEN_H, 0x05070B);

  drawChassis(c);
  if (browsing_)
    drawSelector(c, now);
  else
    drawPanel(c, now);
  drawPad(c);
  drawAb(c, now);
  drawStartSel(c, now);
  drawHints(c, now);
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
    textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H / 2 - 14, "NO ROM", 3,
           0x5A7A44);
    textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H / 2 + 8,
           "place a .gb/.gbc on the card", 1, 0x8A93A6);
    return;
  }
  c.blit565Region(
      ux((float)PANEL_X), uy((float)PANEL_Y),
      uw((float)PANEL_W), uw((float)PANEL_H),
      (const uint16_t *)sFb, EMU_W,
      0, 0, EMU_W, EMU_H);
  for (int y = PANEL_Y; y < PANEL_Y + PANEL_H; y += 4)
    c.fillRectPx(PANEL_X, y, PANEL_W, 1, 0x000000, 0.06f);
  c.fillRectPx(PANEL_X, PANEL_Y, PANEL_W, 2, 0x2A3440);
  c.fillRectPx(PANEL_X, PANEL_Y + PANEL_H - 2, PANEL_W, 2, 0x2A3440);
  c.fillRectPx(PANEL_X, PANEL_Y, 2, PANEL_H, 0x2A3440);
  c.fillRectPx(PANEL_X + PANEL_W - 2, PANEL_Y, 2, PANEL_H, 0x2A3440);
}

void GbcScreen::drawPad(Canvas &c) {
  const float cx = ux(88), cy = uy(370);
  const float th = uw(26), len = uw(66);
  const Rgb base = 0x1B222C, lit = 0x2C4A63, rim = 0x3A4757;

  c.fillRoundRect(cx - len, cy - th, len - th + 1.0f, th * 2.0f, uw(6),
                  Paint(held_.left ? lit : base));
  c.fillRoundRect(cx + th - 1.0f, cy - th, len - th + 1.0f, th * 2.0f, uw(6),
                  Paint(held_.right ? lit : base));
  c.fillRoundRect(cx - th, cy - len, th * 2.0f, len - th + 1.0f, uw(6),
                  Paint(held_.up ? lit : base));
  c.fillRoundRect(cx - th, cy + th - 1.0f, th * 2.0f, len - th + 1.0f, uw(6),
                  Paint(held_.down ? lit : base));
  c.fillRect(cx - th, cy - th, th * 2.0f, th * 2.0f, Paint(base));
  c.fillCircle(cx, cy, uw(8.0f), Paint(0x232C38));
  c.ring(cx, cy, uw(8.0f), uw(1.0f), Paint(rim, 0.85f));

  const Rgb ink = 0xB7C2D0;
  const float h = uw(4.0f), w = uw(5.0f);
  const float upY = cy - len + uw(14.0f);
  const float dnY = cy + len - uw(14.0f);
  const float ltX = cx - len + uw(14.0f);
  const float rtX = cx + len - uw(14.0f);
  c.fillTriangle(cx - w, upY + h, cx + w, upY + h, cx, upY - h,
                 Paint(ink, 0.9f));
  c.fillTriangle(cx - w, dnY - h, cx + w, dnY - h, cx, dnY + h,
                 Paint(ink, 0.9f));
  c.fillTriangle(ltX - h, cy - w, ltX - h, cy + w, ltX + h, cy,
                 Paint(ink, 0.9f));
  c.fillTriangle(rtX + h, cy - w, rtX + h, cy + w, rtX - h, cy,
                 Paint(ink, 0.9f));
}

void GbcScreen::drawAb(Canvas &c, uint32_t now) {
  auto btn = [&c](int px, int py, const char *label, bool pressed) {
    const float cx = ux((float)px), cy = uy((float)py), r = uw(24.0f);
    c.fillCircle(cx, cy, r, Paint(pressed ? 0x2C4A63 : 0x1B222C));
    c.ring(cx, cy, r, uw(1.4f), Paint(0x3A4757, 0.95f));
    c.fillCircle(cx - uw(5.0f), cy - uw(6.0f), uw(7.0f),
                 Paint(0xFFFFFF, pressed ? 0.14f : 0.05f));
    c.textCentered(cx, cy - uw(6.0f), label, 1, Paint(0xEAF2FA, 0.90f));
  };
  const bool aLit = aFlash_ != 0 && (uint32_t)(now - aFlash_) < 160;
  const bool bLit = bFlash_ != 0 && (uint32_t)(now - bFlash_) < 160;
  btn(326, 346, "A", aLit);
  btn(252, 408, "B", bLit);
}

// START / SELECT as two touch-active pills between D-pad and A/B cluster.
void GbcScreen::drawStartSel(Canvas &c, uint32_t now) {
  const Rgb base = 0x1B222C, lit = 0x2C4A63, rim = 0x3A4757;
  const bool st = startFlash_ != 0 && (uint32_t)(now - startFlash_) < 160;
  const bool se = selectFlash_ != 0 && (uint32_t)(now - selectFlash_) < 160;

  // LEFT pill: START
  c.fillRoundRect(ux(152), uy(342), uw(40), uw(30), uw(5),
                  Paint(st ? lit : base));
  c.roundRect(ux(152), uy(342), uw(40), uw(30), uw(5), uw(0.8f),
              Paint(rim, 0.7f));
  textPx(c, 172, 350, "START", 1, st ? 0x9FE9FF : 0xAAB6C4);

  // RIGHT pill: SELECT
  c.fillRoundRect(ux(200), uy(342), uw(40), uw(30), uw(5),
                  Paint(se ? lit : base));
  c.roundRect(ux(200), uy(342), uw(40), uw(30), uw(5), uw(0.8f),
              Paint(rim, 0.7f));
  textPx(c, 220, 350, "SEL", 1, se ? 0x9FE9FF : 0xAAB6C4);
}

void GbcScreen::drawHints(Canvas &c, uint32_t /*now*/) {
  const Rgb ink = 0xC7D2DE, dim = 0x8A93A6;
  textPx(c, 326, 382, "BOOT=A", 1, ink);
  textPx(c, 252, 440, "PWR=B", 1, ink);
  textPx(c, 172, 384, "touch=START", 1, dim, 0.8f);
  textPx(c, 220, 384, "touch=SELECT", 1, dim, 0.8f);
  textPx(c, SCREEN_W / 2, 436, "HOLD BOOT/PWR = EXIT", 1, dim, 0.85f);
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
    c.fillRectPx(PANEL_X + 12, y, PANEL_W - 24, rowH - 2,
                 sel ? 0x1E4B60 : 0x141B2B);
    if (sel) c.fillRectPx(PANEL_X + 12, y, 3, rowH - 2, 0x35E0FF);
    textPx(c, PANEL_X + 24, y + 5, e.name, 1, sel ? 0x9FE9FF : 0xAAB6C4);
    // Show "[S]" badge when a save file exists.
    char key[40];
    strncpy(key, e.name, sizeof(key) - 1);
    key[sizeof(key) - 1] = '\0';
    char sf[80];
    snprintf(sf, sizeof(sf), "/sparky/gbc/%s.sav", key);
    if (LittleFS.exists(sf))
      textPx(c, PANEL_X + PANEL_W - 50, y + 5, "[S]", 1, 0x50FFBE, 0.8f);
  }
  textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H - 40,
         "tap a row  ·  OK to play", 1, 0x6E7C90);
  textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H - 24,
         "BOOT/PWR = A/B  ·  TAP CENTER = CONFIRM", 1, 0x6E7C90);
  if (romCount_ == 0)
    textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H / 2, "NO ROMS FOUND", 2,
           0xFF4030);
}

// ---- public interface ---------------------------------------------------------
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
  if (!open_ || !browsing_) {
    // While playing, OK toggles pause (visual only – no frame skip).
    return;
  }
  loadSelected();
}







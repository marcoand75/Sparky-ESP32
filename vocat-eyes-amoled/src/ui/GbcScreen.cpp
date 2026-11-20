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

#define ENABLE_SOUND 1
#include "../audio/AudioIo.h"
extern AudioIo audio;

namespace {
uint8_t sApu[0x30] = {};  // NR10..NR3F image
float sPh1 = 0.0f, sPh2 = 0.0f;
}
static uint8_t audio_read(uint32_t addr) {
  const uint32_t i = (addr >= 0xFF10 && addr <= 0xFF3F) ? addr - 0xFF10 : 0;
  return sApu[i & 0x3F];
}
static void audio_write(uint32_t addr, uint8_t val) {
  if (addr >= 0xFF10 && addr <= 0xFF3F) sApu[addr - 0xFF10] = val;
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

// Panel occupies y=8..296 (288 px tall). Controls begin immediately after.
constexpr int PANEL_X = 0, PANEL_Y = 0, PANEL_W = 368, PANEL_H = 331;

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
    uint16_t c = 0;
    if (useCgb) {
      // fixPalette[] is rebuilt by the CGB core on every palette write as a
      // linear 16-bit value indexed by the pixel word. The CO5300 framebuffer
      // expects BGR565 ordering, so interpret the stored value as BGR555
      // (swap red/blue back) rather than RGB555 — this fixes the red/cyan
      // inversion seen on the glass.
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
void textLeft(Canvas &c, int x, int y, const char *s, int dot, Rgb color,
              float alpha = 1.0f) {
  c.textDot(ux((float)x), uy((float)y), s, dot, Paint(color, alpha));
}

#if !defined(EMULATOR)
// Minimal 2-channel square APU: enough to hear the game, far cheaper than an
// external APU library. Registers are captured by audio_write().
void apuRender(uint32_t dtMs) {
  static bool outOk = true;
  if (!outOk || !audio.ok()) return;               // no I2S channel: silent
  if (!(sApu[0x16] & 0x80) || dtMs == 0) return;   // NR52 sound-on
  int n = (int)(16000u * dtMs / 1000u);
  if (n <= 0) return;
  if (n > 1600) n = 1600;
  static int16_t buf[320];
  const float dutyTab[4] = {0.125f, 0.25f, 0.5f, 0.75f};
  int done = 0;
  while (done < n) {
    int k = n - done;
    if (k > 320) k = 320;
    for (int i = 0; i < k; i++) {
      int mix = 0;
      const uint8_t v1 = sApu[0x12] >> 4;
      const int f1 = ((sApu[0x14] & 7) << 8) | sApu[0x13];
      if (v1 && f1) {
        sPh1 += (131072.0f / (float)(2048 - f1)) / 16000.0f;
        if (sPh1 >= 1.0f) sPh1 -= 1.0f;
        mix += (sPh1 < dutyTab[(sApu[0x11] >> 6) & 3]) ? (v1 * 600)
                                                       : -(v1 * 600);
      }
      const uint8_t v2 = sApu[0x17] >> 4;
      const int f2 = ((sApu[0x19] & 7) << 8) | sApu[0x18];
      if (v2 && f2) {
        sPh2 += (131072.0f / (float)(2048 - f2)) / 16000.0f;
        if (sPh2 >= 1.0f) sPh2 -= 1.0f;
        mix += (sPh2 < dutyTab[(sApu[0x16] >> 6) & 3]) ? (v2 * 600)
                                                       : -(v2 * 600);
      }
      if (mix > 16000) mix = 16000;
      if (mix < -16000) mix = -16000;
      buf[i] = (int16_t)mix;
    }
    if (audio.writeMono(buf, (size_t)k) != (size_t)k) {
      outOk = false;  // the codec/DMA is not ours: stop writing for good
      return;
    }
    done += k;
  }
}
#endif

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
  // The synthetic APU writes via AudioIo::writeMono(); the I2S channel is
  // owned by the system audio pipeline. If it is free (no music/voice playing)
  // sound works; otherwise apuRender() silently drops and audio stays off.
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
  emuAccumMs_ = 0.0f;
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
      f.close();
      if (!isValidExt(fname)) continue;
      RomEntry &e = roms_[romCount_];
      if (dir[0] == '/') snprintf(e.path, sizeof(e.path), "%s/%s", dir, fname);
      else                snprintf(e.path, sizeof(e.path), "%s/%s", dir, fname);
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
    if (pressed) activateSelection();
    else navKey(-1);  // B = cancel / step up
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

  // START / SELECT in alto, sovrapposti allo schermo emulato, semitrasparenti.
  if (inRect(tx, ty, 10, 10, 100, 60)) t.start = true;
  if (inRect(tx, ty, 268, 10, 358, 60)) t.select = true;

  // Metà schermo emulata: ALTA = hold per skip 3×, BASSA = tap tasto A (centro).
  if (tx >= 0 && tx < PANEL_W) {
    if (ty >= 0 && ty < PANEL_H / 2) t.top = true;          // metà alta → skip
    else if (ty < PANEL_H) t.center = true;                 // metà bassa → A
  }

  // D-pad in basso: 4 SOLO tasti direzionali [←][↑][↓][→], fila orizzontale.
  const int padY0 = 370, padY1 = 440;
  const int padBtnW = 74;
  const int padBtnX[4] = {10, 100, 190, 280};
  if (ty >= padY0 && ty <= padY1) {
    for (int i = 0; i < 4; i++) {
      if (tx >= padBtnX[i] && tx <= padBtnX[i] + padBtnW) {
        switch (i) {
          case 0: t.left = true; break;
          case 1: t.up = true; break;
          case 2: t.down = true; break;
          case 3: t.right = true; break;
        }
        break;
      }
    }
  }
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

  if (loading_) {
    if (pendingLoad_) {
      pendingLoad_ = false;   // one frame with the overlay before blocking
      return;
    }
    loadSelected();
    loading_ = false;
    return;
  }

  if (browsing_) {
    // D-pad up/down moves the cursor: one step on press, then auto-repeat.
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
    if (t.right && !held_.right) activateSelection();
    held_ = t;
    return;
  } else {
    const TouchState t = sampleTouch(s);
    // Metà BASSA dello schermo emulato: tap = tasto A (centro) immediato.
    if (t.center) {
      aFlash_ = nowMs ? nowMs : 1;
    } else {
      aFlash_ = 0;
    }
    // Metà ALTA dello schermo emulato: hold ≥ 300 ms = fast skip 3×.
    if (t.top) {
      if (!topHeld_) {
        topHeld_ = true;
        topPressMs_ = nowMs;
        topFired_ = false;
        fastSkip_ = false;
      } else if (!topFired_ &&
                 (uint32_t)(nowMs - topPressMs_) >= 300) {
        topFired_ = true;
        fastSkip_ = true;                      // keep fast-forwarding
      }
    } else {
      topHeld_ = false;
      topFired_ = false;
      fastSkip_ = false;
    }
    // START pill (top left): tap fires START on the emulated joypad
    // immediately — a game button, not an exit.
    if (t.start) {
      startFlash_ = nowMs ? nowMs : 1;
    } else {
      startFlash_ = 0;
    }
    // SELECT pill (top right): hold ≥ 1 s to leave the game.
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
    uint8_t j = 0xFF;
    if (held_.up) j &= ~(1u << 6);
    if (held_.down) j &= ~(1u << 7);
    if (held_.left) j &= ~(1u << 5);
    if (held_.right) j &= ~(1u << 4);
    if (flashActive(aFlash_)) j &= ~(1u << 0);      // A  (BOOT)
    if (flashActive(bFlash_)) j &= ~(1u << 1);      // B  (PWR)
    if (flashActive(startFlash_)) j &= ~(1u << 3);  // START
    // SELECT is not a game button here: it exits to the library.
    sGb->direct.joypad = j;
    // Emulate 1 frame normally, or 3 frames when fast-skipping (centre held).
    uint32_t _t0 = micros();
    gb_run_frame(sGb);
    if (fastSkip_) {
      gb_run_frame(sGb);
      gb_run_frame(sGb);
    } else {
      gb_run_frame(sGb);
    }
    const uint32_t _emu = micros() - _t0;
#if !defined(EMULATOR)
    apuRender(dt);
#endif
    static uint32_t emuSum = 0, emuN = 0, emuReport = 0;
    emuSum += _emu;
    if (++emuN >= 30) {
      const uint32_t nowUs = micros();
      if (nowUs - emuReport > 2000000u) {
        Serial.printf("gbc emu: avg %lu us\n", (unsigned long)(emuSum / emuN));
        emuSum = 0;
        emuN = 0;
        emuReport = nowUs;
      }
    }
    if (saveScheduled_) flushSaveIfNeeded();
  }
}

void GbcScreen::draw(Canvas &c, uint32_t now) {
  if (!open_) return;
  c.fillRectPx(0, 0, SCREEN_W, SCREEN_H, 0x05070B);
  drawChassis(c);
  if (loading_)       drawLoading(c, now);
  else if (browsing_) drawSelector(c, now);
  else                drawPanel(c, now);
  // Separator between panel and controls (tight fit — no black band).
  c.fillRectPx(PANEL_X, PANEL_Y + PANEL_H, PANEL_W, 1, 0x2A3440);
  drawStartSel(c, now);
  drawPad(c);
  // Bottom hints removed: they would collide with the START/SELECT pills.
  // drawHints(c);
}

void GbcScreen::drawChassis(Canvas &c) {
  // The screen is edge to edge; only a one pixel separator is drawn.
  c.fillRectPx(0, PANEL_Y + PANEL_H, PANEL_W, 1, 0x2A3440);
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

void GbcScreen::drawPad(Canvas &c) {
  // D-pad in basso: 4 SOLO tasti direzionali [←][↑][↓][→], fila orizzontale,
  // centrati nello spazio sotto il pannello (y 370..440).
  const int padY0 = 370, padY1 = 440;
  const int padBtnW = 74, padBtnH = 70;
  const int padBtnX[4] = {10, 100, 190, 280};
  const Rgb base = 0x1B222C, lit = 0x2C4A63;
  const float ka = 0.70f;

  const bool heldLeft = held_.left, heldUp = held_.up,
             heldDown = held_.down, heldRight = held_.right;

  for (int i = 0; i < 4; i++) {
    const bool held = (i == 0 && heldLeft) || (i == 1 && heldUp) ||
                      (i == 2 && heldDown) || (i == 3 && heldRight);
    c.fillRectPx(padBtnX[i], padY0, padBtnW, padBtnH,
                 held ? lit : base, held ? 0.92f : ka);
    c.rect(ux((float)padBtnX[i]), uy((float)padY0), uw((float)padBtnW),
           uw((float)padBtnH), uw(1.5f), Paint(0x3A4757, 0.85f));
  }

  // Triangoli direzionali (bianchi), centrati in ogni tasto.
  const Rgb ink = 0xE6EEF7;
  const float cy = (float)(padY0 + padY1) / 2.0f;
  const float triW = 16.0f, triH = 14.0f;

  // ←  (pulsante 0, x=10)
  c.fillTriangle(ux((float)padBtnX[0]) + triW, uy(cy) - triH,
                 ux((float)padBtnX[0]) + triW, uy(cy) + triH,
                 ux((float)padBtnX[0]), uy(cy), Paint(ink, 0.95f));
  // ↑  (pulsante 1, x=100)
  c.fillTriangle(ux((float)padBtnX[1]) + padBtnW / 2.0f, uy(cy) + triH,
                 ux((float)padBtnX[1]) + padBtnW / 2.0f - triW, uy(cy),
                 ux((float)padBtnX[1]) + padBtnW / 2.0f + triW, uy(cy),
                 Paint(ink, 0.95f));
  // ↓  (pulsante 2, x=190)
  c.fillTriangle(ux((float)padBtnX[2]) + padBtnW / 2.0f, uy(cy) - triH,
                 ux((float)padBtnX[2]) + padBtnW / 2.0f - triW, uy(cy),
                 ux((float)padBtnX[2]) + padBtnW / 2.0f + triW, uy(cy),
                 Paint(ink, 0.95f));
  // →  (pulsante 3, x=280)
  c.fillTriangle(ux((float)padBtnX[3]) + padBtnW - triW, uy(cy) - triH,
                 ux((float)padBtnX[3]) + padBtnW - triW, uy(cy) + triH,
                 ux((float)padBtnX[3]) + padBtnW, uy(cy), Paint(ink, 0.95f));
}
// START / SELECT in alto, sovrapposti allo schermo emulato, semitrasparenti.
// START top-left, SELECT top-right. START taps immediately as a game button.
// SELECT holds ≥1 s to exit to the ROM list (progress bar shown below it).
void GbcScreen::drawStartSel(Canvas &c, uint32_t now) {
  const Rgb base = 0x1B222C, lit = 0x2C4A63, rim = 0x3A4757;
  const bool st = startFlash_ != 0 && (uint32_t)(now - startFlash_) < 160;
  const bool se = selectFlash_ != 0 && (uint32_t)(now - selectFlash_) < 160;

  // START: top-left, sovrapposto allo schermo emulato, semitrasparente.
  // Tap = game START button. Flashes while touched.
  c.fillRectPx(10, 10, 90, 40, st ? lit : base, st ? 0.95f : 0.50f);
  c.rect(ux(10), uy(10), uw(90), uw(40), uw(1.2f), Paint(rim, 0.85f));
  textPx(c, 55, 26, "START", 3, st ? 0xFFFFFF : 0xEAF2FA);

  // SELECT: top-right, sovrapposto allo schermo emulato, semitrasparente.
  // Hold ≥1 s to leave the game. Progress bar below it.
  c.fillRectPx(268, 10, 90, 40, se ? lit : base, se ? 0.95f : 0.50f);
  c.rect(ux(268), uy(10), uw(90), uw(40), uw(1.2f), Paint(rim, 0.85f));
  textPx(c, 313, 26, "SELECT", 3, se ? 0xFFFFFF : 0xEAF2FA);
  if (selectHeld_ && !selectFired_) {
    int w = (int)(90 * (millis() - selectPressMs_) / 1000);
    if (w > 90) w = 90;
    c.fillRectPx(268, 48, w, 4, 0x35E0FF, 0.9f);
  }
}

void GbcScreen::drawHints(Canvas &c) {
  textPx(c, SCREEN_W / 2, 402, "A=OK   B=UP", 2, 0xC7D2DE, 0.95f);
  textPx(c, SCREEN_W / 2, 422, "HOLD=HOME", 2, 0x9FB0C0, 0.9f);
}

// Blinking floppy-disk overlay while the ROM is read from the SD card.
void GbcScreen::drawLoading(Canvas &c, uint32_t now) {
  c.fillRectPx(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, 0x05070B);
  const bool on = (now / 250) & 1;
  const Rgb ink = on ? 0xFFFFFF : 0x3A4757;
  // Disk body
  const int dx = PANEL_X + PANEL_W / 2 - 44, dy = PANEL_Y + 48;
  c.fillRectPx(dx, dy, 88, 88, on ? 0xE8EEF7 : 0x141B2B, 0.95f);
  c.fillRectPx(dx + 8, dy + 8, 72, 26, 0x05070B);        // label window
  c.fillRectPx(dx + 58, dy + 52, 22, 28, 0x05070B);      // shutter
  textPx(c, PANEL_X + PANEL_W / 2, dy + 100, "LOADING", 3, ink, on ? 1.0f : 0.7f);
  if (selRow_ >= 0 && selRow_ < romCount_)
    textPx(c, PANEL_X + PANEL_W / 2, dy + 128, roms_[selRow_].name, 2, 0xC7D2DE);
}

void GbcScreen::drawSelector(Canvas &c, uint32_t now) {
  (void)now;
  c.fillRectPx(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, 0x0B0F18);

  const int rowH = 40;
  const int maxVisible = 6;
  int first = scrollOff_;
  if (first < 0) first = 0;
  if (first + maxVisible > romCount_) first = romCount_ - maxVisible;
  if (first < 0) first = 0;
  scrollOff_ = first;

  for (int i = 0; i < maxVisible && (first + i) < romCount_; i++) {
    const RomEntry &e = roms_[first + i];
    const int y = PANEL_Y + 8 + i * rowH;
    const bool sel = (first + i) == selRow_;
    c.fillRectPx(PANEL_X + 8, y, PANEL_W - 16, rowH - 5, sel ? 0x1E4B60 : 0x141B2B);
    if (sel) c.fillRectPx(PANEL_X + 8, y, 6, rowH - 5, 0x35E0FF);
    // dot3 = 15x21 px glyphs on the 1.8" panel, ~16 characters per row.
    char label[22];
    strncpy(label, e.name, sizeof(label) - 1);
    label[sizeof(label) - 1] = '\0';
    textLeft(c, PANEL_X + 30, y + 9, label, 3, sel ? 0xFFFFFF : 0xC7D2DE);
  }

  if (romCount_ == 0)
    textPx(c, PANEL_X + PANEL_W / 2, PANEL_Y + PANEL_H / 2, "NO ROMS", 3,
           0xFF5040);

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
  if (!open_ || !browsing_ || loading_) return;
  // Two phases: the next draw shows the blinking disk, the frame after that
  // performs the blocking read while the overlay stays on the glass.
  loading_ = true;
  pendingLoad_ = true;
  loadStartMs_ = millis();
}


























// Windows emulator of the robot for sparky-amoled.
//
// The sketch runs unmodified on top of mocked Arduino libraries. This window shows
// what the hardware would do: the 368x448 AMOLED screen, and the panel lets you
// play with the sensors. Click on the screen to touch it: a click is a tap, a drag
// is a stroke, keeping it pressed is a long press.
//
//   robot_emu.exe                       interactive
//   robot_emu.exe --script "<steps>"    automated run, e.g. for screenshots:
//        "2:expr=Happy; 4:shot=C:/tmp/happy.png; 5:tap=90,160; 8:quit"
//     steps are time:command[=value]; commands: expr act say tap=x,y stroke
//     hold noise voice=deg wake hour battery charging auto states info
//     app=id (gbc, music...) cmd=gbc:load:0 (the command of the page) shot record quit
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <algorithm>
#include <string>
#include <vector>

// raylib declares a `Gesture` type that clashes with the firmware's Gesture enum
// (Sensors.h). Rename raylib's for the duration of its headers, then restore the name
// so the firmware enum is the one the rest of this file sees.
#define Gesture RAYLIB_Gesture
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#undef Gesture

#include "EmuHw.h"

#include "../Config.h"
#include "../src/brain/Brain.h"
#include "../src/brain/Sensors.h"
#include "../src/face/FaceEngine.h"

// The firmware headers do not pull <Arduino.h> (the emulator supplies its own
// millis()/micros()); give applyInputs() the two constants it needs.
#ifndef LOW
#define LOW 0
#define HIGH 1
#endif

// ---- the sketch ------------------------------------------------------------------
extern void setup();
extern void loop();
extern FaceEngine face;
extern Brain brain;
extern Sensors sensors;
// The firmware's hooks for the scripts: open a page by its API path ("gbc")
// and send it the same commands the web sends ("gbc:load:0", "gbc:a").
extern bool emuOpenApp(const char *apiPath);
extern bool emuAppCommand(const char *apiPath, const char *cmd, const char *arg);

// ---- layout ------------------------------------------------------------------------
static const int WIN_W = 1380, WIN_H = 900;
static const int PANEL_W = 520;
static const int LCD_W = EMU_LCD_W;
static const int LCD_H = EMU_LCD_H;

static const Color BG_TOP = {30, 34, 44, 255};
static const Color BG_BOT = {12, 13, 18, 255};
static const Color PANEL = {20, 22, 29, 255};
static const Color PANEL_2 = {30, 33, 43, 255};
static const Color LINE = {52, 58, 74, 255};
static const Color TXT = {214, 222, 236, 255};
static const Color DIM = {128, 138, 158, 255};
static const Color ACC = {96, 200, 255, 255};
static const Color OK_C = {96, 226, 140, 255};
static const Color WARN = {255, 190, 92, 255};
static const Color HOT = {255, 110, 110, 255};
static const Color VOICE = {178, 140, 255, 255};

static const Color MOOD_COLOR[6] = {
  {150, 200, 255, 255}, {255, 214, 102, 255}, {122, 150, 255, 255},
  {255, 104, 104, 255}, {255, 160, 84, 255},  {178, 140, 255, 255}};

// the shell of the watch: a black rounded case with the glass in the middle and the two
// physical buttons on the RIGHT edge (BOOT above, PWR below, the USB-C in between)
static const Color CASE_COL = {24, 26, 32, 255};
static const Color CASE_EDGE = {54, 59, 70, 255};
static const Color GLASS_OFF = {9, 10, 13, 255};
static const Color SIDE_COL = {46, 50, 60, 255};

// A photo of the real device can be used as the background of the case: put it in
// emulator/assets/device.png and it is drawn instead of the drawn shell. The four
// numbers below say where the display is inside that photo, in percent of its size.
static const float PHOTO_SCREEN_X = 15.0f;  // left edge of the glass
static const float PHOTO_SCREEN_Y = 7.0f;   // top edge of the glass
static const float PHOTO_SCREEN_W = 70.0f;  // width of the glass
static const float PHOTO_SCREEN_H = 85.0f;  // height of the glass
static Texture2D caseTex;
static bool caseHasPhoto = false;

// ---- state of the emulator -----------------------------------------------------------
struct ScriptTouch {
  int kind = 0;  // 0 none, 1 tap, 2 stroke, 3 hold
  double start = 0.0;
  float x = 184, y = 224;
};

struct Sim {
  double time = 0.0;  // simulated seconds
  float speed = 1.0f;
  bool paused = false;
  float hour = 10.0f;
  float voiceDir = 0.0f;      // where the pretend speaker stands, degrees, + = right of the robot
  double voiceUntil = 0.0;    // the speaker is talking until then (simulated seconds)
  double noiseUntil = 0.0;
  double wakeUntil = 0.0;
  float batteryPct = 80.0f;
  bool stateView = true;
  int showSel = 0;
  int hoverNode = -1;
  bool mouseTouch = false;
  ScriptTouch script;
  std::string toast;
  double toastUntil = 0.0;
};

static Sim sim;
static Texture2D lcdTex;
static Color lcdPixels[LCD_W * LCD_H];
static uint32_t spiLast = 0, spiPerSec = 0, framesLast = 0, fps = 0;
static double spiStamp = 0.0;
static Rectangle lcdRect;
static float lcdScale = 1.0f;

static void toast(const std::string &s) {
  sim.toast = s;
  sim.toastUntil = GetTime() + 2.5;
}

static double timeOfDay() {
  double s = fmod(emuHw.rtcBase + emuHw.clockMs / 1000.0, 86400.0);
  return s < 0 ? s + 86400.0 : s;
}

static void setHour(float h) {
  sim.hour = h;
  emuHw.rtcBase = h * 3600.0 - emuHw.clockMs / 1000.0;
}

// ---- pretend sounds ------------------------------------------------------------------------
static void talk(float dirDeg, double seconds = 1.6) {
  sim.voiceDir = dirDeg;
  sim.voiceUntil = sim.time + seconds;
}
static void bang() {
  sim.noiseUntil = sim.time + 0.15;
  sensors.noteNoise(sim.voiceDir, 1.0f);
}
static void wakeWord() {
  sim.wakeUntil = sim.time + 0.6;
  sensors.noteWakeWord(sim.voiceDir);
}

// ---- hardware <-> simulation -----------------------------------------------------------
static void applyInputs() {
  // touch from a script
  if (sim.script.kind && !sim.mouseTouch) {
    double u = sim.time - sim.script.start;
    double len = sim.script.kind == 1 ? 0.12 : (sim.script.kind == 2 ? 0.7 : 1.4);
    if (u >= len) {
      sim.script.kind = 0;
      emuHw.touchDown = false;
    } else {
      emuHw.touchDown = true;
      float x = sim.script.x, y = sim.script.y;
      if (sim.script.kind == 2) x = 90.0f + 180.0f * (float)(u / len), y = 225.0f + 18.0f * sinf((float)u * 9.0f);
      emuHw.touchX = (int)x;
      emuHw.touchY = (int)y;
    }
  }
  emuHw.digitalIn[PIN_TOUCH_INT] = emuHw.touchDown ? LOW : HIGH;

  // the voice keeps arriving in bursts while the pretend speaker talks
  static double nextBurst = 0.0;
  if (sim.time < sim.voiceUntil && sim.time >= nextBurst) {
    nextBurst = sim.time + 0.25;
    sensors.noteVoice(sim.voiceDir, 0.6f + 0.3f * (float)sin(sim.time * 7.0));
  }

  // battery
  emuHw.batteryPct = (int)(sim.batteryPct + 0.5f);
  emuHw.batteryMv = 3300 + (int)(sim.batteryPct * 9.0f);
}

// The glass of the real device has rounded corners: the pixels outside the rounded
// rectangle belong to the black shell around the display, so the emulator cuts them
// off in the framebuffer (the same shape you see on the hardware).
static const int LCD_CORNER_PX = 40;

static bool insideRounded(int x, int y, int w, int h, int r) {
  if (x >= r && x < w - r) return true;
  if (y >= r && y < h - r) return true;
  int cx = (x < r) ? r : w - 1 - r;
  int cy = (y < r) ? r : h - 1 - r;
  int dx = x - cx, dy = y - cy;
  return dx * dx + dy * dy <= r * r;
}

static void lcdToRgb(Color *out) {
  for (int y = 0; y < LCD_H; y++)
    for (int x = 0; x < LCD_W; x++) {
      if (!insideRounded(x, y, LCD_W, LCD_H, LCD_CORNER_PX)) {
        out[y * LCD_W + x] = GLASS_OFF;
        continue;
      }
      uint16_t c = emuHw.lcd[y * LCD_W + x];
      out[y * LCD_W + x] = {(unsigned char)(((c >> 11) & 31) * 255 / 31),
                            (unsigned char)(((c >> 5) & 63) * 255 / 63),
                            (unsigned char)((c & 31) * 255 / 31), 255};
    }
}

static void stepSim(double seconds) {
  const double step = 0.004;
  double end = sim.time + seconds;
  while (sim.time < end) {
    sim.time += step;
    emuHw.clockMs = sim.time * 1000.0;
    applyInputs();
    loop();
  }
}

static void updateLcdTexture() {
  lcdToRgb(lcdPixels);
  UpdateTexture(lcdTex, lcdPixels);
}

static void label(const char *s, int x, int y, Color c = TXT, int size = 10) { DrawText(s, x, y, size, c); }
static bool hit(Rectangle r) { return CheckCollisionPointRec(GetMousePosition(), r); }

static bool button(Rectangle r, const char *text, bool active = false, Color accent = ACC) {
  bool over = hit(r);
  Color bg = active ? Fade(accent, 0.30f) : (over ? Color{44, 49, 64, 255} : PANEL_2);
  DrawRectangleRounded(r, 0.25f, 6, bg);
  DrawRectangleRoundedLines(r, 0.25f, 6, active ? accent : LINE);
  int w = MeasureText(text, 10);
  DrawText(text, (int)(r.x + (r.width - w) / 2), (int)(r.y + (r.height - 10) / 2), 10, active ? WHITE : TXT);
  return over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

static int dragId = 0;
static bool slider(int id, Rectangle r, float *v, float lo, float hi, Color accent = ACC) {
  bool over = hit(r);
  if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) dragId = id;
  if (dragId == id && !IsMouseButtonDown(MOUSE_BUTTON_LEFT)) dragId = 0;
  bool changed = false;
  if (dragId == id) {
    float t = Clamp((GetMousePosition().x - r.x) / r.width, 0.0f, 1.0f);
    *v = lo + (hi - lo) * t;
    changed = true;
  }
  float t = Clamp((*v - lo) / (hi - lo), 0.0f, 1.0f);
  float cy = r.y + r.height / 2;
  DrawRectangleRounded({r.x, cy - 3, r.width, 6}, 1.0f, 4, PANEL_2);
  DrawRectangleRounded({r.x, cy - 3, r.width * t, 6}, 1.0f, 4, Fade(accent, 0.8f));
  DrawCircle((int)(r.x + r.width * t), (int)cy, (over || dragId == id) ? 7.0f : 6.0f, accent);
  return changed;
}

static void bar(Rectangle r, float t, Color c) {
  DrawRectangleRounded(r, 1.0f, 4, PANEL_2);
  if (t > 0.01f) DrawRectangleRounded({r.x, r.y, r.width * Clamp(t, 0.0f, 1.0f), r.height}, 1.0f, 4, c);
}

static void led(int x, int y, bool on, Color c) {
  DrawCircle(x, y, 6, on ? c : Color{46, 50, 62, 255});
  if (on) DrawCircle(x, y, 9, Fade(c, 0.25f));
}

static void section(const char *title, int x, int y, int w) {
  DrawText(title, x, y, 10, DIM);
  int tw = MeasureText(title, 10);
  DrawLine(x + tw + 8, y + 5, x + w, y + 5, LINE);
}

// ---- the device: the case, the glass and the two physical buttons --------------------------------
// The real board (Waveshare ESP32-S3-Touch-AMOLED-1.8) sits in a black rounded case: the glass
// in the middle and, on the RIGHT edge, the two physical buttons - BOOT on top (GPIO0) and PWR
// below (IO expander) - with the USB-C in between. The emulator draws the same shape, so what
// you see here is what the hardware looks like.
struct DeviceGeom {
  Rectangle body;   // the black case
  Rectangle glass;  // the glass of the display
  Rectangle boot;   // hit zone of the BOOT button (right edge, upper)
  Rectangle pwr;    // hit zone of the PWR button (right edge, lower)
  Rectangle usb;    // the USB-C slot on the edge
};
static DeviceGeom dev;

// how long the mouse stays on a button for the long press (matches LAUNCHER_LONG_MS = 500 ms)
static const float SIDE_LONG_S = 0.5f;

struct SidePress { bool down = false; float hold = 0.0f; };
static SidePress gBootPress, gPwrPress;

static void layoutDevice(int viewW, int viewH) {
  // the case is a square that fits the view; the glass keeps the 368x448 ratio of the panel
  float S = fminf((float)viewW - 230.0f, (float)viewH - 130.0f);
  if (S < 260.0f) S = 260.0f;
  float bx = ((float)viewW - S) * 0.5f - 18.0f;  // a little left: the buttons need room on the right
  float by = ((float)viewH - S) * 0.5f + 2.0f;
  dev.body = {bx, by, S, S};

  float gw = S * (caseHasPhoto ? PHOTO_SCREEN_W / 100.0f : 0.70f);
  float gh = caseHasPhoto ? S * (PHOTO_SCREEN_H / 100.0f) : gw * (float)LCD_H / (float)LCD_W;
  float gx = caseHasPhoto ? bx + S * (PHOTO_SCREEN_X / 100.0f) : bx + (S - gw) * 0.5f;
  float gy = caseHasPhoto ? by + S * (PHOTO_SCREEN_Y / 100.0f) : by + (S - gh) * 0.5f;
  dev.glass = {gx, gy, gw, gh};

  // the panel of the device (the touch area), with the rounding of the real glass
  lcdScale = gw / (float)LCD_W;
  lcdRect = dev.glass;

  // the physical buttons on the right edge: BOOT (upper), USB-C (middle), PWR (lower)
  float nubW = S * 0.030f, nubH = S * 0.070f;
  float edge = bx + S;
  float bootY = by + S * 0.30f, pwrY = by + S * 0.70f;
  dev.boot = {edge - nubW, bootY - 13.0f, nubW + 62.0f, 26.0f};
  dev.pwr = {edge - nubW, pwrY - 13.0f, nubW + 62.0f, 26.0f};
  dev.usb = {edge - 3.0f, by + S * 0.5f - nubH * 0.55f, nubW * 0.85f, nubH * 1.1f};
}

// press & release < 0.5s = short, keep mouse down >= 0.5s = long (matches hardware)
static void deviceInput(float dt) {
  auto press = [&](Rectangle z, bool boot, SidePress &st) {
    if (hit(z) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
      st.down = true;
      st.hold = 0.0f;
    }
    if (!st.down) return;
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
      if (st.hold < SIDE_LONG_S) sensors.injectSide(boot, false);
      st.down = false;
      st.hold = 0.0f;
      return;
    }
    st.hold += dt;
    if (st.hold >= SIDE_LONG_S) {
      st.down = false;
      st.hold = 0.0f;
      sensors.injectSide(boot, true);
    }
  };
  press(dev.boot, true, gBootPress);
  press(dev.pwr, false, gPwrPress);
}

static void drawSideButton(Rectangle zone, const char *name, bool pressed) {
  float S = dev.body.width;
  float nubW = S * 0.030f, nubH = S * 0.070f;
  float edge = dev.body.x + dev.body.width;
  float cy = zone.y + zone.height * 0.5f;
  Rectangle nub = {edge - nubW * 0.4f, cy - nubH * 0.5f, nubW, nubH};
  DrawRectangleRounded(nub, 0.5f, 8, pressed ? Color{92, 100, 116, 255} : SIDE_COL);
  DrawRectangleRoundedLines(nub, 0.5f, 8, CASE_EDGE);
  // the name next to the button, so it is clear what you are pressing
  Rectangle chip = {nub.x + nub.width + 8.0f, cy - 9.0f, 40.0f, 18.0f};
  DrawRectangleRounded(chip, 0.3f, 6, Fade(PANEL_2, 0.92f));
  DrawRectangleRoundedLines(chip, 0.3f, 6, LINE);
  int tw = MeasureText(name, 10);
  DrawText(name, (int)(chip.x + (chip.width - tw) * 0.5f), (int)(chip.y + 4), 10, TXT);
}

// draw a texture filling a rectangle, keeping its aspect (the overflow is cropped)
static void drawCover(Texture2D tex, Rectangle dest) {
  float ta = (float)tex.width / (float)tex.height;
  float da = dest.width / dest.height;
  Rectangle src = {0, 0, (float)tex.width, (float)tex.height};
  if (ta > da) {
    float w = (float)tex.height * da;
    src.x = ((float)tex.width - w) * 0.5f;
    src.width = w;
  } else {
    float h = (float)tex.width / da;
    src.y = ((float)tex.height - h) * 0.5f;
    src.height = h;
  }
  DrawTexturePro(tex, src, dest, {0, 0}, 0.0f, WHITE);
}

static void drawDevice(int viewH) {
  float S = dev.body.width;
  const float radius = 0.16f;

  // the shadow on the table
  DrawRectangleRounded({dev.body.x + 5.0f, dev.body.y + 9.0f, S, S}, radius, 10, Fade(BLACK, 0.45f));

  if (caseHasPhoto) {
    // the photo of the real device replaces the drawn shell
    drawCover(caseTex, dev.body);
  } else {
    // the case
    DrawRectangleRounded(dev.body, radius, 10, CASE_COL);
    DrawRectangleRoundedLines(dev.body, radius, 10, CASE_EDGE);

    // the black glass around the display
    float pad = S * 0.022f;
    Rectangle bez = {dev.glass.x - pad, dev.glass.y - pad, dev.glass.width + 2 * pad,
                     dev.glass.height + 2 * pad};
    DrawRectangleRounded(bez, 0.13f, 10, GLASS_OFF);
  }

  // the panel, lit by the backlight
  float light = 0.15f + 0.85f * emuHw.backlight / 255.0f;
  unsigned char k = (unsigned char)(255 * light);
  DrawTexturePro(lcdTex, (Rectangle){0, 0, (float)LCD_W, (float)LCD_H}, lcdRect, (Vector2){0, 0},
                 0.0f, (Color){k, k, k, 255});
  if (emuHw.touchDown) {
    Vector2 p = {lcdRect.x + emuHw.touchX * lcdScale, lcdRect.y + emuHw.touchY * lcdScale};
    DrawCircleV(p, 16, Fade(WHITE, 0.18f));
    DrawCircleLinesV(p, 16, Fade(WHITE, 0.6f));
  }

  // the USB-C slot and the two buttons on the edge
  DrawRectangleRounded(dev.usb, 0.5f, 8, Color{6, 7, 10, 255});
  drawSideButton(dev.boot, "BOOT", gBootPress.down);
  drawSideButton(dev.pwr, "PWR", gPwrPress.down);

  label("click screen = tap   drag = pet   hold = clock   BOOT/PWR: press = short, hold = long",
        18, viewH - 36, DIM);
}

static void drawPanel(int x0, int winH) {
  DrawRectangle(x0, 0, PANEL_W, winH, PANEL);
  DrawLine(x0, 0, x0, winH, LINE);
  const int x = x0 + 16, w = PANEL_W - 32;
  int y = 12;

  DrawText("SPARKY AMOLED", x, y, 20, TXT);
  DrawText("Waveshare ESP32-S3-Touch-AMOLED-1.8 V2 emulator", x + 140, y + 8, 10, DIM);
  const char *clock = TextFormat("%s  t=%.1fs  x%.0f", sim.paused ? "PAUSED" : "running", sim.time, sim.speed);
  label(clock, x + w - MeasureText(clock, 10), y + 8, sim.paused ? WARN : DIM);
  y += 34;

  // ---- state
  section("STATE", x, y, w);
  y += 14;
  uint8_t mood = brain.mood();
  label("mood", x, y, DIM);
  label(Expressions::moodName(brain.mood()), x + 40, y, MOOD_COLOR[mood]);
  label("doing", x + 130, y, DIM);
  label(brain.autonomous() ? brain.activityName() : "manual (auto off)", x + 170, y, brain.autonomous() ? TXT : WARN);
  label("mode", x + 300, y, DIM);
  label(TextFormat("#%u", (unsigned)mood), x + 340, y, TXT);
  if (brain.night()) label("NIGHT", x + 420, y, VOICE);
  y += 14;
  label("face", x, y, DIM);
  if (face.actActive()) {
    label(TextFormat("act %s  %.1f / %.1f s", face.act()->name, face.actTime(), face.act()->duration), x + 40, y, ACC);
  } else {
    std::string route = Expressions::name(face.current());
    if (face.busy()) {
      if (face.moving()) route += std::string(" > ") + Expressions::name(face.heading());
      for (int i = face.pathPosition(); i < face.pathLength(); i++) route += std::string(" > ") + Expressions::name(face.pathNode(i));
    }
    label(route.c_str(), x + 40, y, face.busy() ? ACC : TXT);
  }
  y += 14;
  label("why", x, y, DIM);
  label(brain.reason(), x + 40, y, DIM);
  y += 14;
  label("social", x, y, DIM);
  bar({(float)x + 40, (float)y + 2, 160, 6}, brain.social(), MOOD_COLOR[0]);
  label("annoy", x + 230, y, DIM);
  bar({(float)x + 270, (float)y + 2, 160, 6}, brain.annoy() / 1.2f, MOOD_COLOR[3]);
  y += 16;

  // ---- acts
  {
    int total = Acts::count();
    label("act", x, y + 7, DIM);
    if (button({(float)x + 30, (float)y, 24, 22}, "<")) sim.showSel = (sim.showSel + total - 1) % total;
    const ActDef &a = Acts::get(sim.showSel);
    label(TextFormat("%d/%d  %s", sim.showSel + 1, total, a.name), x + 62, y + 1, TXT);
    label(TextFormat("%.1f s, starts on %s", a.duration, a.base < EX_COUNT ? Expressions::name(a.base) : "any face"),
          x + 62, y + 12, DIM);
    if (button({(float)x + w - 100, (float)y, 24, 22}, ">")) sim.showSel = (sim.showSel + 1) % total;
    if (button({(float)x + w - 70, (float)y, 70, 22}, "PLAY [0]")) brain.forceAct(sim.showSel);
    y += 30;
  }

  // ---- sensors
  section("SENSORS", x, y, w);
  y += 14;
  const SensorState &s = sensors.state();
  const int row = 24;

  led(x + 8, y + 10, sim.time < sim.voiceUntil, VOICE);
  label("Microphones", x + 22, y + 5, TXT);
  label("ES8311 x2", x + 90, y + 5, DIM);
  if (button({(float)x + 160, (float)y, 70, 20}, "talk [V]", false, VOICE)) talk(sim.voiceDir);
  if (button({(float)x + 236, (float)y, 70, 20}, "bang [S]", false, WARN)) bang();
  if (button({(float)x + 312, (float)y, 76, 20}, "Hi ESP [W]", false, OK_C)) wakeWord();
  label(s.soundDirValid ? TextFormat("%+.0f deg", s.soundDir) : "-", x + 396, y + 5, s.soundDirValid ? TXT : DIM);
  y += row;
  label("from", x + 22, y + 5, DIM);
  slider(1, {(float)x + 160, (float)y, 160, 20}, &sim.voiceDir, -180.0f, 180.0f, VOICE);
  label(TextFormat("%+.0f deg   level %.2f", sim.voiceDir, s.soundLevel), x + 332, y + 5, TXT);
  y += row;

  led(x + 8, y + 10, s.touching, OK_C);
  label("Touch", x + 22, y + 5, TXT);
  label("CST816S", x + 90, y + 5, DIM);
  label(s.touching ? TextFormat("%.0f,%.0f", s.touchX, s.touchY) : "none", x + 160, y + 5, s.touching ? TXT : DIM);
  if (button({(float)x + 332, (float)y, 80, 20}, "clock  [I]")) brain.requestInfo();
  y += row;

  led(x + 8, y + 10, s.battery.valid, s.battery.low ? HOT : OK_C);
  label("Battery", x + 22, y + 5, TXT);
  label("AXP2101", x + 90, y + 5, DIM);
  slider(2, {(float)x + 160, (float)y, 160, 20}, &sim.batteryPct, 0.0f, 100.0f,
         sim.batteryPct <= BATTERY_LOW_PCT ? HOT : OK_C);
  if (button({(float)x + 332, (float)y, 80, 20}, emuHw.charging ? "charging [C]" : "on battery [C]", emuHw.charging, ACC))
    emuHw.charging = !emuHw.charging;
  label(s.battery.valid ? TextFormat("%d%% %.2fV", s.battery.percent, s.battery.millivolts / 1000.0f) : "-", x + 420, y + 5, DIM);
  y += row;

  double tod = timeOfDay();
  label("Clock", x + 22, y + 5, TXT);
  label("PCF85063A", x + 90, y + 5, DIM);
  float h = (float)(tod / 3600.0);
  if (slider(3, {(float)x + 160, (float)y, 160, 20}, &h, 0.0f, 23.99f, VOICE)) setHour(h);
  label(TextFormat("%02d:%02d", (int)(tod / 3600), (int)fmod(tod / 60, 60)), x + 332, y + 5, TXT);
  y += row + 2;

  DrawLine(x, y, x0 + PANEL_W - 16, y, LINE);
  y += 8;
  label("1-9 faces  TAB next  [ ] act  0 play  Y yes  U no  H hola  A auto  V talk  S bang  W wake word", x, y, DIM);
  y += 13;
  label("B BOOT  N PWR  (Shift = long)   I clock  C charger  Q states  R record  P shot  F fast  ENTER pause", x, y, DIM);
  y += 13;
  label("UP/DOWN: speed  SHIFT+TAB: prev face  (voice direction: the slider in SENSORS)", x, y, DIM);
}

// ---- mouse: touch the screen ---------------------------------------------------------------------
static void mouse() {
  Vector2 m = GetMousePosition();
  bool inside = m.x >= lcdRect.x && m.x <= lcdRect.x + lcdRect.width &&
                m.y >= lcdRect.y && m.y <= lcdRect.y + lcdRect.height;
  if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && inside) sim.mouseTouch = true;
  if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
    if (sim.mouseTouch) emuHw.touchDown = false;
    sim.mouseTouch = false;
  }
  if (sim.mouseTouch) {
    emuHw.touchDown = true;
    emuHw.touchX = (int)Clamp((m.x - lcdRect.x) / lcdScale, 0.0f, LCD_W - 1.0f);
    emuHw.touchY = (int)Clamp((m.y - lcdRect.y) / lcdScale, 0.0f, LCD_H - 1.0f);
  }
}

// ---- script (automated runs) --------------------------------------------------------------------
struct Step {
  double t;
  std::string cmd, val;
  bool done = false;
};

static std::vector<Step> parseScript(const char *s) {
  std::vector<Step> out;
  std::string all = s;
  size_t pos = 0;
  while (pos < all.size()) {
    size_t end = all.find(';', pos);
    if (end == std::string::npos) end = all.size();
    std::string item = all.substr(pos, end - pos);
    pos = end + 1;
    size_t a = item.find_first_not_of(" \t");
    if (a == std::string::npos) continue;
    item = item.substr(a);
    size_t colon = item.find(':');
    if (colon == std::string::npos) continue;
    Step st;
    st.t = atof(item.substr(0, colon).c_str());
    std::string rest = item.substr(colon + 1);
    size_t eq = rest.find('=');
    st.cmd = rest.substr(0, eq);
    st.val = eq == std::string::npos ? "" : rest.substr(eq + 1);
    while (!st.val.empty() && st.val.back() == ' ') st.val.pop_back();
    while (!st.cmd.empty() && st.cmd.back() == ' ') st.cmd.pop_back();
    out.push_back(st);
  }
  std::stable_sort(out.begin(), out.end(), [](const Step &a, const Step &b) { return a.t < b.t; });
  return out;
}

static std::string pendingShot;
static bool wantQuit = false;

static void runStep(const Step &st) {
  const char *v = st.val.c_str();
  if (st.cmd == "expr") {
    uint8_t e = Expressions::find(v);
    if (e != EX_NONE) brain.force(e, 600000);
    else fprintf(stderr, "script: unknown expression %s\n", v);
  } else if (st.cmd == "act") {
    int a = Acts::find(v);
    if (a >= 0) brain.forceAct(a);
    else fprintf(stderr, "script: unknown act %s\n", v);
  } else if (st.cmd == "say") brain.say(v);
  else if (st.cmd == "tap" || st.cmd == "hold") {
    sim.script.kind = st.cmd == "tap" ? 1 : 3;
    sim.script.start = sim.time;
    sim.script.x = 184, sim.script.y = 224;
    sscanf(v, "%f,%f", &sim.script.x, &sim.script.y);
  } else if (st.cmd == "stroke") {
    sim.script.kind = 2;
    sim.script.start = sim.time;
  } else if (st.cmd == "noise" || st.cmd == "sound") bang();
  else if (st.cmd == "voice") talk((float)atof(v));
  else if (st.cmd == "wake") wakeWord();
  else if (st.cmd == "hour") setHour((float)atof(v));
  else if (st.cmd == "battery") sim.batteryPct = (float)atof(v);
  else if (st.cmd == "charging") emuHw.charging = atoi(v) != 0;
  else if (st.cmd == "auto") brain.setAutonomous(atoi(v) != 0);
  else if (st.cmd == "states") sim.stateView = atoi(v) != 0;
  else if (st.cmd == "info") brain.requestInfo();
  else if (st.cmd == "app") {
    if (!emuOpenApp(v)) fprintf(stderr, "script: unknown app %s\n", v);
  } else if (st.cmd == "cmd") {
    // The command of a page: "gbc:load:0" (the page, the command, the argument) or
    // "a" (the command for the page that is on the glass). The page is named like
    // in the web URL ("/api/app/gbc").
    std::string page, cmd = st.val, arg;
    size_t colon = st.val.find(':');
    if (colon != std::string::npos) {
      page = st.val.substr(0, colon);
      std::string rest = st.val.substr(colon + 1);
      colon = rest.find(':');
      if (colon != std::string::npos) {
        cmd = rest.substr(0, colon);
        arg = rest.substr(colon + 1);
      } else {
        cmd = rest;
      }
    }
    if (!emuAppCommand(page.c_str(), cmd.c_str(), arg.c_str()))
      fprintf(stderr, "script: command failed: %s\n", st.val.c_str());
  } else if (st.cmd == "shot") pendingShot = st.val;
  else if (st.cmd == "quit") wantQuit = true;
  else fprintf(stderr, "script: unknown command %s\n", st.cmd.c_str());
}

// ---- input --------------------------------------------------------------------------------------
static void handleKeys() {
  static const uint8_t FAV[9] = {EX_NORMAL, EX_HAPPY, EX_SAD, EX_ANGRY, EX_SURPRISED,
                                  EX_ASLEEP, EX_LOVE,  EX_DIZZY, EX_LAUGH};
  for (int i = 0; i < 9; i++)
    if (IsKeyPressed(KEY_ONE + i)) brain.force(FAV[i], 12000);
  int total = Acts::count();
  if (IsKeyPressed(KEY_ZERO)) brain.forceAct(sim.showSel);
  if (IsKeyPressed(KEY_LEFT_BRACKET)) sim.showSel = (sim.showSel + total - 1) % total;
  if (IsKeyPressed(KEY_RIGHT_BRACKET)) sim.showSel = (sim.showSel + 1) % total;
  if (IsKeyPressed(KEY_Y)) brain.forceAct(Acts::find("Yes"));
  if (IsKeyPressed(KEY_U)) brain.forceAct(Acts::find("No"));
  if (IsKeyPressed(KEY_H)) brain.say("HOLA!");
  if (IsKeyPressed(KEY_TAB)) {
    int d = (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) ? EX_COUNT - 1 : 1;
    brain.force((uint8_t)((face.target() + d) % EX_COUNT), 12000);
  }
  if (IsKeyPressed(KEY_A)) {
    brain.setAutonomous(!brain.autonomous());
    toast(brain.autonomous() ? "autonomous behaviour ON" : "autonomous behaviour OFF");
  }
  if (IsKeyPressed(KEY_V)) talk(sim.voiceDir);
  if (IsKeyPressed(KEY_S)) bang();
  if (IsKeyPressed(KEY_W)) wakeWord();
  if (IsKeyPressed(KEY_I)) brain.requestInfo();
  if (IsKeyPressed(KEY_C)) emuHw.charging = !emuHw.charging;
  if (IsKeyPressed(KEY_Q)) sim.stateView = !sim.stateView;
  if (IsKeyPressed(KEY_R)) { /* GIF recording not implemented in this minimal version */ }
  if (IsKeyPressed(KEY_P)) {
    MakeDirectory("captures");
    time_t t = time(nullptr);
    char name[96];
    strftime(name, sizeof(name), "captures/shot_%Y%m%d_%H%M%S.png", localtime(&t));
    pendingShot = name;
  }
  // the speed of the simulation: F cycles it, UP/DOWN step it
  static const float SPEEDS[] = {0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f};
  auto stepSpeed = [&](int dir) {
    int i = 0;
    for (int k = 0; k < 6; k++)
      if (fabsf(SPEEDS[k] - sim.speed) < 0.01f) i = k;
    sim.speed = SPEEDS[(i + dir + 6) % 6];
  };
  if (IsKeyPressed(KEY_F) || IsKeyPressed(KEY_UP)) stepSpeed(1);
  if (IsKeyPressed(KEY_DOWN)) stepSpeed(-1);
  if (IsKeyPressed(KEY_ENTER)) sim.paused = !sim.paused;
  // the physical side buttons: B = BOOT, N = PWR; hold Shift for the long press
  if (IsKeyPressed(KEY_B)) sensors.injectSide(true, IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT));
  if (IsKeyPressed(KEY_N)) sensors.injectSide(false, IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT));
}

// -------------------------------------------------------------------------------------------------
static std::vector<Step> script;  // --script steps
static bool scripted = false;

static void frameOnce() {
  int winW = GetScreenWidth(), winH = GetScreenHeight();
  int viewW = winW - PANEL_W;
  int viewH = winH;
  // the case, the glass and the buttons: computed before the input, so the mouse
  // knows where the screen and the physical buttons are
  layoutDevice(viewW, viewH);

  if (scripted) {
    double until = sim.time + 1.0 / 30.0;
    for (auto &st : script) {
      if (!st.done) {
        until = st.t;
        break;
      }
    }
    if (until > sim.time) stepSim(until - sim.time);
    for (auto &st : script) {
      if (!st.done && st.t <= sim.time + 1e-6) {
        st.done = true;
        runStep(st);
        if (!pendingShot.empty() || wantQuit) break;
      }
    }
    bool left = false;
    for (auto &st : script) left |= !st.done;
    if (!left && pendingShot.empty() && sim.script.kind == 0) wantQuit = true;
  } else {
    handleKeys();
    mouse();
    deviceInput(GetFrameTime());
    if (!sim.paused) stepSim(fmin(GetFrameTime(), 0.05f) * sim.speed);
  }

  if (sim.time - spiStamp >= 0.5) {
    spiPerSec = (uint32_t)((emuHw.spiBytes - spiLast) / (sim.time - spiStamp));
    fps = (uint32_t)((emuHw.lcdUpdates - framesLast) / (sim.time - spiStamp));
    spiLast = emuHw.spiBytes;
    framesLast = emuHw.lcdUpdates;
    spiStamp = sim.time;
  }
  updateLcdTexture();

  BeginDrawing();
  ClearBackground(BG_BOT);
  DrawRectangleGradientV(0, 0, viewW, winH, BG_TOP, BG_BOT);
  drawDevice(viewH);
  if (GetTime() < sim.toastUntil) {
    int tw = MeasureText(sim.toast.c_str(), 20);
    DrawRectangleRounded({(float)(viewW - tw) / 2 - 14, (float)viewH - 70, (float)tw + 28, 34}, 0.4f, 6, Fade(BLACK, 0.7f));
    label(sim.toast.c_str(), (viewW - tw) / 2, viewH - 63, WHITE, 20);
  }
  drawPanel(viewW, winH);

  if (!pendingShot.empty()) {
    rlDrawRenderBatchActive();
    Image shot = LoadImageFromScreen();
    ExportImage(shot, pendingShot.c_str());
    UnloadImage(shot);
    if (!scripted) toast("saved " + pendingShot);
    pendingShot.clear();
  }
  EndDrawing();
}

int main(int argc, char **argv) {
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--script") && i + 1 < argc) script = parseScript(argv[++i]);
  }
  scripted = !script.empty();

  SetTraceLogLevel(LOG_WARNING);
  SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE);
  InitWindow(WIN_W, WIN_H, "Sparky AMOLED - Waveshare ESP32-S3-Touch-AMOLED-1.8 V2 emulator");
  SetWindowMinSize(1100, 760);
  SetTargetFPS(60);
  SetExitKey(KEY_NULL);
  ChangeDirectory(GetApplicationDirectory());

  Image img = GenImageColor(LCD_W, LCD_H, BLACK);
  lcdTex = LoadTextureFromImage(img);
  UnloadImage(img);
  SetTextureFilter(lcdTex, TEXTURE_FILTER_BILINEAR);

  // optional: a photo of the real device (assets/device.png next to the exe) is used as
  // the background of the case, with the glass drawn on top of it
  if (FileExists("assets/device.png")) {
    caseTex = LoadTexture("assets/device.png");
    caseHasPhoto = true;
    SetTextureFilter(caseTex, TEXTURE_FILTER_BILINEAR);
  }

  // the clock of the robot starts at the time of the PC
  {
    time_t t = time(nullptr);
    struct tm *tmv = localtime(&t);
    setHour(tmv->tm_hour + tmv->tm_min / 60.0f + tmv->tm_sec / 3600.0f);
    emuHw.rtcDay = tmv->tm_mday;
    emuHw.rtcMonth = tmv->tm_mon + 1;
    emuHw.rtcYear = tmv->tm_year + 1900;
  }
  applyInputs();
  setup();
  sim.time = emuHw.clockMs / 1000.0;

  while (!WindowShouldClose() && !wantQuit) frameOnce();

  UnloadTexture(lcdTex);
  if (caseHasPhoto) UnloadTexture(caseTex);
  CloseWindow();
  return 0;
}
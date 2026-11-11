#include "Settings.h"

#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../Config.h"

// ---- the values ---------------------------------------------------------------------------
const char *const Settings::VOICES[] = {"Puck", "Charon", "Kore", "Fenrir", "Aoede", "Leda", "Orus", "Zephyr"};
const int Settings::VOICE_COUNT = 8;
const uint8_t Settings::TALK_END_S[] = {10, 20, 30, 60};
const int Settings::TALK_END_COUNT = 4;

#ifdef EMULATOR
void Settings::load() {
  volume = SPEAKER_VOLUME;
  wakeWord = WAKE_WORD != 0;
  for (int i = 0; i < VOICE_COUNT; i++)
    if (!strcmp(VOICES[i], GEMINI_VOICE)) voice = (uint8_t)i;
}
void Settings::save() const { Serial.println("settings: saved (emulator: in memory only)"); }
#else
#include <Preferences.h>

void Settings::load() {
  volume = SPEAKER_VOLUME;
  wakeWord = WAKE_WORD != 0;
  for (int i = 0; i < VOICE_COUNT; i++)
    if (!strcmp(VOICES[i], GEMINI_VOICE)) voice = (uint8_t)i;
  Preferences p;
  if (!p.begin("cfg", true)) return;  // nothing saved yet
  volume = p.getUChar("vol", volume);
  brightness = p.getUChar("bright", brightness);
  voice = p.getUChar("voice", voice) % VOICE_COUNT;
  wakeWord = p.getBool("wake", wakeWord);
  sounds = p.getBool("sounds", sounds);
  autonomous = p.getBool("auto", autonomous);
  talkEnd = p.getUChar("talkend", talkEnd) % TALK_END_COUNT;
  imuEnabled = p.getBool("imu", imuEnabled);
  audioEnabled = p.getBool("aud", audioEnabled);
  p.end();
}

void Settings::save() const {
  Preferences p;
  if (!p.begin("cfg", false)) return;
  p.putUChar("vol", volume);
  p.putUChar("bright", brightness);
  p.putUChar("voice", voice);
  p.putBool("wake", wakeWord);
  p.putBool("sounds", sounds);
  p.putBool("auto", autonomous);
  p.putUChar("talkend", talkEnd);
  p.putBool("imu", imuEnabled);
  p.putBool("aud", audioEnabled);
  p.end();
  Serial.println("settings: saved");
}
#endif

// ---- the screen ---------------------------------------------------------------------------
namespace {
// FACE UNITS, like the original: the 128 unit wide stage is centred on (64, 40).
// The drawing API takes face units, so pixel values here would put the whole
// menu off the right edge of the glass.
const float CX = DISC_CX, CY = DISC_CY;
const Rgb ROW_BG = 0x1E2534, ROW_HOT = 0x2F6F8A;
const float ROW0_Y = 15.0f, ROW_PITCH = 10.0f, ROW_H = 9.0f;
const char *const LABELS[] = {"Volume", "Bright", "Voice", "Wi-Fi", "Hi ESP", "Sounds", "Auto", "IMU", "Audio", "Talk end"};
const int PAGES = (SettingsScreen::ITEM_COUNT + 4) / 5;

float rowHalf(float y) {
  float d = y + ROW_H * 0.5f - CY;
  float r = DISC_R;
  if (d * d > r * r) return 0;
  return sqrtf(r * r - d * d) - 5.0f;
}
}  // namespace

void SettingsScreen::open() {
  open_ = true;
  page_ = 0;
  hot_ = -1;
  cursor_ = 0;
  flashItem_ = -1;
  lastTouchMs_ = millis();
}

void SettingsScreen::close() {
  if (!open_) return;
  open_ = false;
  if (cfg_) cfg_->save();
}

void SettingsScreen::moveCursor(int d) {
  if (!open_) return;
  int next = cursor_ + d;
  if (next < 0) next = 0;
  if (next >= ITEM_COUNT) next = ITEM_COUNT - 1;
  if (next == cursor_) return;
  cursor_ = next;
  page_ = cursor_ / PER_PAGE;
  hot_ = cursor_;
  flashItem_ = -1;
  lastTouchMs_ = millis();
}

void SettingsScreen::activateCursor(int dir) {
  if (!open_ || !cfg_) return;
  // WIFI row opens the network setup through the change callback. change() also
  // persists every modification to NVS in real time.
  change(cursor_, dir);
}

int SettingsScreen::rowAt(float x, float y) const {
  (void)x;
  if (y >= 65.0f && y < 76.0f) return -2;
  for (int i = 0; i < PER_PAGE; i++) {
    float y0 = ROW0_Y + i * ROW_PITCH;
    if (y >= y0 - 0.5f && y < y0 + ROW_H + 0.5f) {
      int item = page_ * PER_PAGE + i;
      return item < ITEM_COUNT ? item : -1;
    }
  }
  return -1;
}

void SettingsScreen::change(int item, int dir) {
  Settings &c = *cfg_;
  switch (item) {
    case VOLUME: c.volume = (uint8_t)constrain((int)c.volume + dir * 10, 0, 100); break;
    case BRIGHTNESS: c.brightness = (uint8_t)constrain((int)c.brightness + dir * 10, 20, 100); break;
    case VOICE: c.voice = (uint8_t)((c.voice + Settings::VOICE_COUNT + dir) % Settings::VOICE_COUNT); break;
    case WAKE: c.wakeWord = !c.wakeWord; break;
    case SOUNDS: c.sounds = !c.sounds; break;
    case AUTONOMOUS: c.autonomous = !c.autonomous; break;
    case IMU: c.imuEnabled = !c.imuEnabled; break;
    case AUDIO: c.audioEnabled = !c.audioEnabled; break;
    case TALK_END: c.talkEnd = (uint8_t)((c.talkEnd + Settings::TALK_END_COUNT + dir) % Settings::TALK_END_COUNT); break;
    default: break;
  }
  flashItem_ = item;
  flashUntil_ = millis() + 400;
  cursor_ = item;
  hot_ = item;
  page_ = item / PER_PAGE;
  if (onChange_) onChange_((Item)item);
  // Real-time persistence: every change is written to NVS immediately.
  if (cfg_) cfg_->save();
}

void SettingsScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_ || !cfg_) return;
  // Hold or 30 s of inactivity → close + save.
  if (s.gesture == G_HOLD || nowMs - lastTouchMs_ > 30000) {
    close();
    return;
  }
  // Reset the activity timer whenever the user interacts (touch or new gesture).
  if (s.touching || s.gesture != G_NONE) lastTouchMs_ = nowMs;
  hot_ = s.touching ? rowAt(s.touchX, s.touchY) : -1;
  // Swipe navigation: vertical swipe scrolls between pages; ignore repeats
  // within SWIPE_COOLDOWN_MS so the user can't accidentally page-flip dozens
  // of times while dragging their finger around the glass.
  if (s.gesture == G_SWIPE_DOWN) {
    if ((int32_t)(nowMs - lastSwipeMs_) >= 0) {
      flashItem_ = -1;
      page_ = (page_ + 1) % PAGES;
      cursor_ = page_ * PER_PAGE;
      lastSwipeMs_ = nowMs + SWIPE_COOLDOWN_MS;
      Serial.println("settings: swipe down");
    }
    return;
  }
  if (s.gesture == G_SWIPE_UP) {
    if ((int32_t)(nowMs - lastSwipeMs_) >= 0) {
      flashItem_ = -1;
      page_ = (page_ + PAGES - 1) % PAGES;
      cursor_ = page_ * PER_PAGE;
      lastSwipeMs_ = nowMs + SWIPE_COOLDOWN_MS;
      Serial.println("settings: swipe up");
    }
    return;
  }
  if (s.gesture != G_TAP) return;
  int item = rowAt(s.gestureX, s.gestureY);
  if (item == -2) {
    page_ = (page_ + 1) % PAGES;
  } else if (item == WIFI) {
    if (onChange_) onChange_(WIFI);  // the caller closes this screen and opens the Wi-Fi setup
  } else if (item >= 0) {
    // left half: less / previous, right half: more / next
    change(item, s.gestureX < CX ? -1 : 1);
  }
}

void SettingsScreen::valueText(int item, char *out, int n) const {
  const Settings &c = *cfg_;
  switch (item) {
    case VOLUME: snprintf(out, n, "%d%%", c.volume); break;
    case BRIGHTNESS: snprintf(out, n, "%d%%", c.brightness); break;
    case VOICE: snprintf(out, n, "%s", c.voiceName()); break;
    case WIFI: snprintf(out, n, "%s", wifiOk_ ? "ok >" : "no >"); break;
    case WAKE: snprintf(out, n, "%s", c.wakeWord ? "yes" : "no"); break;
    case SOUNDS: snprintf(out, n, "%s", c.sounds ? "yes" : "no"); break;
    case AUTONOMOUS: snprintf(out, n, "%s", c.autonomous ? "yes" : "no"); break;
    case IMU: snprintf(out, n, "%s", c.imuEnabled ? "yes" : "no"); break;
    case AUDIO: snprintf(out, n, "%s", c.audioEnabled ? "yes" : "no"); break;
    case TALK_END: snprintf(out, n, "%d s", Settings::TALK_END_S[c.talkEnd % Settings::TALK_END_COUNT]); break;
    default: out[0] = 0; break;
  }
}

void SettingsScreen::draw(Canvas &c, uint32_t nowMs) {
  c.clear();
  if (!cfg_) return;
  c.textCentered(CX, 3.5f, "SETTINGS", 1, INK_GRAY);
  for (int i = 0; i < PER_PAGE; i++) {
    int item = page_ * PER_PAGE + i;
    if (item >= ITEM_COUNT) break;
    float y = ROW0_Y + i * ROW_PITCH;
    float half = rowHalf(y);
    int selected = (hot_ >= 0 ? hot_ : cursor_);
    c.fillRoundRect(CX - half, y, half * 2.0f, ROW_H, 2.5f, Paint(selected == item ? ROW_HOT : ROW_BG));
    c.text(CX - half + 3.5f, y + 0.8f, LABELS[item], 1, INK_WHITE);
    char v[16];
    valueText(item, v, sizeof(v));
    bool flash = item == flashItem_ && (int32_t)(flashUntil_ - nowMs) > 0;
    bool toggle = item == WAKE || item == SOUNDS || item == AUTONOMOUS;
    Rgb color = flash ? INK_CYAN : (toggle ? (strcmp(v, "yes") ? INK_ORANGE : INK_MINT) : INK_SKY);
    if (item == WIFI) color = wifiOk_ ? INK_MINT : INK_ORANGE;
    float vw = Canvas::textWidth(v, 1);
    c.text(CX + half - 3.5f - vw, y + 0.8f, v, 1, color);
  }
  // page button and hints
  c.fillRoundRect(CX - 20.0f, 66.0f, 40.0f, 9.0f, 3.0f, Paint(ROW_BG));
  char t[16];
  snprintf(t, sizeof(t), "%d/%d >", page_ + 1, PAGES);
  c.textCentered(CX, 66.8f, t, 1, INK_SKY);
  c.textCentered(CX, 77.0f, "left - / right +", 1, INK_GRAY);
  c.textCentered(CX, 84.5f, "hold: close", 1, INK_GRAY);
}

#include "Settings.h"

#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../Config.h"
#include "UiKit.h"
#include "UiTheme.h"

// ---- the values ---------------------------------------------------------------------------
const char *const Settings::VOICES[] = {"Puck", "Charon", "Kore", "Fenrir", "Aoede", "Leda", "Orus", "Zephyr"};
const int Settings::VOICE_COUNT = 8;
const uint8_t Settings::TALK_END_S[] = {10, 20, 30, 60};
const int Settings::TALK_END_COUNT = 4;
uint32_t Settings::sVersion_ = 0;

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
  // Reset to the compiled defaults first: load() can be called more than once (web
  // reload), and without this every key missing from NVS would keep the value it had
  // in RAM from the previous load instead of falling back to the default.
  volume = SPEAKER_VOLUME;
  brightness = 100;
  wakeWord = WAKE_WORD != 0;
  sounds = true;
  autonomous = true;
  talkEnd = 1;
  imuEnabled = false;
  audioEnabled = true;
  mp3Volume = 60;
  csvLog = false;
  for (int i = 0; i < VOICE_COUNT; i++)
    if (!strcmp(VOICES[i], GEMINI_VOICE)) voice = (uint8_t)i;
  Preferences p;
  if (!p.begin("cfg", true)) return;  // nothing saved yet: defaults stand
  volume = p.getUChar("vol", volume);
  brightness = p.getUChar("bright", brightness);
  voice = p.getUChar("voice", voice) % VOICE_COUNT;
  wakeWord = p.getBool("wake", wakeWord);
  sounds = p.getBool("sounds", sounds);
  autonomous = p.getBool("auto", autonomous);
  talkEnd = p.getUChar("talkend", talkEnd) % TALK_END_COUNT;
  imuEnabled = p.getBool("imu", imuEnabled);
  audioEnabled = p.getBool("aud", audioEnabled);
  mp3Volume = p.getUChar("mp3vol", mp3Volume);
  csvLog = p.getBool("csv", csvLog);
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
  p.putUChar("mp3vol", mp3Volume);
  p.putBool("csv", csvLog);
  p.end();
  sVersion_++;  // the web service caches these: tell it to re-read
  Serial.println("settings: saved");
}
#endif

// ---- the screen ---------------------------------------------------------------------------
// The page is one cursor-driven list, exactly like the launcher: the entries are
// grouped under category titles, the cursor moves over the entries only, and the
// view scrolls to keep it visible. No page flipping, no hidden taps.
namespace {

struct RowDef {
  int8_t item;           // SettingsScreen::Item, or -1 for a category title
  const char *label;
};

const RowDef kRows[] = {
    {-1, "Audio"},
    {SettingsScreen::VOLUME, "Volume (volto)"},
    {SettingsScreen::BRIGHTNESS, "Bright"},
    {SettingsScreen::SOUNDS, "Sounds"},
    {SettingsScreen::TALK_END, "Talk end"},
    {-1, "Assistente"},
    {SettingsScreen::VOICE, "Voice"},
    {SettingsScreen::WAKE, "Hi ESP"},
    {SettingsScreen::AUTONOMOUS, "Auto"},
    {SettingsScreen::AUDIO, "Audio reactions"},
    {SettingsScreen::IMU, "IMU"},
    {-1, "Rete"},
    {SettingsScreen::WIFI, "Wi-Fi"},
    {-1, "Sistema"},
    {SettingsScreen::CSV, "CSV log (SD)"},
};
const int kRowCount = (int)(sizeof(kRows) / sizeof(kRows[0]));

const float kTop = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
const float kPitch = UiTheme::ROW_H + 1.0f;
const float kHeaderH = 9.0f;

int rowY(int row) { return (int)(kTop + row * kPitch); }

}  // namespace

void SettingsScreen::open() {
  open_ = true;
  drawn_ = false;
  hot_ = -1;
  flashItem_ = -1;
  lastTouchMs_ = millis();
  cursor_ = 0;
  while (cursor_ < kRowCount && kRows[cursor_].item < 0) cursor_++;  // first real entry
  page_ = 0;
}

void SettingsScreen::close() {
  if (!open_) return;
  open_ = false;
  if (cfg_) cfg_->save();
}

void SettingsScreen::moveCursor(int d) {
  if (!open_) return;
  int i = cursor_;
  for (int guard = 0; guard < kRowCount; guard++) {
    i += d;
    if (i < 0) i = kRowCount - 1;
    if (i >= kRowCount) i = 0;
    if (kRows[i].item >= 0) break;  // skip category titles
  }
  if (i == cursor_) return;
  cursor_ = i;
  hot_ = cursor_;
  flashItem_ = -1;
  lastTouchMs_ = millis();
  page_ = cursor_;
}

void SettingsScreen::activateCursor(int dir) {
  if (!open_ || !cfg_) return;
  if (cursor_ < 0 || cursor_ >= kRowCount) return;
  // WIFI row opens the network setup through the change callback. change() also
  // persists every modification to NVS in real time.
  change(kRows[cursor_].item, dir);
}

int SettingsScreen::rowAt(float x, float y) const {
  (void)x;
  for (int i = 0; i < kRowCount; i++) {
    float y0 = kTop + i * kPitch;
    if (y >= y0 && y < y0 + UiTheme::ROW_H) return i;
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
    case CSV: c.csvLog = !c.csvLog; break;
    default: break;
  }
  flashItem_ = item;
  flashUntil_ = millis() + 400;
  hot_ = cursor_;
  if (onChange_) onChange_((Item)item);
  // Real-time persistence: every change is written to NVS immediately.
  if (cfg_) cfg_->save();
}

void SettingsScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_ || !cfg_) return;
  // Hold anywhere on the glass = home (the same meaning as a long press on a side
  // button). No inactivity timeout: a page the user opened stays until he closes it.
  if (s.gesture == G_HOLD) {
    close();
    return;
  }
  if (s.touching || s.gesture != G_NONE) lastTouchMs_ = nowMs;

  if (s.gesture == G_SWIPE_UP || s.gesture == G_SWIPE_DOWN) {
    if ((uint32_t)(nowMs - lastSwipeMs_) >= UiTheme::SWIPE_COOLDOWN_MS) {
      lastSwipeMs_ = nowMs;
      moveCursor(s.gesture == G_SWIPE_UP ? 1 : -1);
    }
    return;
  }

  if (s.gesture != G_TAP) return;
  int row = rowAt(s.gestureX, s.gestureY);
  if (row < 0) return;
  if (kRows[row].item < 0) return;  // a category title does nothing
  cursor_ = row;
  page_ = cursor_;
  if (kRows[row].item == WIFI) {
    if (onChange_) onChange_(WIFI);  // the caller closes this screen and opens the Wi-Fi setup
    return;
  }
  // left half: less / previous, right half: more / next
  change(kRows[row].item, s.gestureX < UiTheme::W * 0.5f ? -1 : 1);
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
    case CSV: snprintf(out, n, "%s", c.csvLog ? "yes" : "no"); break;
    default: out[0] = 0; break;
  }
}

void SettingsScreen::draw(Canvas &c, uint32_t nowMs) {
  c.clear();
  if (!cfg_) return;
  bool flash = (flashItem_ >= 0 && (int32_t)(flashUntil_ - nowMs) > 0);
  // Static list: redraw only when the cursor, the page or a value flash changes.
  if (drawn_ && dCursor_ == cursor_ && dPage_ == page_ && dFlash_ == flash) return;
  drawn_ = true;
  dCursor_ = cursor_;
  dPage_ = page_;
  dFlash_ = flash;
  UiKit::beginPage(c);
  UiKit::header(c, "IMPOSTAZIONI");

  // Keep the cursor on screen: the list scrolls by whole rows.
  int first = 0;
  while (first < cursor_ && (kTop + (cursor_ - first) * kPitch + UiTheme::ROW_H) > UiTheme::BOTTOM - 2.0f) first++;
  scroll_ = first;

  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;

  for (int i = scroll_; i < kRowCount; i++) {
    float y = kTop + (i - scroll_) * kPitch;
    if (y > UiTheme::BOTTOM - 2.0f) break;
    if (kRows[i].item < 0) {
      // Category title: no card, small caps, an accent tick on the left.
      c.fillRoundRect(x + 1.0f, y + 2.0f, 1.4f, UiTheme::ROW_H - 4.0f, 0.7f, Paint(UiTheme::ACCENT, 0.7f));
      c.text(x + 5.0f, y + (UiTheme::ROW_H - Canvas::textHeight(UiTheme::TEXT_MD)) * 0.5f, kRows[i].label,
             UiTheme::TEXT_MD, Paint(UiTheme::ACCENT, 0.9f));
      continue;
    }

    int item = kRows[i].item;
    char v[16];
    valueText(item, v, sizeof(v));
    bool selected = (i == cursor_);
    UiKit::listRow(c, x, y, w, UiTheme::ROW_H, kRows[i].label, v, selected, UiKit::ICON_NONE,
                   valueColor(item, v), 1.0f);

    if (item == flashItem_ && (int32_t)(flashUntil_ - nowMs) > 0) {
      c.fillRoundRect(x, y, w, UiTheme::ROW_H, UiTheme::ROW_R, Paint(UiTheme::ACCENT, 0.12f));
    }
  }

  UiKit::footer(c, "tap: cambia  -  swipe: scorri");
}

// Colour of a value: cyan when it flashes, green/orange for yes/no, sky otherwise.
Rgb SettingsScreen::valueColor(int item, const char *v) const {
  if (item == flashItem_ && (int32_t)(flashUntil_ - millis()) > 0) return UiTheme::ACCENT;
  if (item == WAKE || item == SOUNDS || item == AUTONOMOUS || item == IMU || item == AUDIO || item == CSV)
    return strcmp(v, "yes") ? UiTheme::MUTED : UiTheme::OK;
  if (item == WIFI) return wifiOk_ ? UiTheme::OK : UiTheme::WARN;
  return UiTheme::TEXT;
}
#include "Settings.h"

#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../Config.h"
#include "../app/Config.h"
#include "../core/I18n.h"
#include "UiKit.h"
#include "UiTheme.h"

// ---- the values ---------------------------------------------------------------------------
const char *const Settings::VOICES[] = {"Puck", "Charon", "Kore", "Fenrir", "Aoede", "Leda", "Orus", "Zephyr"};
const int Settings::VOICE_COUNT = 8;
const uint8_t Settings::TALK_END_S[] = {10, 20, 30, 60};
const int Settings::TALK_END_COUNT = 4;
const uint8_t Settings::PTT_MAX_S[] = {10, 20, 30, 60};
const int Settings::PTT_MAX_COUNT = 4;
// Power management: the first entry is "never" in both tables.
const uint16_t Settings::IDLE_DIM_MIN[] = {0, 1, 2, 5, 10, 15};
const int Settings::IDLE_DIM_COUNT = 6;
const uint16_t Settings::IDLE_OFF_MIN[] = {0, 5, 10, 30, 60};
const int Settings::IDLE_OFF_COUNT = 5;
// The Wi-Fi radio timeout, counted from the screen going dark: 0 = never.
const uint16_t Settings::WIFI_OFF_MIN[] = {0, 1, 2, 5, 10, 15, 30};
const int Settings::WIFI_OFF_COUNT = 7;
// The news page needs at least one source out of the box; the users add their own in
// /feeds.json ([{"name":"…","url":"…"}]).
const char *const Settings::DEFAULT_FEED_NAME = "Hacker News";
const char *const Settings::DEFAULT_FEED_URL = "https://hnrss.org/frontpage";

#ifdef EMULATOR
void Settings::load() {
  volume = SPEAKER_VOLUME;
  wakeWord = WAKE_WORD != 0;
  for (int i = 0; i < VOICE_COUNT; i++)
    if (!strcmp(VOICES[i], GEMINI_VOICE)) voice = (uint8_t)i;
}
void Settings::save() const { Serial.println("settings: saved (emulator: in memory only)"); }
#else
void Settings::load() {
  // Back to the compiled defaults first: Config::loadSystem() overlays /system.json on top
  // of what it is given, so without this a second load (the web settings reload) would
  // keep the previous values for every key that is missing from the file.
  *this = Settings();
  // One-time: the previous firmware kept everything in a single file (or in a single
  // binary blob); it is split into the four JSON files before the system group is read.
  Config::migrateLegacy();
  Config::loadSystem(*this);
}

void Settings::save() const { Config::saveSystem(*this); }
#endif

// ---- the screen ---------------------------------------------------------------------------
// The page is one cursor-driven list, exactly like the launcher: the entries are
// grouped under category titles, the cursor moves over the entries only, and the
// view scrolls to keep it visible. No page flipping, no hidden taps.
namespace {

struct RowDef {
  int8_t item;  // SettingsScreen::Item, or -1 for a category title
  Str label;    // a key of core/I18n.h: the label follows the language
};

const RowDef kRows[] = {
    {-1, Str::SEC_AUDIO},
    {SettingsScreen::VOLUME, Str::SET_VOLUME},
    {SettingsScreen::BRIGHTNESS, Str::SET_BRIGHT},
    {SettingsScreen::SOUNDS, Str::SET_SOUNDS},
    {SettingsScreen::TALK_END, Str::SET_TALK_END},
    {SettingsScreen::PTT_MAX, Str::SET_PTT_MAX},
    {-1, Str::SEC_ASSISTANT},
    {SettingsScreen::VOICE, Str::SET_VOICE},
    {SettingsScreen::WAKE, Str::SET_WAKE},
    {SettingsScreen::AUTONOMOUS, Str::SET_AUTO},
    {SettingsScreen::AUDIO, Str::SET_AUDIO},
    {SettingsScreen::IMU, Str::SET_IMU},
    {-1, Str::SEC_NET},
    {SettingsScreen::WIFI, Str::SET_WIFI},
    {SettingsScreen::WIFI_OFF, Str::SET_WIFI_OFF},
    {SettingsScreen::NOTIFY, Str::SET_NOTIFY},
    {SettingsScreen::NOTIFY_TTS, Str::SET_NOTIFY_TTS},
    {-1, Str::SEC_SYSTEM},
    {SettingsScreen::DIM, Str::SET_DIM},
    {SettingsScreen::SCREEN_OFF, Str::SET_OFF},
    {SettingsScreen::CSV, Str::SET_CSV},
    {SettingsScreen::BLE, Str::SET_BLE},
    {SettingsScreen::ECO, Str::SET_ECO},
    {SettingsScreen::WIFI_SLEEP, Str::SET_WIFI_SLEEP},
    {SettingsScreen::LANG, Str::SET_LANG},
    {-1, Str::SEC_STATUSBAR},
    {SettingsScreen::ST_BATT, Str::SET_ST_BATT},
    {SettingsScreen::ST_NET, Str::SET_ST_NET},
    {SettingsScreen::ST_ACT, Str::SET_ST_ACT},
    {SettingsScreen::ST_PWR, Str::SET_ST_PWR},
    {SettingsScreen::MIC_ALWAYS, Str::SET_MIC_HOME},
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
  // No wrap-around: from the first entry "previous" stays there (wrapping to the last
  // row scrolled the whole list to the bottom, which reads as "it moved up and then came
  // back down").
  int i = cursor_ + (d > 0 ? 1 : -1);
  if (i < 0) i = 0;
  if (i >= kRowCount) i = kRowCount - 1;
  // A category title is not a stop: take the closest real entry in the same direction.
  while (i >= 0 && i < kRowCount && kRows[i].item < 0) i += (d > 0 ? 1 : -1);
  if (i < 0 || i >= kRowCount) {
    // The edge was a header: stay where we are.
    return;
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
  // Same mapping as the draw: the visible list starts at `scroll_`, so the hit test used
  // to land on a row that was no longer on the glass once the page had scrolled.
  for (int i = scroll_; i < kRowCount; i++) {
    float y0 = kTop + (i - scroll_) * kPitch;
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
    case PTT_MAX: c.pttMax = (uint8_t)((c.pttMax + Settings::PTT_MAX_COUNT + dir) % Settings::PTT_MAX_COUNT); break;
    case CSV: c.csvLog = !c.csvLog; break;
    case BLE: c.bleEnabled = !c.bleEnabled; break;
    case DIM:
      c.idleDim = (uint8_t)((c.idleDim + Settings::IDLE_DIM_COUNT + dir) % Settings::IDLE_DIM_COUNT);
      break;
    case SCREEN_OFF:
      c.idleOff = (uint8_t)((c.idleOff + Settings::IDLE_OFF_COUNT + dir) % Settings::IDLE_OFF_COUNT);
      break;
    case ST_BATT: c.statusBattery = !c.statusBattery; break;
    case ST_NET: c.statusNet = !c.statusNet; break;
    case ST_ACT: c.statusActivity = !c.statusActivity; break;
    case ST_PWR: c.statusPower = !c.statusPower; break;
    case MIC_ALWAYS: c.micAlways = !c.micAlways; break;
    case ECO: c.eco = !c.eco; break;
    case WIFI_SLEEP: c.wifiSleep = !c.wifiSleep; break;
    case WIFI_OFF:
      c.wifiOff = (uint8_t)((c.wifiOff + Settings::WIFI_OFF_COUNT + dir) % Settings::WIFI_OFF_COUNT);
      break;
    case NOTIFY: c.notifySys = !c.notifySys; break;
    case NOTIFY_TTS: c.notifyTts = !c.notifyTts; break;
    case LANG:
      // Live switch: the labels of this very page redraw in the new language (the
      // flash below forces one redraw).
      c.lang = (uint8_t)((c.lang + 1) % (uint8_t)Lang::COUNT);
      langSet(c.lang);
      drawn_ = false;  // the labels change: repaint this page now
      break;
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
    case WAKE: snprintf(out, n, "%s", T(c.wakeWord ? Str::YES : Str::NO)); break;
    case SOUNDS: snprintf(out, n, "%s", T(c.sounds ? Str::YES : Str::NO)); break;
    case AUTONOMOUS: snprintf(out, n, "%s", T(c.autonomous ? Str::YES : Str::NO)); break;
    case IMU: snprintf(out, n, "%s", T(c.imuEnabled ? Str::YES : Str::NO)); break;
    case AUDIO: snprintf(out, n, "%s", T(c.audioEnabled ? Str::YES : Str::NO)); break;
    case TALK_END: snprintf(out, n, "%d s", Settings::TALK_END_S[c.talkEnd % Settings::TALK_END_COUNT]); break;
    case PTT_MAX: snprintf(out, n, "%d s", Settings::PTT_MAX_S[c.pttMax % Settings::PTT_MAX_COUNT]); break;
    case CSV: snprintf(out, n, "%s", T(c.csvLog ? Str::YES : Str::NO)); break;
    case BLE: snprintf(out, n, "%s", T(c.bleEnabled ? Str::ON : Str::OFF)); break;
    case DIM: {
      int m = Settings::IDLE_DIM_MIN[c.idleDim % Settings::IDLE_DIM_COUNT];
      if (m == 0) snprintf(out, n, "%s", T(Str::NEVER));
      else snprintf(out, n, "%d min", m);
      break;
    }
    case SCREEN_OFF: {
      int m = Settings::IDLE_OFF_MIN[c.idleOff % Settings::IDLE_OFF_COUNT];
      if (m == 0) snprintf(out, n, "%s", T(Str::NEVER));
      else snprintf(out, n, "%d min", m);
      break;
    }
    case ST_BATT: snprintf(out, n, "%s", T(c.statusBattery ? Str::ON : Str::OFF)); break;
    case ST_NET: snprintf(out, n, "%s", T(c.statusNet ? Str::ON : Str::OFF)); break;
    case ST_ACT: snprintf(out, n, "%s", T(c.statusActivity ? Str::ON : Str::OFF)); break;
    case ST_PWR: snprintf(out, n, "%s", T(c.statusPower ? Str::ON : Str::OFF)); break;
    case MIC_ALWAYS: snprintf(out, n, "%s", T(c.micAlways ? Str::YES : Str::NO)); break;
    case ECO: snprintf(out, n, "%s", T(c.eco ? Str::ON : Str::OFF)); break;
    case WIFI_SLEEP: snprintf(out, n, "%s", T(c.wifiSleep ? Str::ON : Str::OFF)); break;
    case WIFI_OFF: {
      int m = Settings::WIFI_OFF_MIN[c.wifiOff % Settings::WIFI_OFF_COUNT];
      if (m == 0) snprintf(out, n, "%s", T(Str::NEVER));
      else snprintf(out, n, "%d min", m);
      break;
    }
    // The language names stay in their own language ("Italiano", "English").
    case LANG: snprintf(out, n, "%s", T(c.lang ? Str::LANG_EN : Str::LANG_IT)); break;
    case NOTIFY: snprintf(out, n, "%s", T(c.notifySys ? Str::ON : Str::OFF)); break;
    case NOTIFY_TTS: snprintf(out, n, "%s", T(c.notifyTts ? Str::ON : Str::OFF)); break;
    default: out[0] = 0; break;
  }
}

void SettingsScreen::draw(Canvas &c, uint32_t nowMs) {
  if (!cfg_) return;
  bool flash = (flashItem_ >= 0 && (int32_t)(flashUntil_ - nowMs) > 0);
  // Static list: redraw only when the cursor, the page or a value flash changes.
  // The check comes FIRST and returns WITHOUT touching the canvas: the old code cleared
  // it before the check, so every frame that had nothing new pushed a blank page and the
  // settings were visible only for the single frame in which something changed.
  if (drawn_ && dCursor_ == cursor_ && dPage_ == page_ && dFlash_ == flash) return;
  drawn_ = true;
  dCursor_ = cursor_;
  dPage_ = page_;
  dFlash_ = flash;
  UiKit::beginPage(c);
  UiKit::header(c, T(Str::TITLE_SETTINGS));

  // Keep the cursor on screen: the list scrolls by whole rows.
  int first = 0;
  while (first < cursor_ && (kTop + (cursor_ - first) * kPitch + UiTheme::ROW_H) > UiTheme::LIST_BOTTOM) first++;
  scroll_ = first;

  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;

  for (int i = scroll_; i < kRowCount; i++) {
    float y = kTop + (i - scroll_) * kPitch;
    // The whole card must stay above the footer: checking only its top let the last row
    // slide under the hint and the button bar.
    if (y + UiTheme::ROW_H > UiTheme::LIST_BOTTOM) break;
    if (kRows[i].item < 0) {
      // Category title: no card, small caps, an accent tick on the left.
      c.fillRoundRect(x + 1.0f, y + 2.0f, 1.4f, UiTheme::ROW_H - 4.0f, 0.7f, Paint(UiTheme::ACCENT, 0.7f));
      c.text(x + 5.0f, y + (UiTheme::ROW_H - Canvas::textHeight(UiTheme::TEXT_MD)) * 0.5f, T(kRows[i].label),
             UiTheme::TEXT_MD, Paint(UiTheme::ACCENT, 0.9f));
      continue;
    }

    int item = kRows[i].item;
    char v[16];
    valueText(item, v, sizeof(v));
    bool selected = (i == cursor_);
    UiKit::listRow(c, x, y, w, UiTheme::ROW_H, T(kRows[i].label), v, selected, UiKit::ICON_NONE,
                   valueColor(item, v), 1.0f);

    if (item == flashItem_ && (int32_t)(flashUntil_ - nowMs) > 0) {
      c.fillRoundRect(x, y, w, UiTheme::ROW_H, UiTheme::ROW_R, Paint(UiTheme::ACCENT, 0.12f));
    }
  }

  UiKit::footer(c, T(Str::FOOTER_TAP));
}

// Colour of a value: cyan when it flashes, green/orange for yes/no, sky otherwise.
// The colour is decided from the setting itself, not from the text: the text changes
// with the language, the meaning does not.
Rgb SettingsScreen::valueColor(int item, const char *v) const {
  (void)v;
  if (item == flashItem_ && (int32_t)(flashUntil_ - millis()) > 0) return UiTheme::ACCENT;
  const Settings &c = *cfg_;
  switch (item) {
    case WAKE: return c.wakeWord ? UiTheme::OK : UiTheme::MUTED;
    case SOUNDS: return c.sounds ? UiTheme::OK : UiTheme::MUTED;
    case AUTONOMOUS: return c.autonomous ? UiTheme::OK : UiTheme::MUTED;
    case IMU: return c.imuEnabled ? UiTheme::OK : UiTheme::MUTED;
    case AUDIO: return c.audioEnabled ? UiTheme::OK : UiTheme::MUTED;
    case CSV: return c.csvLog ? UiTheme::OK : UiTheme::MUTED;
    case MIC_ALWAYS: return c.micAlways ? UiTheme::OK : UiTheme::MUTED;
    case BLE: return c.bleEnabled ? UiTheme::OK : UiTheme::MUTED;
    case ECO: return c.eco ? UiTheme::OK : UiTheme::MUTED;
    case WIFI_SLEEP: return c.wifiSleep ? UiTheme::OK : UiTheme::MUTED;
    case WIFI: return wifiOk_ ? UiTheme::OK : UiTheme::WARN;
    default: return UiTheme::TEXT;
  }
}
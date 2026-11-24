#include "AssistantScreen.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "../../Config.h"
#include "Settings.h"
#include "UiKit.h"
#include "UiTheme.h"
#include "../net/Net.h"
#include "../voice/GeminiLive.h"

// ---------------------------------------------------------------------------------
void AssistantScreen::open() {
  open_ = true;
  cursor_ = 0;
  drawn_ = false;
}

void AssistantScreen::move(int d) {
  cursor_ = (cursor_ + d + ROW_COUNT) % ROW_COUNT;
  drawn_ = false;
}

void AssistantScreen::activate() {
  if (!gemini_ || !cfg_) return;
  switch (cursor_) {
    case ROW_SESSION:
      // A short tap toggles the session; the state line shows what happened.
      if (gemini_->active()) gemini_->stop();
      else gemini_->start();
      break;
    case ROW_VOICE: {
      cfg_->voice = (uint8_t)((cfg_->voice + 1) % Settings::VOICE_COUNT);
      gemini_->setVoice(cfg_->voiceName());
      cfg_->save();
      break;
    }
    default:
      break;  // the other rows are read-only
  }
}

// ---------------------------------------------------------------------------------
void AssistantScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;
  if (s.gesture == G_SWIPE_UP || s.gesture == G_SWIPE_DOWN) {
    if ((uint32_t)(nowMs - lastSwipeMs_) >= UiTheme::SWIPE_COOLDOWN_MS) {
      lastSwipeMs_ = nowMs;
      move(s.gesture == G_SWIPE_UP ? 1 : -1);
    }
    return;
  }
  if (s.gesture == G_TAP) {
    // Tap on a row selects it; tap again (or the right button) acts on it.
    const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
    const float pitch = UiTheme::ROW_H + UiTheme::ROW_GAP;
    for (int i = 0; i < ROW_COUNT; i++) {
      float y = top + i * pitch;
      if (s.gestureX >= UiTheme::MARGIN && s.gestureX <= UiTheme::W - UiTheme::MARGIN && s.gestureY >= y &&
          s.gestureY < y + UiTheme::ROW_H) {
        if (cursor_ == i) activate();
        else cursor_ = i;
        return;
      }
    }
  }
}

// ---------------------------------------------------------------------------------
void AssistantScreen::draw(Canvas &c, uint32_t nowMs) {
  (void)nowMs;
  bool playing = gemini_ && gemini_->active();
  int st = playing ? (gemini_->connected() ? 2 : 1) : 0;
  if (drawn_ && dCursor_ == cursor_ && dState_ == st) return;  // nothing moved
  drawn_ = true;
  dCursor_ = cursor_;
  dState_ = st;
  UiKit::beginPage(c);
  UiKit::header(c, "ASSISTENTE");

  char value[24];
  const char *session;
  Rgb sessionColor;
  if (!gemini_) {
    session = "n/d";
    sessionColor = UiTheme::MUTED;
  } else if (gemini_->active()) {
    session = gemini_->connected() ? "live" : "connecting";
    sessionColor = gemini_->connected() ? UiTheme::OK : UiTheme::WARN;
  } else {
    session = "spenta";
    sessionColor = UiTheme::MUTED;
  }

  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H + UiTheme::ROW_GAP;

  UiKit::listRow(c, x, top, w, UiTheme::ROW_H, "Sessione", session, cursor_ == ROW_SESSION,
                 UiKit::ICON_ASSISTANT, sessionColor);
  UiKit::listRow(c, x, top + pitch, w, UiTheme::ROW_H, "Voce", cfg_ ? cfg_->voiceName() : "-",
                 cursor_ == ROW_VOICE, UiKit::ICON_NONE, UiTheme::ACCENT);

  bool hasKey = gemini_ && gemini_->apiKey() && gemini_->apiKey()[0];
  UiKit::listRow(c, x, top + pitch * 2, w, UiTheme::ROW_H, "API key", hasKey ? "ok" : "manca",
                 cursor_ == ROW_KEY, UiKit::ICON_NONE, hasKey ? UiTheme::OK : UiTheme::WARN);

  const char *net = Net::state() == NetState::CONNECTED   ? "connected"
                    : Net::state() == NetState::CONNECTING ? "connecting"
                    : Net::state() == NetState::SCANNING   ? "searching"
                    : Net::state() == NetState::FAILED     ? "fail"
                                                           : "idle";
  snprintf(value, sizeof(value), "%.18s", net);
  UiKit::listRow(c, x, top + pitch * 3, w, UiTheme::ROW_H, "Wi-Fi", value, cursor_ == ROW_NET, UiKit::ICON_NONE,
                 Net::connected() ? UiTheme::OK : (Net::state() == NetState::FAILED ? UiTheme::ERR : UiTheme::WARN));

  // "gemini-2.0-flash-exp" is 21 characters; only ~9 fit next to a label. The provider
  // prefix and the "-exp" tag are the least useful parts, so the row reads
  // "Model  2.0-flash" — the whole thing, not a cut.
  char model[24];
  const char *m = GEMINI_MODEL;
  if (!strncmp(m, "gemini-", 7)) m += 7;
  snprintf(model, sizeof(model), "%s", m);
  char *tag = strstr(model, "-exp");
  if (tag) *tag = 0;
  UiKit::listRow(c, x, top + pitch * 4, w, UiTheme::ROW_H, "Model", model, cursor_ == ROW_MODEL,
                 UiKit::ICON_NONE, UiTheme::MUTED);

  UiKit::footer(c, "tap: avvia");
}
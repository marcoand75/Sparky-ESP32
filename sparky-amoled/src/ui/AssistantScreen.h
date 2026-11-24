// "Assistente AI": the state of the voice assistant at a glance, and the two things
// worth doing from the glass (start/stop a conversation, change the voice).
// The full configuration (API key, profiles, endpoints) stays in the web UI.
#ifndef UI_ASSISTANTSCREEN_H
#define UI_ASSISTANTSCREEN_H

#include <stdint.h>

#include "../brain/Sensors.h"
#include "../core/Canvas.h"

class GeminiLive;
struct Settings;

class AssistantScreen {
 public:
  void begin(GeminiLive *gemini, Settings *settings) {
    gemini_ = gemini;
    cfg_ = settings;
  }
  void open();
  void close() { open_ = false; }
  bool active() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  void move(int d);
  void activate();

  int cursor() const { return cursor_; }

 private:
  enum Row : uint8_t { ROW_SESSION = 0, ROW_VOICE, ROW_KEY, ROW_NET, ROW_MODEL, ROW_COUNT };

  GeminiLive *gemini_ = nullptr;
  Settings *cfg_ = nullptr;
  bool open_ = false;
  int cursor_ = 0;
  uint32_t lastSwipeMs_ = 0;
  bool drawn_ = false;
  int dCursor_ = -1;
  int dState_ = -1;
};

#endif
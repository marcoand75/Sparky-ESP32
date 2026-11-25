// The settings of the robot: what is in RAM and what is on the SD card.
//
// They are split in four small JSON files, one per group, so that a change writes only the
// group it belongs to (a few hundred bytes) instead of a single 4.3 KB document:
//
//   /system.json   the scalars and the switches (always in RAM: the loop needs them)
//   /wifi.json     the saved networks (Net owns one: it needs it to join a network)
//   /feeds.json    the news sources (loaded when the News page opens, freed when it closes)
//   /streams.json  the cameras (loaded when the Stream page opens, freed when it closes)
//
// The groups that are not in use are not in RAM at all: the pages and the web handlers
// allocate a store only while they need it and free it afterwards, so the internal heap
// stays free and unfragmented.
#ifndef UI_SETTINGS_H
#define UI_SETTINGS_H

#include <stdint.h>

#include "../brain/Sensors.h"
#include "../core/Canvas.h"

// One Wi-Fi network the robot may join. The list lives in /wifi.json: the user can add a
// network from a PC by editing the file, and the robot tries them in order until one
// answers.
struct SavedNet {
  char ssid[33] = {0};
  char pass[65] = {0};
};
constexpr int NET_MAX = 8;

// The Wi-Fi list as it is stored in /wifi.json. Net owns one for as long as it runs: it
// needs the credentials to join a network, so this is a group that is really in use.
struct NetworkStore {
  SavedNet networks[NET_MAX];
  uint8_t networkCount = 0;
  char wifiLast[33] = {0};
};

// One news source of the News page ("feeds" in /feeds.json): a name and an RSS/Atom URL.
struct FeedSrc {
  char name[20] = {0};
  char url[100] = {0};
};
constexpr int FEED_MAX = 4;

// The news sources, loaded when the News page is opened and freed when it is closed.
struct FeedStore {
  FeedSrc feeds[FEED_MAX];
  uint8_t feedCount = 0;
};

// One camera stream the Stream page can open: an MJPEG stream or a JPEG snapshot URL,
// with optional HTTP basic credentials. Stored in /streams.json.
struct StreamSrc {
  char name[20] = {0};
  char url[110] = {0};
  char user[24] = {0};
  char pass[32] = {0};
};
constexpr int STREAM_MAX = 16;

// The camera list, loaded when the Stream page (or a web handler) needs it.
struct StreamStore {
  StreamSrc streams[STREAM_MAX];
  uint8_t streamCount = 0;
};

// The scalars and the switches: the only group that is always in RAM, because the loop, the
// face, the audio and the screens read them on every frame. It costs ~40 bytes.
struct Settings {
  // The initialisers below are the defaults: Config::loadSystem() starts from a fresh
  // Settings and overlays what was saved, so a missing key falls back to these.
  uint8_t volume = SPEAKER_VOLUME;  // 0..100 - the face and its sounds (codec DAC)
  uint8_t brightness = 100;         // 20..100 %
  uint8_t voice = 0;                // index in Settings::VOICES
  bool wakeWord = WAKE_WORD != 0;   // listens for "Hi ESP"
  bool sounds = true;               // the chirps of the face
  bool autonomous = true;           // looks around, plays, sleeps on its own
  uint8_t talkEnd = 1;              // index in Settings::TALK_END_S
  uint8_t pttMax = 2;               // index in Settings::PTT_MAX_S (max PTT recording)
  bool imuEnabled = false;          // react to tilt / shake (default off for testing)
  bool audioEnabled = true;         // react to sounds / voice (default on)
  // Two different volumes: the face has its own, the MP3 player has another one,
  // so listening to music does not change how loud the robot talks.
  uint8_t mp3Volume = 60;   // 0..100 - the MP3 player, persisted
  bool csvLog = false;      // write /metrics/events.csv on the SD (off by default)
  bool bleEnabled = false;  // BLE peripheral on boot (off: it costs internal RAM)

  // ---- power management ------------------------------------------------------------
  // Minutes of inactivity before the low-power state (CPU 80 MHz, brightness reduced)
  // and before the screen turns off. 0 = never: the first entry of both tables is 0.
  // Eco halves the frame rate (30 -> 15 fps); Wi-Fi modem sleep trades a little latency
  // for a real drop in the radio's idle current.
  bool eco = false;
  bool wifiSleep = true;
  uint8_t idleDim = 2;  // index in IDLE_DIM_MIN (default 2 min)
  uint8_t idleOff = 0;  // index in IDLE_OFF_MIN (default: never)
  // Wi-Fi radio off: minutes counted from the screen going dark (0 = never). The
  // radio comes back with the screen, through the usual scan/retry.
  uint8_t wifiOff = 0;  // index in WIFI_OFF_MIN
  // The discharge rate the device measured on itself, %/hour (0 = never learned). The
  // PMU has no usable current sensor: Battery.cpp learns this from the percent slope
  // and saves it here, so the estimate is right from the first frame after a boot.
  uint8_t battRate = 0;
  // The interface language: an index in Lang (core/I18n.h). 0 = Italiano, 1 = English.
  uint8_t lang = 0;
  // The language of the web page, independent of the glass (the user may want the page
  // in English and the robot in Italian). Same indexes as Lang.
  uint8_t webLang = 0;
  // Notifications on the balloon: system messages (Wi-Fi, battery, errors) and the
  // voice for them. notifyMask is a bit per category (1 net, 2 power, 4 error, 8 info).
  bool notifySys = true;
  bool notifyTts = false;
  uint8_t notifyMask = 0x0F;
  // Proactivity: the robot speaks on its own now and then (0 off, 1 low, 2 medium,
  // 3 high), with the lines of a persona (0 Sparky, 1 formal, 2 simple) and, optionally,
  // read aloud. It never interrupts a conversation, music or a dark screen.
  uint8_t proact = 0;
  bool proactTts = false;
  uint8_t persona = 0;

  // ---- status bar ------------------------------------------------------------------
  // What the top of the home screen shows. Every item is optional: the glass is small and
  // the user decides what deserves the space.
  bool statusBattery = true;   // cell + percentage, top left
  bool statusNet = true;       // the Wi-Fi fan, top right
  bool statusActivity = true;  // the wifi/chip pulses next to it
  bool statusPower = true;     // a leaf while the robot is in low power
  bool micAlways = false;      // the microphone icon on the home even when idle

  static const char *const VOICES[];
  static const int VOICE_COUNT;
  static const uint8_t TALK_END_S[];
  static const int TALK_END_COUNT;
  static const uint8_t PTT_MAX_S[];   // 10, 20, 30, 60 seconds (max PTT recording)
  static const int PTT_MAX_COUNT;
  static const uint16_t IDLE_DIM_MIN[];  // 0, 1, 2, 5, 10, 15 minutes (0 = mai)
  static const int IDLE_DIM_COUNT;
  static const uint16_t IDLE_OFF_MIN[];  // 0, 5, 10, 30, 60 minutes (0 = mai)
  static const uint16_t WIFI_OFF_MIN[];  // 0, 1, 2, 5, 10, 15, 30 minutes (0 = mai)
  static const int WIFI_OFF_COUNT;
  static const int IDLE_OFF_COUNT;
  static const char *const DEFAULT_FEED_NAME;
  static const char *const DEFAULT_FEED_URL;

  const char *voiceName() const { return VOICES[voice % VOICE_COUNT]; }
  uint32_t talkEndMs() const { return TALK_END_S[talkEnd % TALK_END_COUNT] * 1000UL; }
  uint32_t pttMaxMs() const { return PTT_MAX_S[pttMax % PTT_MAX_COUNT] * 1000UL; }
  uint32_t idleDimMs() const { return (uint32_t)IDLE_DIM_MIN[idleDim % IDLE_DIM_COUNT] * 60000UL; }
  uint32_t idleOffMs() const { return (uint32_t)IDLE_OFF_MIN[idleOff % IDLE_OFF_COUNT] * 60000UL; }
  uint32_t wifiOffMs() const { return (uint32_t)WIFI_OFF_MIN[wifiOff % WIFI_OFF_COUNT] * 60000UL; }
  void load();  // defaults, then /system.json
  // Persists through Config (/system.json). Config is the only writer: this is a thin
  // alias so the call sites keep reading naturally.
  void save() const;
};

class SettingsScreen {
 public:
  enum Item : uint8_t {
    VOLUME, BRIGHTNESS, VOICE, WIFI, WAKE, SOUNDS, AUTONOMOUS, IMU, AUDIO, TALK_END, PTT_MAX, CSV, BLE, DIM, SCREEN_OFF,
    ST_BATT, ST_NET, ST_ACT, ST_PWR, MIC_ALWAYS, ECO, WIFI_SLEEP, LANG, WIFI_OFF, NOTIFY, NOTIFY_TTS, ITEM_COUNT
  };  // Called after an item changed (apply it) - WIFI means "open the Wi-Fi setup".
  typedef void (*ChangeFn)(Item item);

  void begin(Settings *settings, ChangeFn onChange) {
    cfg_ = settings;
    onChange_ = onChange;
  }
  void open();
  void close();  // saves
  bool active() const { return open_; }
  // Physical-button navigation (cursor on a row).
  void moveCursor(int d);       // -1 up, +1 down (wraps at the ends)
  void activateCursor(int dir); // change the selected row (dir applies to sliders)
  int cursor() const { return cursor_; }
  // Show the Wi-Fi state on the Wi-Fi row.
  void setWifiState(bool ok) { wifiOk_ = ok; }
  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);
  void invalidate() { drawn_ = false; }  // a value changed elsewhere (web)

 private:
  static const int PER_PAGE = 5;
  // Cooldown in ms between swipe events to prevent accidental rapid page flips.
  static constexpr uint32_t SWIPE_COOLDOWN_MS = 600u;

  int rowAt(float x, float y) const;  // item index, -2 page button, -1 nothing
  void change(int item, int dir);
  void valueText(int item, char *out, int n) const;
  Rgb valueColor(int item, const char *v) const;

  Settings *cfg_ = nullptr;
  ChangeFn onChange_ = nullptr;
  bool open_ = false, wifiOk_ = false;
  int page_ = 0, hot_ = -1, scroll_ = 0;
  bool drawn_ = false;
  int dCursor_ = -1, dPage_ = -1;
  bool dFlash_ = false;
  int cursor_ = 0;  // selected row (physical-button navigation)
  uint32_t lastTouchMs_ = 0, flashUntil_ = 0, lastSwipeMs_ = 0;
  int flashItem_ = -1;
};

#endif

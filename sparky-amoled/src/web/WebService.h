// Web service: HTTP API, embedded control page and the multi-tab device UI.
// The page is generated from src/web/assets/ and exposed at /; /control is the
// low-bandwidth remote-control view.
//
// Main JSON API groups:
//   GET  /api/info, /api/perf, /api/stats, /api/config, /api/net, /api/apps
//   GET/POST /api/settings, /api/wifi/*, /api/news/sources, /api/streams/*
//   GET  /api/audio/list, /api/music/*, /api/photos/*, /api/face/*
//   POST /api/audio (multipart upload), /api/audio/play, /api/audio/delete
//
// The full route catalog is documented in docs/5-API-HTTP.md.
#ifndef WEB_WEBSERVICE_H
#define WEB_WEBSERVICE_H

#include <Arduino.h>
#include <ArduinoJson.h>

#include "../app/App.h"

class Sensors;
class Listener;
class AudioIo;
class Player;
class GeminiLive;
class Codec;

struct Settings;

namespace WebService {

typedef void (*SettingsApplyFn)(const Settings &s);
// Fast path for the levels only (volume, brightness, MP3 volume): it is called
// on every change of those sliders, so it must not rebuild the whole settings.
typedef void (*LevelsApplyFn)(const Settings &s);
// Screen on/off from the web (the same switch as the buttons).
typedef void (*ScreenPowerFn)(bool on);
// Adds the app-specific fields to the /api/app/<id> document (the host knows the
// screens, the web service does not).
typedef void (*AppJsonFn)(const App &app, JsonObject out);

// Start HTTP + WebSocket on port 80. `apply` is called after settings change from
// the web UI so the running firmware picks them up (null = NVS only). `levels` is
// the fast path for /api/levels (the sliders of the top bar). `appJson` adds the
// per-app fields to /api/app/<id> (the host knows the screens).
void begin(Sensors *sensors, SettingsApplyFn apply = nullptr, GeminiLive *gemini = nullptr,
           Codec *codec = nullptr, Player *player = nullptr, LevelsApplyFn levels = nullptr,
           ScreenPowerFn screen = nullptr, Listener *listener = nullptr, AppJsonFn appJson = nullptr);
// Screen power (the web button and /api/info agree on the state).
void setScreen(bool on);
bool screenOn();
// Mirror-only: the firmware tells the web the glass changed (idle/PWR/BOOT), so
// /api/info's screenOn matches reality without re-triggering the apply callback.
void setScreenState(bool on);
// ---- configuration export ---------------------------------------------------------
// GET /api/config is a read-only compatibility export. Writes are scoped to the
// typed /api/settings, /api/wifi/*, /api/news/sources and /api/streams/* APIs.
void configGet(JsonObject out);
bool configPost(const String &body, bool &sd);
// ---- one API per app -----------------------------------------------------------
// Registers the per-app JSON hook (called by /api/app/<id>).
void setAppJson(AppJsonFn fn);
// The app control hook: open/close an app from the web (the host owns the lifecycle,
// so the web service does not know the screens).
typedef void (*AppOpenFn)(uint8_t appId);
typedef void (*AppCloseFn)();
void setAppControl(AppOpenFn open, AppCloseFn close);
// The commands that are not keys (the BLE scanner's "scan", "on", "off", "toggle",
// "inspect"): the app answers them itself, because they are work that takes seconds
// and must not run in the web handler (the web is served from the loop: a blocked
// handler freezes the glass). The hook returns false when the app does not know the
// command; `result` is the JSON body of the answer.
typedef bool (*AppCmdFn)(const char *id, const char *cmd, const String &arg, String &result);
void setAppCommand(AppCmdFn fn);
// The player is wired during setup. The MP3 decoder task is created lazily on the
// first play, with an 8 KB stack, and released when playback ends or the assistant
// needs the room. See musicTask().
void attach(Player *player, Listener *listener);
// The decoder task is a resource of the player: created on the first play, released when
// the app closes (or when the assistant needs the room). See musicTask().
void musicWarm();
void musicRelease();
void poll(Sensors *sensors, uint32_t nowMs);
// Streams the active clip into the player queue; call every loop iteration.
// Non-blocking: the Player task drains the queue and drives the I2S/PA.
void pollPlayback(Player &player);
// True while an uploaded clip OR an SD MP3 is being played.
bool isPlaying();
// Name of the clip / MP3 currently playing ("" if none).
const char *nowPlaying();
// Path of the current MP3 cover on SD ("" if none / not an MP3 with art).
const char *coverPath();
// Stop clip playback and any music task.
void stopAll();

// ---- the MP3 library of the SD card, shared by the web UI and the on-glass player
int musicCount();                   // playable .mp3 files, rescanned at most every 2 s
  const char *musicNameAt(int i);     // file name ("" when out of range)
  const char *musicCurrentName();     // the file the decoder is on ("" when stopped)
const char *musicPathAt(int i);     // full path on the SD card
bool musicPlayIndex(int i, int vol);  // vol < 0 = keep the stored MP3 volume
bool musicIsPlaying();
bool isMusic();                      // an MP3 (not an uploaded clip) is playing
bool musicIsPaused();
void musicPause(bool on);
void musicStop();
// The dedicated MP3 volume (0..100): persisted, applied to the codec right away
// when a song is playing. The face volume (Settings::volume) is a different one.
void setMusicVolume(uint8_t v);
uint8_t musicVolume();
// Title of the loaded song (ID3 TIT2) or "" (the caller falls back to the file name).
const char *musicTitle();
// ---- the voice (the push-to-talk on the right touch button) ------------------------
// One unified call: /v1/voice/chat transcribes what was recorded, asks the assistant
// and speaks the answer, and it gives back both texts and the audio. The firmware
// polls the state.
void voiceRecordStart();            // push-to-talk: start recording (the button down)
void voiceRecordStop();             // release: send what was held and speak the answer
void voiceTtsStart(const String &text);  // /generate -> /audio -> the player
void chatAsk(const String &text);    // the LM Studio (or Gemini) turn
bool assistantIsGemini();           // the active assistant is Gemini (audio in / audio out)
bool voiceBusy();
bool voiceRecording();              // the push-to-talk is recording
bool voiceOk();
const char *voiceHeard();           // what the server heard
const char *voiceError();           // the error of the last voice job ("")
  bool voicePlaying();                // 1 = the audio of the answer has just started
uint32_t voiceAudioMs();            // how long the answer lasts (ms), 0 without audio
uint32_t voiceAudioStartMs();       // when the audio of the answer started (millis)
uint32_t voiceSpeechStartMs();      // where the speech begins in the answer (ms)
uint32_t voiceSpeechEndMs();        // where the speech ends in the answer (ms)
uint32_t voicePlayedMs();           // when the first sample really came out (0 = never)
void voiceAnswerDone();             // the answer has been read (or cancelled)
void voiceAbort();                  // stop the answer now: the stream ends, the audio stops
bool chatBusy();
bool chatOk();
const char *chatReply();            // the answer of the assistant
// ---- photos ------------------------------------------------------------------------
// Ask the glass to open the gallery on one picture, full screen (POST /api/photos/show).
void showPhoto(const String &path);
// Picks up a photo requested by the web ("" when there is none). The caller opens
// the gallery; the request expires after a few seconds.
bool pendingPhoto(char *out, int n);
void musicProgress(uint32_t &posSec, uint32_t &durSec);
bool musicEnded();                  // true once after a track ended by itself

// ---- the glass, remotely ------------------------------------------------------------
// A screenshot of what is on the glass right now (a 24-bit BMP of the framebuffer:
// no encoder, the browser shows it as it is). Used to debug the layout from a PC.
// Returns false when there is no framebuffer yet.
bool screenshot(uint8_t *&png, size_t &len);
// Injects a touch: the same SensorState the glass would have produced. `px/py` are in
// pixels (0..367, 0..447), not face units: the page sends what the user clicks.
void injectTap(int px, int py, int holdMs = 0);
// Injects a short press of a side button (BOOT / PWR), as if the user pressed it.
void injectSideButton(bool boot, bool longPress);
// Injects a text line as if it came from the serial console (the command list).
void injectCommand(const char *line);

}  // namespace WebService

#endif
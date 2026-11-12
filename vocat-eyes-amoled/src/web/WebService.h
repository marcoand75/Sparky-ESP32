// Web service for settings management and tools (audio upload / playback).
// Lightweight page, dark and to the point: control the device without touching it.
//
// Pages (tabs):
//   /                 Settings (volume, brightness, voice, Wi-Fi, wake word, ...)
//   /?tab=tools       Tools (upload an audio clip, play it, delete it)
//
// JSON API:
//   GET  /api/settings
//   POST /api/settings    (form data)
//   GET  /api/info        (device + battery + Wi-Fi)
//   GET  /api/audio/list  (names of uploaded clips)
//   POST /api/audio       (multipart upload, ?name=foo)
//   POST /api/audio/raw   (raw s16le 16 kHz mono body, ?name=foo)
//   POST /api/audio/play  { "name": "foo" }
//   POST /api/audio/delete{ "name": "foo" }
#ifndef WEB_WEBSERVICE_H
#define WEB_WEBSERVICE_H

#include <Arduino.h>

class Sensors;
class AudioIo;
class Player;
class GeminiLive;
class Codec;

struct Settings;

namespace WebService {

typedef void (*SettingsApplyFn)(const Settings &s);

// Start HTTP + WebSocket on port 80. `apply` is called after settings change from
// the web UI so the running firmware picks them up (null = NVS only).
void begin(Sensors *sensors, SettingsApplyFn apply = nullptr, GeminiLive *gemini = nullptr,
           Codec *codec = nullptr, Player *player = nullptr);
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

}  // namespace WebService

#endif
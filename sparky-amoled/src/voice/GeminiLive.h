// A voice conversation with Gemini Live over a WebSocket: the microphone goes up as
// 16 kHz PCM, the voice comes back as 24 kHz PCM and goes to the Player. Runs in its
// own task; the main loop only starts/stops it and reads its events.
#ifndef VOICE_GEMINILIVE_H
#define VOICE_GEMINILIVE_H

#include <stddef.h>
#include <stdint.h>
#include <WString.h>
#include <WebSockets.h>

#include "../net/Net.h"

class Player;
class Listener;

enum TalkEventKind : uint8_t {
  TE_NONE = 0,
  TE_CONNECTING,
  TE_CONNECTED,    // setup done, listening
  TE_AUDIO,        // the first voice chunk of a reply arrived (speaking)
  TE_TURN_DONE,    // the reply is complete (the player may still be draining it)
  TE_INTERRUPTED,  // the user spoke over it
  TE_TOOL,         // name = function, text = its first argument
  TE_TEXT,         // text = a piece of the transcription of what it says
  TE_CLOSED,       // the conversation ended
  TE_FAILED        // text = why
};

// One network seen by a scan.
struct WifiNet {
  char ssid[33];
  int8_t rssi;
  bool open;
};

struct TalkEvent {
  uint8_t kind = TE_NONE;
  char name[24] = {0};
  char text[120] = {0};
};

class GeminiLive {
  public:
    bool begin(Player *player, Listener *listener);
    // Instructions and tools (JSON array of function declarations) used by every session.
    void setSystemPrompt(const char *text) { prompt_ = text; }
    void setTools(const char *json) { tools_ = json; }
    // Used from the next session on.
    void setVoice(const char *name) { voice_ = name; }
    void setIdleEndMs(uint32_t ms) { idleEndMs_ = ms; }
    // Runtime-configurable Gemini API key (web Assistant tab). Empty = use secrets.h.
    void setApiKey(const char *k) { apiKey_ = k; }
    const char *apiKey() const { return apiKey_.c_str(); }

    void start();  // opens a session (the network is Net's job)
    void stop();   // closes the session
    bool active() const { return active_; }
    bool connected() const { return connected_; }
    bool takeEvent(TalkEvent &e);

    // Text turn on the same session: the chat page uses it when the voice session
    // is up (it works with the ephemeral token, unlike the REST endpoint).
    bool sendText(const char *text);
    // Waits for the model's answer (the output transcription) up to timeoutMs.
    bool takeText(String &out, uint32_t timeoutMs);

    // The network is a service of its own (net/Net.h): these are thin shims kept for
    // the call sites that ask the assistant "is the link up?".
    bool wifiConnected() const;
    const char *wifiInfo() const;  // IP, or why it is not up
    const char *ssid() const { return Net::ssid(); }
    // Scan: the same service the Wi-Fi setup and the badge use.
    void requestScan();
    int scanResult(WifiNet *out, int max);
    // Console diagnostic: DNS, TLS and the WebSocket handshake, step by step, printed.
    void probe();

  private:
    static void taskEntry(void *arg);
    void task();
    void startTask();  // creates the worker task on demand (the 24 KB stack)
    bool openSession();
    void closeSession();
    void pumpMic();
    void onMessage(const char *data, size_t len);
    void sendAudio(const int16_t *pcm, size_t n);
    void sendToolResponse(const char *id, const char *name);
    void emit(uint8_t kind, const char *name, const char *text);
    static void micSink(void *arg, const int16_t *pcm, size_t n);

    // Allow static callbacks to access private members
    friend void wsEvent(WStype_t type, uint8_t *payload, size_t length);

    Player *player_ = nullptr;
    Listener *listener_ = nullptr;
    const char *prompt_ = "";
    const char *tools_ = "[]";
    const char *voice_ = "Puck";
    String apiKey_;  // runtime Gemini API key (defaults to GEMINI_API_KEY)
    uint32_t idleEndMs_ = 20000;
    volatile bool want_ = false, active_ = false, connected_ = false, setupDone_ = false;
    void *events_ = nullptr;  // queue of TalkEvent
    void *mic_ = nullptr;     // stream buffer with the microphone samples
    uint32_t lastServerMs_ = 0, startedMs_ = 0, lastVoiceMs_ = 0;
    String textBuf_;            // the model's answer, as text (the output transcription)
    volatile bool textDone_ = false;
    // The worker task is created on demand and deleted when the conversation has been
    // idle for IDLE_KEEP_MS: the 24 KB stack goes back to the heap.
    static const uint32_t IDLE_KEEP_MS = 30000;
    volatile bool taskStarted_ = false;
    volatile bool stopRequested_ = false;
    char closeText_[100] = {0};  // what the server said when it closed the socket
};

#endif
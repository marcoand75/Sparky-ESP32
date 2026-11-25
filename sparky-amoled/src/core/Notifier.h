// The one door to the user: a queue of messages that the face shows in the speech
// balloon, with an optional voice (TTS) or an audio file, and that a touch cancels.
//
// WHY A MANAGER AND NOT A BARE say(): the balloon was a single message with a 200-char
// limit and no memory of what came before. System events (Wi-Fi, battery) and the web
// API both need to post a message and be sure it is shown, in order, without
// overwriting each other. The queue is a fixed pool in PSRAM (the internal heap is
// ~60 KB and the face runs every frame): no allocation, no fragmentation.
//
// The balloon itself is still the face's "Say" act: the Notifier only decides WHAT is
// shown and WHEN, and drives the audio. The text is paged by the act (one page at a
// time), so a long message is read like the chat.
#ifndef CORE_NOTIFIER_H
#define CORE_NOTIFIER_H

#include <stdint.h>

// The categories of a message: the system ones can be turned off per group.
enum NotifyCat : uint8_t { CAT_NET = 0, CAT_POWER = 1, CAT_ERROR = 2, CAT_INFO = 3, CAT_USER = 4 };

struct NotifierOpts {
  uint8_t cat = CAT_USER;          // CAT_USER is not filtered by the system options
  bool tts = false;                // ask the server for the voice (WAV 24 kHz)
  const char *audioFile = nullptr; // WAV on the SD (absolute path)
  const char *audioUrl = nullptr;  // http(s) URL of a WAV
  const char *audioB64 = nullptr;  // base64 of a small WAV
  uint8_t priority = 0;            // 1 = jump the queue (still after the current one)
  bool interactive = false;        // draw a green check / red cross and wait for a tap
};

class Notifier {
 public:
  void begin(class Player *player, class Brain *brain);
  // Queues a message. Returns its id (0 = refused: full or no text).
  int post(const char *text, const NotifierOpts &o = NotifierOpts());
  // Cancels the message on the glass: the audio and the typing stop, the queue goes on.
  void cancel();
  // Drops everything (current included).
  void clear();
  bool active() const;      // a message is on the glass right now
  int queued() const;       // how many are waiting
  const char *currentText() const;
  uint32_t shown() const;   // how many messages were shown since boot
  // Called from the loop: starts the next message when the glass is free and retires
  // the finished ones.
  void poll(uint32_t nowMs);
  // The worker (TTS/audio) reports that the audio of the current message is over.
  void audioDone(int id);
  // Interactive messages: the one on the glass waits for a tap on the check / cross
  // (or a timeout). tap() feeds a touch (face units) and returns true when it was an
  // answer; respond() records yes/no and retires the message. The answer stays readable
  // through lastResponse()/lastResponseId() so an action can run on it.
  bool tap(float x, float y);
  bool respond(bool yes);
  bool awaitingResponse() const;    // an interactive message is on the glass, unanswered
  uint8_t lastResponse() const;     // 0 none, 1 yes, 2 no (the last answer given)
  uint32_t lastResponseId() const;  // the id of the message that was answered
  bool currentInteractive() const;
  uint32_t currentId() const;

 private:
  static void workerEntry(void *arg);
  void worker();
  void startCurrent(uint32_t nowMs);
  void finishCurrent(const char *why);
  int slotIndex(int id) const;

  Player *player_ = nullptr;
  Brain *brain_ = nullptr;
  void *pool_ = nullptr;  // PSRAM: the slots
  int order_[8];          // the queue of slot indices (max 8)
  int nOrder_ = 0;
  int cur_ = -1;          // the slot on the glass, -1 = none
  uint32_t endMs_ = 0;    // when the current message can retire (text + audio)
  uint32_t shown_ = 0;
  uint32_t lastCatMs_[5] = {};  // anti-flood: one system message per category every 20 s
  uint32_t nextId_ = 1;
  uint32_t respEndMs_ = 0;      // when an interactive message gives up waiting
  uint8_t lastResponse_ = 0;    // 0 none, 1 yes, 2 no
  uint32_t lastResponseId_ = 0;
  volatile bool abortAudio_ = false;
  volatile int workerSlot_ = -1;  // the slot the worker is playing (-1 = idle)
  void *workerHandle_ = nullptr;
  bool started_ = false;
};

extern Notifier notifier;

#endif
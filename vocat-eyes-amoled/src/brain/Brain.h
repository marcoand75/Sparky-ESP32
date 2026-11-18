// Behaviour: turns what the sensors feel into moods and expressions.
//
// Two slow feelings drive the mood:
//   social  - grows when somebody touches or pets it, fades in minutes
//   annoy   - grows with loud noises and pokes in the eye, fades in seconds
// Events (a touch, a stroke, a bang, lights off...) trigger short reactions;
// between events the robot idles around the hub of its mood in the graph.
//
// The state machine is drawn live in the emulator (key Q).
#ifndef BRAIN_BRAIN_H
#define BRAIN_BRAIN_H

#include "../face/FaceEngine.h"
#include "Sensors.h"

class Brain {
 public:
  // SHOW = an act is playing
  enum Activity : uint8_t { SLEEPING, WAKING, AWAKE, REACTING, DOZING, SHOW, INFO, MANUAL, ACTIVITY_COUNT };

  // Clocks of the state machine, for displays and debugging. Milliseconds.
  struct Timers {
    uint32_t stateLeft, stateTotal;  // timed states: what is left and how long it was (0 = not timed)
    uint32_t idleIn;                 // until it does something on its own
    uint32_t climateIn;              // until the next hot / cold check
    uint32_t snoreIn;                // until the next snore (only counts asleep)
    uint32_t darkFor;                // dark and still for this long, 0 = there is light
  };

  void begin(FaceEngine *face, uint32_t seed);
  void update(const SensorState &s, uint32_t nowMs);

  // ---- manual control (serial console, emulator)
  void force(uint8_t expr, uint32_t holdMs);
  void forceAct(int act);
  // Play an act by name (the web page uses it): false when there is no such act.
  bool playAct(const char *name, const char *why);
  // Ends a forced face: back to whatever it was doing.
  void release();
  // Speech balloon with a short text.
  void say(const char *text);
   void requestInfo(const char *why = "asked for it", uint32_t holdMs = INFO_SCREEN_MS);
  // Close the info screen immediately (physical button).
  void dismissInfo();
  // Hold a "playing audio" act (headphones) until playback ends.
  void setPlaybackHold(bool on);
  // The answer of the assistant is on the glass: the robot must not react to the
  // sound of its own voice, and the speech balloon must survive until the answer
  // has been read.
  void setVoiceBusy(bool on) { voiceBusy_ = on; }
  bool voiceBusy() const { return voiceBusy_; }
  // Takes the speech balloon away and brings the resting face back (a touch or a
  // button while the answer is read).
  void cancelSay();
   void setAutonomous(bool on) { autonomous_ = on; }
   bool autonomous() const { return autonomous_; }
   // IMU reactions are suppressed while this is false (default off).
   void setImuEnabled(bool on) { imuEnabled_ = on; }
   // Audio reactions are suppressed while this is false (default on).
   void setAudioEnabled(bool on) { audioEnabled_ = on; }

  // ---- state
  Activity activity() const { return act_; }
  // State it was in before the last change.
  Activity previous() const { return prev_; }
  const char *activityName() const { return activityName(act_); }
  static const char *activityName(uint8_t a);
  // The act that is on the glass right now (nullptr when the face is not acting): it is
  // what the web page shows as "what the robot is doing".
  const char *actName() const;
  // The expression on the glass (the face): the web page draws the same one.
  const char *exprName() const;
  // What caused the last change of state, in a few words.
  const char *reason() const { return why_; }
  uint32_t changes() const { return changes_; }
  uint32_t stateAgeMs() const { return now_ - since_; }
  Timers timers() const;

  uint8_t mood() const { return mood_; }
  float social() const { return social_; }
  float annoy() const { return annoy_; }
  uint32_t aloneMs() const { return alone_; }
  bool night() const { return night_; }
  // The face engine (the web page reads the frame that is on the glass).
  const FaceEngine *face() const { return face_; }
  // True while the clock screen must be drawn instead of the face.
  bool showInfo() const;
  // Sound to play now (CH_NONE most of the time).
  uint8_t takeChirp();

 private:
  void enter(Activity a, const char *why);
  void holdFor(uint32_t ms);
  void react(uint8_t expr, uint32_t holdMs, bool urgent, bool voice, const char *why);
  void goRest(const char *why);
  uint8_t restFace() const;
  uint8_t pickIdle();
  int pickAct();
  void updateMood();
  void scheduleIdle();
  void startDoze(const char *why);
  void onTouch(const SensorState &s);
  int eyeAt(float x, float y) const;

  FaceEngine *face_ = nullptr;
  Rng rng_;
  bool autonomous_ = true;
  bool playbackHold_ = false;
  bool voiceBusy_ = false;  // the answer of the assistant is playing
  bool started_ = false;
  Activity act_ = SLEEPING, prev_ = SLEEPING;
  const char *why_ = "power on";
  uint32_t since_ = 0, changes_ = 0;
  uint32_t touchIgnoreUntil_ = 0;  // the touches are ignored for a while (the answer was cancelled)
  uint8_t mood_ = MOOD_NORMAL;
  uint8_t rest_ = EX_NORMAL;
  bool night_ = false;

  uint32_t now_ = 0, lastMs_ = 0;
  uint32_t lastSeen_ = 0, alone_ = 0;
  float social_ = 0.0f, annoy_ = 0.0f;

  uint32_t until_ = 0, hold_ = 0;  // end and length of the current reaction / step
  uint32_t holdUntil_ = 0;         // a forced expression/act is held: ignore events until now
  uint32_t idleNext_ = 0;
  uint8_t dozeStep_ = 0;
  uint32_t darkSince_ = 0;
  bool wasDark_ = false;
  uint32_t climateNext_ = 0;
  uint32_t snoreNext_ = 0;
  bool greeted_ = false;
  // touch
  uint8_t pokes_ = 0, strokes_ = 0;
  int nextAct_ = -1;
  uint32_t pokeAt_ = 0, strokeAt_ = 0;

  bool voice_ = false;
  uint8_t chirp_ = CH_NONE;
  // IMU reactions: cooldowns and last-known state for change detection.
  uint32_t tiltReactAt_ = 0, shakeReactAt_ = 0;
  float lastImuMag_ = 0.0f, lastPitchDeg_ = 0.0f;
  bool imuEnabled_ = false;
  bool audioEnabled_ = true;
  // Audio-reactive cooldown: until when to suppress further reactions.
  uint32_t audioReactAt_ = 0;
};

#endif
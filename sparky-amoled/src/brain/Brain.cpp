#include "Brain.h"
#include "../../Config.h"
#include "../face/Acts.h"
#include "Metrics.h"

#include <string.h>

// The clock screen is never shown on its own: the face is the resting state and
// only the user can leave it (long press -> launcher -> Informazioni).

static inline bool due(uint32_t now, uint32_t t) { return (int32_t)(now - t) >= 0; }
static inline uint32_t left(uint32_t now, uint32_t t) { return due(now, t) ? 0 : t - now; }

void Brain::begin(FaceEngine *face, uint32_t seed) {
  face_ = face;
  rng_.seed(seed);
  started_ = false;
  act_ = prev_ = SLEEPING;
  why_ = "power on";
  since_ = 0;
  changes_ = 0;
  hold_ = 0;
  mood_ = MOOD_NORMAL;
  social_ = annoy_ = 0.0f;
  chirp_ = CH_NONE;
  voice_ = false;
}

const char *Brain::activityName(uint8_t a) {
  static const char *const N[] = {"sleeping", "waking", "awake", "reacting", "dozing", "show", "info", "manual"};
  return a < ACTIVITY_COUNT ? N[a] : "-";
}

bool Brain::showInfo() const { return act_ == INFO && face_->curtain() >= 0.99f; }

uint8_t Brain::takeChirp() {
  uint8_t c = chirp_;
  chirp_ = CH_NONE;
  return c;
}

Brain::Timers Brain::timers() const {
  Timers t;
  bool timed = act_ == WAKING || act_ == REACTING || act_ == DOZING || act_ == INFO || act_ == MANUAL;
  t.stateLeft = timed ? left(now_, until_) : 0;
  t.stateTotal = timed ? hold_ : 0;
  t.idleIn = left(now_, idleNext_);
  t.climateIn = left(now_, climateNext_);
  t.snoreIn = left(now_, snoreNext_);
  uint32_t quiet = now_ - darkSince_;
  if (alone_ < quiet) quiet = alone_;
  t.darkFor = wasDark_ ? quiet : 0;
  return t;
}

// Every change of state goes through here.
void Brain::enter(Activity a, const char *why) {
  prev_ = act_;
  act_ = a;
  why_ = why;
  since_ = now_;
  changes_++;
  holdUntil_ = 0;  // any state change (a reaction, a cancel, ...) overrides a pending hold
}

void Brain::holdFor(uint32_t ms) {
  until_ = now_ + ms;
  hold_ = ms;
}

void Brain::scheduleIdle() { idleNext_ = now_ + (uint32_t)rng_.rangeInt((int)IDLE_MIN_MS, (int)IDLE_MAX_MS); }

void Brain::react(uint8_t expr, uint32_t holdMs, bool urgent, bool voice, const char *why) {
  face_->goTo(expr, urgent);
  enter(REACTING, why);
  holdFor(holdMs);
  if (voice) voice_ = true;
}

uint8_t Brain::restFace() const {
  switch (mood_) {
    case MOOD_HAPPY: return EX_HAPPY;
    case MOOD_SAD: return EX_SAD;
    case MOOD_ANGRY: return EX_ANGRY;
    default: return alone_ > T_BORED_MS ? (uint8_t)EX_BORED : (uint8_t)EX_NORMAL;
  }
}

void Brain::goRest(const char *why) {
  rest_ = restFace();
  face_->goTo(rest_);
  if (act_ != AWAKE) enter(AWAKE, why);
  scheduleIdle();
}

void Brain::updateMood() {
  uint8_t m = MOOD_NORMAL;
  if (annoy_ > 0.7f || (mood_ == MOOD_ANGRY && annoy_ > 0.35f)) m = MOOD_ANGRY;
  else if (alone_ > T_LONELY_MS) m = MOOD_SAD;
  else if (social_ > 0.6f || (mood_ == MOOD_HAPPY && social_ > 0.3f)) m = MOOD_HAPPY;
  mood_ = m;
}

// A face close to the resting one, inside the same mood.
uint8_t Brain::pickIdle() {
  uint8_t hub = ExpressionGraph::hub(mood_);
  uint8_t nb[20], ok[20];
  int n = ExpressionGraph::neighbours(hub, nb, 20);
  int k = 0;
  for (int i = 0; i < n; i++) {
    uint8_t e = nb[i];
    if (e == EX_OVAL || e == EX_HOT || e == EX_COLD) continue;
    if (Expressions::get(e).mood != mood_) continue;
    ok[k++] = e;
  }
  if (k == 0) return hub;
  uint8_t pick = ok[rng_.rangeInt(0, k)];
  // Sometimes wander one step further (Glee -> Laugh, Awe -> Love ...).
  if (rng_.chance(0.3f)) {
    n = ExpressionGraph::neighbours(pick, nb, 20);
    k = 0;
    for (int i = 0; i < n; i++) {
      if (nb[i] != hub && Expressions::get(nb[i]).mood == mood_) ok[k++] = nb[i];
    }
    if (k > 0) pick = ok[rng_.rangeInt(0, k)];
  }
  return pick;
}

// An act that fits the mood.
int Brain::pickAct() {
  int ok[64], k = 0;
  for (int i = 0; i < Acts::count() && k < 64; i++) {
    if (Acts::get(i).moods & IN_MOOD(mood_)) ok[k++] = i;
  }
  return k ? ok[rng_.rangeInt(0, k)] : -1;
}

bool Brain::playAct(const char *name, const char *why) {
  int i = Acts::find(name);
  if (i < 0 || !face_->playAct(i, restFace())) return false;
  enter(SHOW, why);
  voice_ = true;
  return true;
}

// The act on the glass, by name (the web page uses it to know what the robot is doing).
const char *Brain::actName() const {
  if (!face_ || !face_->act()) return nullptr;
  return face_->act()->name;
}

// The expression on the glass (the face): the web page draws the same one.
const char *Brain::exprName() const {
  if (!face_) return nullptr;
  return Expressions::name(face_->current());
}

void Brain::startDoze(const char *why) {
  enter(DOZING, why);
  dozeStep_ = 0;
  face_->goTo(EX_SLEEPY);
  holdFor(3500);
}

// 0 / 1 = the finger is on that eye, -1 = somewhere else.
int Brain::eyeAt(float x, float y) const {
  for (int e = 0; e < 2; e++) {
    float dx = (x - face_->eyeX(e)) / (face_->eyeW(e) * 0.5f + 6.0f);
    float dy = (y - face_->eyeY(e)) / (fmaxf(face_->eyeH(e), 14.0f) * 0.5f + 6.0f);
    if (dx * dx + dy * dy <= 1.0f) return e;
  }
  return -1;
}

// ---- manual control ---------------------------------------------------------------
void Brain::force(uint8_t expr, uint32_t holdMs) {
  if (expr >= EX_COUNT) return;
  if (act_ == INFO) face_->setCurtain(false);
  face_->stopShow();
  face_->goTo(expr, false);
  enter(MANUAL, "a face was requested");
  holdFor(holdMs);
  holdUntil_ = now_ + holdMs;  // the requested face is held: no events until it is over
  voice_ = true;
}

void Brain::release() {
  if (act_ == MANUAL && autonomous_) goRest("released");
}

void Brain::dismissInfo() {
  if (act_ != INFO) return;
  face_->setCurtain(false);
  goRest("info dismissed");
}

void Brain::setPlaybackHold(bool on) {
  if (on == playbackHold_) return;
  playbackHold_ = on;
  if (on) {
    int act = Acts::find("Headphones");
    if (act < 0) act = Acts::find("Notify");
    if (act >= 0) forceAct(act);
  } else {
    goRest("audio done");
  }
}

// The answer of the assistant is on the glass: the balloon goes and the face rests.
void Brain::cancelSay() {
  if (act_ != SHOW) return;
  face_->stopShow();
  // The finger that stopped the answer is still on the glass: the touch must not
  // start another animation right away, the face goes back to resting.
  touchIgnoreUntil_ = now_ + 1200;
  goRest("the answer was cancelled");
}

void Brain::forceAct(int act) {
  if (act < 0 || act >= Acts::count()) return;
  if (act_ == INFO) face_->setCurtain(false);
  face_->stopShow();
  // Asleep it keeps sleeping after the act, awake it goes back to its mood.
  bool asleep = act_ == SLEEPING && Acts::get(act).base == EX_ASLEEP;
  if (face_->playAct(act, asleep ? (uint8_t)EX_ASLEEP : restFace())) {
    enter(SHOW, "an act was requested");
    voice_ = true;
    // The requested act is held: no events (sound, ...) until it is over, so the
    // user can see it. The hold lasts the act's own duration (+ 1 s of margin).
    holdUntil_ = now_ + (uint32_t)(Acts::duration(act) * 1000.0f) + 1000;
  }
}

void Brain::say(const char *text) {
  Acts::setText(text);
  forceAct(Acts::find("Say"));
}

void Brain::requestInfo(const char *why, uint32_t holdMs) {
  if (act_ == SLEEPING || act_ == INFO) return;
  face_->stopShow();
  face_->setCurtain(true);
  enter(INFO, why);
  // holdMs == 0 -> no timeout: the page waits for the user.
  holdFor(holdMs);
}

// ---- the touch screen, while awake --------------------------------------------------
void Brain::onTouch(const SensorState &s) {
  if (s.gesture == G_TAP) {
    // a tap plays the animations, one after the other
    social_ = fminf(1.0f, social_ + 0.1f);
    face_->lookAt((s.gestureX - 64.0f) / 50.0f, (32.0f - s.gestureY) / 40.0f, 600);
    int n = Acts::count();
    if (n > 0) {
      nextAct_ = (nextAct_ + 1) % n;
      forceAct(nextAct_);
      why_ = "a tap: the next animation";
    }
    return;
  }
  if (s.gesture == G_STROKE) {
    // petting calms it down and makes it happy
    if (now_ - strokeAt_ > 6000) strokes_ = 0;
    strokeAt_ = now_;
    strokes_++;
    social_ = fminf(1.0f, social_ + 0.3f);
    annoy_ = fmaxf(0.0f, annoy_ - 0.4f);
    updateMood();
    if (strokes_ >= 4 && playAct("Heartbeat", "petted many times")) {
      strokes_ = 0;
      return;
    }
    react(strokes_ >= 2 ? EX_LOVE : EX_RELIEVED, 2800, false, true, "petted");
  }
}

// ---------------------------------------------------------------------------------
void Brain::update(const SensorState &s, uint32_t nowMs) {
  now_ = nowMs;
  // While a clip is playing, hold the "playing audio" act (headphones) and skip
  // the autonomous/idle logic so the expression stays until playback ends.
  if (playbackHold_) return;
  if (!started_) {
    started_ = true;
    lastMs_ = nowMs;
    lastSeen_ = nowMs;
    since_ = nowMs;
    climateNext_ = nowMs + 20000;
    snoreNext_ = nowMs + 20000;
    // Boot: the screen lights up like an old TV.
    face_->snapTo(EX_NORMAL);
    if (!playAct("PowerOn", "power on")) goRest("power on");
  }
  uint32_t dms = nowMs - lastMs_;
  lastMs_ = nowMs;
  float dt = (dms > 1000 ? 1000 : dms) * 0.001f;

  // ---- feelings fade with time
  social_ = fmaxf(0.0f, social_ - dt / 240.0f);
  annoy_ = fmaxf(0.0f, annoy_ - dt / 40.0f);
  bool someone = s.touching || s.gesture != G_NONE || s.sound || s.lightEdge || s.voice || s.wakeWord;
  if (someone) lastSeen_ = nowMs;
  uint32_t aloneBefore = alone_;
  alone_ = nowMs - lastSeen_;
  night_ = s.clock.valid &&
           (NIGHT_FROM_HOUR > NIGHT_TO_HOUR ? (s.clock.hour >= NIGHT_FROM_HOUR || s.clock.hour < NIGHT_TO_HOUR)
                                            : (s.clock.hour >= NIGHT_FROM_HOUR && s.clock.hour < NIGHT_TO_HOUR));

  // ---- darkness timer
  if (s.dark && !wasDark_) darkSince_ = nowMs;
  wasDark_ = s.dark;

  // ---- the eyes follow the finger
  if (s.touching && act_ != SLEEPING && act_ != INFO && !face_->showing()) {
    face_->lookAt((s.touchX - 64.0f) / 45.0f, (32.0f - s.touchY) / 36.0f, 400);
  }

  // ---- and turn to whoever talks (the microphones say from which side)
  if ((s.voice || s.wakeWord) && s.soundDirValid && !s.touching && act_ != SLEEPING && act_ != INFO &&
      !face_->showing() && !voiceBusy_) {
    // + = the robot's right, which is the left of the glass seen from the front
    float x = -s.soundDir / 60.0f;
    if (x > 1.0f) x = 1.0f;
    if (x < -1.0f) x = -1.0f;
    face_->lookAt(x, 0.1f, s.wakeWord ? 3000 : 1500);
  }

  // ---- voice: only reactions talk, idle faces stay quiet
  uint8_t c = face_->takeChirp();
  if (c != CH_NONE && (voice_ || face_->actActive())) {
    chirp_ = c;
    voice_ = false;
  }

  if (!autonomous_) {
    if (act_ == INFO && hold_ != 0 && due(nowMs, until_)) {
      face_->setCurtain(false);
      enter(MANUAL, "info timeout");
    }
    return;
  }

  switch (act_) {
    case SLEEPING: {
      if (s.sound) {
        // Woken up by a noise: startled.
        annoy_ = fminf(1.2f, annoy_ + 0.2f);
        react(EX_SURPRISED, 2200, true, true, "a noise woke it up");
      } else if (s.gesture != G_NONE || s.lightEdge || s.wakeWord) {
        face_->goTo(EX_SLEEPY, true);
        enter(WAKING, s.gesture != G_NONE ? "somebody touched it" : (s.wakeWord ? "somebody called it" : "the light is back"));
        holdFor(1800);
        voice_ = false;
      } else if (due(nowMs, snoreNext_) && !face_->busy() && face_->current() == EX_ASLEEP) {
        // Still asleep: snores from time to time.
        snoreNext_ = nowMs + (uint32_t)rng_.rangeInt(25000, 70000);
        int snore = Acts::find("Snore");
        if (snore >= 0) {
          face_->playAct(snore, EX_ASLEEP);
          voice_ = true;
        }
      }
      return;
    }

    case WAKING: {
      if (!due(nowMs, until_)) return;
      updateMood();
      chirp_ = CH_WAKE;
      goRest("it is fully awake");
      return;
    }

    case DOZING: {
      if (s.gesture != G_NONE || s.sound || s.lightEdge || s.wakeWord) {
        if (s.sound) react(EX_SURPRISED, 2000, true, true, "a noise");
        else goRest(s.gesture != G_NONE ? "somebody touched it" : (s.wakeWord ? "somebody called it" : "the light is back"));
        return;
      }
      if (!due(nowMs, until_)) return;
      dozeStep_++;
      if (dozeStep_ == 1) {
        face_->goTo(EX_YAWN);
        voice_ = true;
        holdFor(2600);
      } else {
        face_->goTo(EX_ASLEEP);
        voice_ = true;
        greeted_ = false;
        enter(SLEEPING, "it fell asleep");
      }
      return;
    }

    case INFO: {
      // A page with no timeout (hold_ == 0) stays until the user closes it;
      // otherwise it ends after its hold, on a sound or on a touch.
      bool expired = (hold_ != 0) && due(nowMs, until_);
      if (expired || s.sound || s.gesture == G_TAP || s.gesture == G_STROKE) {
        face_->setCurtain(false);
        goRest(s.sound ? "a noise" : (s.gesture != G_NONE ? "a touch" : "info timeout"));
      }
      return;
    }

    case MANUAL: {
      if (due(nowMs, until_) && !face_->busy()) {
        lastSeen_ = nowMs;
        if (face_->current() == EX_ASLEEP) enter(SLEEPING, "the requested face was Asleep");
        else goRest("the requested time is over");
      }
      return;
    }

    default:
      break;
  }

  // A forced expression/act is on the glass: ignore the events (sound, etc.) until it
  // completes, so the user can see it. The MANUAL case already returns above; this
  // covers SHOW (acts) and any other state reached with a pending hold.
  if (nowMs < holdUntil_) {
    updateMood();
    if (act_ == SHOW && !face_->busy()) goRest("the show ended");
    return;
  }

  // ---- AWAKE / REACTING / SHOW: events first ---------------------------------------
  // While the robot is speaking its own answer it must not startle at the sound of
  // its voice: the reaction would take the speech balloon away.
  if (s.sound && !voiceBusy_) {
    annoy_ = fminf(1.2f, annoy_ + 0.35f);
    uint8_t e = EX_SURPRISED;
    if (annoy_ >= 1.0f) e = EX_FURIOUS;
    else if (annoy_ >= 0.7f) e = EX_ANGRY;
    else if (annoy_ >= 0.4f) e = EX_SCARED;
    updateMood();
    react(e, 2600, true, true, "a noise");
    return;
  }

  if (s.wakeWord && act_ != SHOW) {
    // Called by its name: all ears.
    social_ = fminf(1.0f, social_ + 0.15f);
    updateMood();
    react(EX_ATTENTIVE, 3000, true, false, "it heard its name");
    return;
  }

  // ---- IMU reactions: reactive to CHANGE, not static position -------------------
  if (imuEnabled_ && s.imuValid && act_ != SHOW && act_ != REACTING && act_ != INFO) {
    float mag = sqrtf(s.accelX * s.accelX + s.accelY * s.accelY + s.accelZ * s.accelZ);
    float gyroMag = sqrtf(s.gyroX * s.gyroX + s.gyroY * s.gyroY + s.gyroZ * s.gyroZ);
    // Track the pitch angle to detect tilt onset (not sustained hold).
    float pitchDeg = atan2f(s.accelX, sqrtf(s.accelY * s.accelY + s.accelZ * s.accelZ)) *
                     (180.0f / 3.14159265f);
    float pitchDelta = fabsf(pitchDeg - lastPitchDeg_);
    if ((int32_t)(nowMs - tiltReactAt_) >= 0) {
      if (pitchDelta >= TILT_DELTA_DEG || gyroMag >= GYRO_SHAKE_THR) {
        tiltReactAt_ = nowMs + TILT_REACT_COOLDOWN_MS;
        annoy_ = fminf(1.2f, annoy_ + 0.15f);
        // Different expressions depending on whether it was a sharp movement or a slow tilt.
        uint8_t expr = gyroMag >= GYRO_SHAKE_THR ? EX_DIZZY : EX_CONFUSED;
        react(expr, 2200, false, true, gyroMag >= GYRO_SHAKE_THR ? "shook it" : "tilted");
        Metrics::log("imu", gyroMag >= GYRO_SHAKE_THR ? "shake" : "tilt", gyroMag);
      }
    }
    lastPitchDeg_ = pitchDeg;
    lastImuMag_ = mag;
  }

  // ---- Audio-reactive behaviors --------------------------------------------------
  // React only when outside a cooldown window, one event per cooldown period.
  if (audioEnabled_ && act_ != SHOW && act_ != REACTING && act_ != INFO && !voiceBusy_ &&
      (int32_t)(nowMs - audioReactAt_) >= 0) {
    float level = s.audioLevel;
    float floor = s.audioFloor > 0.001f ? s.audioFloor : 0.005f;
    float ratio = level / floor;
    // Loud bang (> ~6× floor or absolute > 0.2): startle
    if (level > AUDIO_BANG_LVL) {
      audioReactAt_ = nowMs + AUDIO_BANG_COOL_MS;
      react(EX_DIZZY, 2000, false, true, "a loud noise");
    }
    // Voice detected (> ~3× floor for several frames — Listener already sets this flag)
    else if (s.voice && s.soundDirValid) {
      audioReactAt_ = nowMs + AUDIO_VOICE_COOL_MS;
      face_->lookAt((-s.soundDir / 60.0f), 0.05f, 1200);
      react(EX_CURIOUS, 1800, false, false, "it heard someone");
    }
    // Soft ambient presence (above floor but below voice): ears twitch toward source
    else if (ratio >= AUDIO_WHISPER_RATIO && s.soundDirValid) {
      audioReactAt_ = nowMs + AUDIO_WHISPER_COOL_MS;
      face_->lookAt((-s.soundDir / 60.0f), 0.02f, 800);
      react(EX_LISTENING, 1500, false, false, "it heard something quiet");
    }
  }

  if (s.gesture != G_NONE && act_ != SHOW && (int32_t)(nowMs - touchIgnoreUntil_) >= 0) {
    if (aloneBefore > T_LONELY_MS && s.gesture != G_HOLD) {
      social_ = 1.0f;
      updateMood();
      const char *why = "touched after 10 min alone";
      if (!playAct(rng_.chance(0.5f) ? "Fireworks" : "Heartbeat", why)) react(EX_EXCITED, 4500, false, true, why);
      greeted_ = true;
      return;
    }
    onTouch(s);
    return;
  }
  // ---- going to sleep
  // (counted from the last sign of life: in a dark room with people it stays awake)
  uint32_t quiet = nowMs - darkSince_;
  if (alone_ < quiet) quiet = alone_;
  bool darkLong = s.dark && quiet > T_DARK_TO_SLEEP_MS;
  bool bedtime = night_ && alone_ > T_NIGHT_SLEEP_MS;
  if ((darkLong || bedtime || alone_ > T_SLEEP_MS) && act_ != SHOW && !(act_ == REACTING && !due(nowMs, until_))) {
    greeted_ = false;
    startDoze(darkLong ? "dark and still for 8 s" : (bedtime ? "it is night and nobody is there" : "alone for 45 min"));
    return;
  }

  updateMood();

  if (act_ == SHOW) {
    if (!face_->busy()) goRest("the show ended");
    return;
  }

  if (act_ == REACTING) {
    if (due(nowMs, until_) && !face_->moving()) goRest("the reaction is over");
    return;
  }

  // ---- AWAKE ------------------------------------------------------------------------
  if (restFace() != rest_) {
    goRest("mood changed");
    return;
  }

  // Body feelings
  if (s.climateValid && due(nowMs, climateNext_) && !face_->busy()) {
    climateNext_ = nowMs + 45000;
    if (s.tempC >= HOT_ABOVE_C) {
      react(EX_HOT, 5000, false, true, "it is hot");
      return;
    }
    if (s.tempC <= COLD_BELOW_C) {
      react(EX_COLD, 5000, false, true, "it is cold");
      return;
    }
  }

  // The face is the resting state: the clock page is opened by the user (launcher)
  // and never appears on its own.

  if (due(nowMs, idleNext_) && !face_->busy()) {
    if (rng_.unit() < ACT_CHANCE) {
      int act = pickAct();
      if (act >= 0 && face_->playAct(act, rest_)) {
        enter(SHOW, "idle: an act");
        voice_ = true;
        return;
      }
    }
    react(pickIdle(), (uint32_t)rng_.rangeInt(2500, 5200), false, false, "idle: a face");
  }
}
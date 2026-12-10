// The face animation engine: expressions, transitions (emotion graph), acts,
// life layers (breathing, wobble), gaze, blinks, and composition for the renderer.
#ifndef FACE_FACEENGINE_H
#define FACE_FACEENGINE_H

#include "FaceCommon.h"
#include "FaceRenderer.h"
#include "Decor.h"
#include "ExpressionGraph.h"
#include "Expressions.h"
#include "Acts.h"

class Canvas;
struct SensorState;

class FaceEngine {
 public:
  // Activity states for rendering.
  enum { ACT_BACK = 0, ACT_FRONT = 1, ACT_POST = 2 };

  void begin(uint32_t seed, uint8_t startExpr);
  void update(uint32_t nowMs);
  void render(Canvas &c);

  // ---- manual control ----
  void snapTo(uint8_t expr);      // jump immediately
  void goTo(uint8_t expr, bool urgent = false);  // morph via graph
  void blink();                    // trigger a blink
  void wink(bool leftEye);
  void flinch(bool leftEye, uint32_t holdMs);
  void lookAt(float x, float y, uint32_t holdMs);
  uint8_t takeChirp();

  // Acts
  bool playAct(int actIndex, uint8_t thenExpr = EX_NONE);
  void stopShow();
  bool actActive() const { return act_ != nullptr; }
  const ActDef *act() const { return act_; }
  float actTime() const { return act_ ? actFrame_.t : 0.0f; }
  bool showing() const { return act_ != nullptr; }

  // Expression state
  uint8_t current() const { return cur_; }
  uint8_t heading() const { return next_; }
  uint8_t target() const { return target_; }
  bool moving() const { return moving_; }
  float progress() const { return p_; }
  uint8_t mood() const { return Expressions::get(cur_).mood; }
  Rgb ink() const { return ink_; }
  bool busy() const { return moving_ || pathPos_ < pathLen_; }
  int pathLength() const { return pathLen_; }
  int pathPosition() const { return pathPos_; }
  uint8_t pathNode(int i) const { return path_[i]; }

  // Gaze
  float gazeX() const { return gx_.pos; }
  float gazeY() const { return gy_.pos; }
  void setAutoGaze(bool on) { autoGaze_ = on; }
  void setAutoBlink(bool on) { autoBlink_ = on; }

  // Ears
  float earLeft() const { return ears_.left; }
  float earRight() const { return ears_.right; }

  // Curtain (for info screen)
  float curtain() const { return curtain_; }
  void setCurtain(bool on) { curtainTarget_ = on; }

  // Eye accessors for Brain
  float eyeX(int e) const { return eyeX_[e]; }
  float eyeY(int e) const { return eyeY_[e]; }
  float eyeW(int e) const { return eye_[e].w; }
  float eyeH(int e) const { return eye_[e].h; }

  // ---- the frame that is on the glass right now ---------------------------------
  // Everything the renderer is about to draw, in face units: the composed eyes (the
  // ones with the perspective, the blink and the gaze already applied), the mouth,
  // the colour and the weight of every decoration. The web page draws this frame, so
  // the browser shows the face of the robot and not an approximation of it.
  struct Snapshot {
    float eyeX[2], eyeY[2];   // centres of the eyes
    EyeParams eye[2];         // the composed eyes (shape, lids, pupil)
    uint8_t kind[2];          // EK_SHAPE, EK_HEART, ...
    float blink[2];           // 0 open .. 1 shut
    MouthParams mouth;
    float mouthX, mouthY;
    Rgb ink;                  // the colour of the eyes and the mouth
    float gazeX, gazeY;       // -1..1
    float decor[DECOR_COUNT]; // the weight of every decoration (0..1)
    float time;               // the animation clock of the engine
    uint8_t current, next;    // the expression on screen and the one it goes to
    bool moving;
    float blend;              // 0..1 between current and next
    bool actActive;
    const char *actName;
    float actTime;
    float actDur;
  };
  void snapshot(Snapshot &out) const;

  // Wobble layer for life motion
  struct Layer { float dx, dy, sw, sh, lid; };
  Layer wobble(const WobbleDef &w) const;

 private:
  // Expression graph navigation
  void route(uint8_t expr, bool urgent);
  void nextHop();
  void startHop(uint8_t node, float ms, uint8_t easing);
  void settle(uint8_t expr);

  // Acts
  void startPending();
  void updateAct(float dt);

  // Sub-systems
  void updateBase();
  void updateDecor(float dt);
  void updateGaze(float dt);
  void updateBlink(float dt);
  void updateCurtain(float dt);
  void compose();

  // Data
  Rng rng_;
  Spring gx_, gy_;
  uint32_t nowMs_ = 0, lastMs_ = 0;
  float time_ = 0.0f;
  bool started_ = false;

  // Expression graph
  uint8_t cur_ = EX_NORMAL, next_ = EX_NORMAL, target_ = EX_NORMAL;
  bool moving_ = false;
  float p_ = 0.0f, blend_ = 1.0f;
  float hopMs_ = 350.0f;
  uint8_t hopEase_ = EASE_IN_OUT;
  uint8_t path_[16];
  int pathLen_ = 0, pathPos_ = 0;
  bool urgent_ = false;
  uint8_t fromKind_[2], baseKind_[2];
  float baseClose_[2] = {0, 0};

  // Base pose being morphed
  FacePose base_, from_;
  Rgb ink_, fromInk_;

  // Life layers
  EarDef ears_;
  float decor_[18];

  // Gaze
  float gazeTx_ = 0, gazeTy_ = 0;
  bool gazeManual_ = false, autoGaze_ = true, autoBlink_ = true;
  uint32_t gazeHoldUntil_ = 0, gazeNextMs_ = 0;
  uint32_t blinkNextMs_ = 0;
  bool blinkAgain_ = false;

  // Blink
  float blinkT_[2] = {-1, -1};
  float blinkNow_[2] = {0, 0};
  uint32_t flinchUntil_[2] = {0, 0};

  // Curtain (sleep transition)
  float curtain_ = 0;
  bool curtainTarget_ = false;

  // Acts
  const ActDef *act_ = nullptr;
  int pendingAct_ = -1;
  uint8_t afterShow_ = EX_NONE;
  uint32_t actStartMs_ = 0;
  float actDur_ = 0.0f;  // the duration of the running act (the "Say" one grows with the text)
  float actPrevT_ = -1;
  ActFrame actFrame_;

  // Idle
  uint32_t idleNext_ = 0;
  uint8_t dozeStep_ = 0;
  uint32_t darkSince_ = 0;
  bool wasDark_ = false;
  uint32_t climateNext_ = 0, infoNext_ = 0, snoreNext_ = 0;
  bool greeted_ = false;

  // Touch tracking for acts
  uint8_t pokes_ = 0, strokes_ = 0;
  int nextAct_ = -1;
  uint32_t pokeAt_ = 0, strokeAt_ = 0;

  // Voice
  bool voice_ = false;
  uint8_t chirp_ = CH_NONE;

  // Renders
  float eyeX_[2], eyeY_[2];
  EyeParams eye_[2];
  MouthParams mouth_;
  float mouthX_, mouthY_;
};

#endif
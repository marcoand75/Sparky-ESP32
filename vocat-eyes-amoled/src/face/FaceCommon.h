// Common types shared between FaceEngine, Acts, Decor, and other face modules.
// This avoids circular includes and duplicate definitions.
#ifndef FACE_COMMON_H
#define FACE_COMMON_H

#include <stdint.h>
#include "../core/Canvas.h"
#include "../core/Color.h"
#include "FaceTypes.h"
#include "../core/MathUtil.h"

// ---- ActFrame: state during an act --------------------------------------------
struct ActFrame {
  float t, tPrev;  // seconds since the act started, now and on the frame before
  float duration;
  FacePose pose;
  uint8_t kind[2];
  bool eyeOn[2];      // false = that eye is not drawn
  float dx[2], dy[2]; // extra offset of each eye, px on screen
  float gazeX, gazeY; // where it looks, -1..1 (+x right, +y up)
  float blink[2];     // 0 open .. 1 shut
  bool halo;          // draw a dark rim around the eyes
  Rgb ink;            // color of the eyes and the mouth
  EarDef ears;
  uint8_t chirp;      // sound to start on this frame

  // True on the frame where the act goes past the moment `at`.
  bool crossed(float at) const { return tPrev < at && t >= at; }
};

// ---- FaceFrame: complete face state for one frame (passed to act draw fns) ---
struct FaceFrame {
  float cx[2];      // eye centers X
  float cy[2];      // eye centers Y
  float w[2];       // eye widths
  float h[2];       // eye heights
  float gazeX, gazeY; // gaze direction (-1..1)
  float mouthX, mouthY, mouthW; // mouth position and width
  float time;       // animation time
  Rgb ink;          // face color
};

// ---- ActDef: one act definition ------------------------------------------------
enum ActLayer : uint8_t { ACT_BACK = 0, ACT_FRONT, ACT_POST };

typedef void (*ActPoseFn)(ActFrame &f);
typedef void (*ActDrawFn)(Canvas &c, const ActFrame &f, const FaceFrame &face, uint8_t layer);

struct ActDef {
  const char *name;
  float duration;  // seconds
  uint8_t base;    // face where it starts and ends; EX_NONE = over whatever face is on
  uint8_t moods;   // moods that like to play it, bit mask (1 << MOOD_x)
  ActPoseFn pose;
  ActDrawFn draw;  // may be null
};

#define MOODS_ANY 0xFF
#define IN_MOOD(m) (1u << (m))

// ---- Layer for pose composition -----------------------------------------------
struct Layer {
  float dx, dy;  // position offset
  float sw, sh;  // width/height scale
  float lid;     // extra lid closure
};

#endif
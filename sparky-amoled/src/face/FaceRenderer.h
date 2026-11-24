// Procedural face renderer: eyes, mouth, decorations, and geometric helpers.
// All drawing is done in face units (see core/Canvas.h).
#ifndef FACE_FACERENDERER_H
#define FACE_FACERENDERER_H

#include <stdint.h>

#include "FaceTypes.h"
#include "../core/Canvas.h"
#include "../core/Color.h"

// Constants for the glass geometry (used by keepOnGlass, glassHalfWidth).
// Use DISC_CX, DISC_CY, DISC_R from core/Canvas.h

namespace FaceRenderer {

// Glow amount for lit eyes (0..1.5).
void setGlow(float amount);

// Half-width of the round glass at vertical position y.
float glassHalfWidth(float y);

// Keep a point inside the round glass with a margin.
void keepOnGlass(float &x, float &y, float margin);

// ---- decorations ----------------------------------------------------------------

// Heart shape.
void drawHeart(Canvas &c, float cx, float cy, float rx, float ry, const Paint &p);

// Drop shape (tear, sweat).
void drawDrop(Canvas &c, float cx, float cy, float r, const Paint &p);

// Four-pointed star.
void drawStar4(Canvas &c, float cx, float cy, float r, const Paint &p);

// Five-pointed star with rotation.
void drawStar5(Canvas &c, float cx, float cy, float rx, float ry, float rot, const Paint &p);

// Sphere / ball (moon, planets).
void drawBall(Canvas &c, float cx, float cy, float rx, float ry, const Paint &p);

// ---- eye ------------------------------------------------------------------------

// Draw an eye of any kind. `left` = true for left eye on screen (inner = +1).
// `kind` = EK_SHAPE, EK_HEART, EK_CROSS, EK_CHEVRON, EK_SPIRAL, EK_STAR, EK_RING.
// `time` = animation time for spirals, rings, stars.
// `grow` = extra radius for pop animations.
// `ink` = color of the eye.
// `lit` = true for the normal lit eye, false for a flat silhouette (shadows, reflections).
void drawEye(Canvas &c, float cx, float cy, const EyeParams &p, uint8_t kind,
             bool left, float time, Rgb ink, float grow = 0.0f, bool lit = true);

// ---- mouth ----------------------------------------------------------------------

// Draw a mouth. `open` = 0..1, `curve` = sagitta (+ = smile, - = frown),
// `tilt` = + right end higher (smirk).
void drawMouth(Canvas &c, float cx, float cy, const MouthParams &m, Rgb ink);

}  // namespace FaceRenderer

#endif
// A small microphone at the bottom of the glass: a tap on it starts (or ends) the
// conversation, for when the wake word does not hear you. Its color tells the state.
#ifndef UI_MICICON_H
#define UI_MICICON_H

#include <stdint.h>

#include "../core/Canvas.h"
#include "../voice/Talk.h"

namespace MicIcon {

// Position in face units (the screen is 368x448, button bar at bottom)
const float X = 184.0f;
const float Y = 424.0f;  // in the button bar area
const float HIT_R = 20.0f;  // generous: a fingertip is wide

bool hit(float x, float y);
void draw(Canvas &c, Talk::State state, uint32_t nowMs);

}  // namespace MicIcon

#endif
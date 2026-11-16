// A small microphone at the bottom of the glass: a tap on it starts (or ends) the
// conversation, for when the wake word does not hear you. Its color tells the state.
#ifndef UI_MICICON_H
#define UI_MICICON_H

#include <stdint.h>

#include "../../Config.h"
#include "../core/Canvas.h"
#include "../voice/Talk.h"

namespace MicIcon {

// Position in FACE UNITS (the drawing API takes face units, not pixels).
// The microphone sits in the bottom bar, between the two touch buttons: the
// middle of the glass in pixels is the middle of the 128 unit stage in face
// units, and the bar row is the row of the buttons.
const float X = Canvas::fromPxX(SCREEN_W * 0.5f);  // 64 units = 184 px
const float Y = Canvas::fromPxY(BTN_Y);            // 102.6 units = 424 px
const float HIT_R = 26.0f;  // as wide as the on-glass buttons

bool hit(float x, float y);
// `always` keeps the icon on the home even when the conversation is off (a setting):
// dimmed, so the user still finds it.
// `recording` lights the microphone while the push-to-talk is recording, whatever the
// assistant: it is the same icon, not a new one.
void draw(Canvas &c, Talk::State state, uint32_t nowMs, bool always = false, bool recording = false);

}  // namespace MicIcon

#endif

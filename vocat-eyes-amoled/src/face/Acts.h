// Acts: short animations where the face does something (plays pong, sneezes,
// follows a fly...). They tell a small story, and they are computed, not
// stored: each act is a pure function of time that moves the eyes and draws
// its props.
//
// An act starts and ends on its base face, so it hangs from the emotion graph
// like any other node: the engine walks to the base face, plays the act and
// carries on.
#ifndef FACE_ACTS_H
#define FACE_ACTS_H

#include "FaceCommon.h"
#include "FaceRenderer.h"

// ActDef, ActFrame, ActLayer, ActPoseFn, ActDrawFn, MOODS_ANY, IN_MOOD
// are all defined in FaceCommon.h

namespace Acts {
int count();
const ActDef &get(int i);
inline const ActDef &get(uint8_t i) { return get((int)i); }
// -1 when not found (case insensitive)
int find(const char *name);
// Text shown by the act "Say" (copied, up to 20 characters).
void setText(const char *text);
const char *text();
}  // namespace Acts

#endif
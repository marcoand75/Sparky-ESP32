// The network indicator: the one glyph that says, on every screen, how the link is.
//
// Four states, as the user asked for:
//   CONNECTED   three solid arcs, green          (the link is up)
//   CONNECTING  the arcs fill up, one by one, amber
//   SCANNING    a rotating dot under the arcs, blue   (searching for the network)
//   FAILED      a red cross, no arcs              (the retries are over)
//
// It is drawn by the shell on every page (top right), so the answer to "is it
// connected?" never depends on which app is in front. The face's HUD calls it too.
#ifndef UI_NETBADGE_H
#define UI_NETBADGE_H

#include "../core/Canvas.h"
#include "../net/Net.h"

namespace NetBadge {

// `right` is the right edge in face units; `top` the top of the glyph.
void draw(Canvas &c, float right, float top, uint32_t nowMs);

// The colour of the current state (the same the glyph uses): for the text pages.
// It is a 24-bit Rgb: a uint16_t would truncate it to 0x00E07A (the red of the green
// would be lost), which is what happened when the type was narrower than the colour.
Rgb color();

}  // namespace NetBadge

#endif
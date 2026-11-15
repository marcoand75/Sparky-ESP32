// The status bar: the fixed strip at the top of the glass. One manager, one geometry,
// every item optional (Settings -> Statusbar).
//
// Before this the top of the screen was drawn by three different pieces at three
// different positions (NetBadge top-right, NetActivity top-left on top of the battery,
// the battery in the corner): the battery cell and the activity chip overlapped and the
// sizes did not match. Here the layout is computed once, right to left, so the items can
// never collide.
#ifndef UI_STATUSBAR_H
#define UI_STATUSBAR_H

#include <stdint.h>

#include "../core/Canvas.h"
#include "../hw/Battery.h"
#include "../ui/Settings.h"

namespace StatusBar {

// `full` is the home screen: battery on the left and the right cluster. A page passes
// false and gets only the right cluster (its header owns the left half).
void draw(Canvas &c, const BatteryState &b, bool full, uint32_t nowMs);

}  // namespace StatusBar

#endif

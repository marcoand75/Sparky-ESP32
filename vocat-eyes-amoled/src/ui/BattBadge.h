// The battery of the robot, in the corner of the home screen: a small cell, the
// percentage next to it and a bolt while charging. Nothing is drawn when the PMU has no
// reading (usb only / no pack): an empty cell would be a lie.
#ifndef UI_BATTBADGE_H
#define UI_BATTBADGE_H

#include <stdint.h>

#include "../core/Canvas.h"
#include "../hw/Battery.h"

namespace BattBadge {

// x,y is the top-left corner of the cell (face units).
void draw(Canvas &c, const BatteryState &b, float x, float y);

}  // namespace BattBadge

#endif

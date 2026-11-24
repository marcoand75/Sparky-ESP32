#ifndef UI_NETACTIVITY_H
#define UI_NETACTIVITY_H

#include <stdint.h>

#include "../core/Canvas.h"

// The little pulses next to the network badge: the Wi-Fi fan lights when something goes
// over the link, the chip when the CPU works on a request. The status bar places them,
// so the module exposes both the level (0..1) and the drawing at a given point.
namespace NetActivity {

void wifi();  // a network event happened (a request, a fetch, the badge)
void cpu();   // the web service did some work
void tick(uint32_t now);

// How lit the two icons are right now (0 = off).
float wifiLevel(uint32_t now);
float cpuLevel(uint32_t now);

// Draw at a centre (face units). Kept separate from the layout on purpose.
void drawWifi(Canvas &c, float cx, float cy, uint32_t now);
void drawChip(Canvas &c, float cx, float cy, uint32_t now);

}  // namespace NetActivity

#endif

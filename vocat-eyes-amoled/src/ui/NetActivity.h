// Two small indicators in the top-left corner of every page:
//   * a Wi-Fi fan, lit while a request or a response is on the air;
//   * a chip, lit while the firmware is working on an API request.
// Both are semi-transparent and disappear when there is nothing to show.
#ifndef UI_NETACTIVITY_H
#define UI_NETACTIVITY_H

#include <stdint.h>

#include "../core/Canvas.h"

namespace NetActivity {

// Call when a packet goes out or comes in (HTTP request, response, WebSocket frame).
void wifi();
// Call when a request is parsed, filtered, measured or answered.
void cpu();
// Once per frame: ages the two glows.
void tick(uint32_t now);
// Draws the two icons (nothing when both are idle).
void draw(Canvas &c, uint32_t now);

}  // namespace NetActivity

#endif
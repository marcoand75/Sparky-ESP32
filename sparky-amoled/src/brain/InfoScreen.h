// System information page: the clock, the battery, and the state of everything the
// robot can actually measure. Opened by the launcher, never on its own.
#ifndef BRAIN_INFOSCREEN_H
#define BRAIN_INFOSCREEN_H

#include <stdint.h>

#include "../core/Canvas.h"
#include "Sensors.h"

namespace InfoScreen {

// Everything the page shows, filled by the caller from the live objects.
struct InfoData {
  const char *net = "";        // SSID (or the Wi-Fi status when not connected)
  bool netOk = false;          // the link is up
  const char *ip = "";         // device IP, "" when unknown
  bool sdMounted = false;
  uint32_t sdMb = 0;           // card size
  bool fsMounted = false;
  uint32_t fsFreeKb = 0;       // free space on the internal flash
  uint32_t freeKb = 0;         // free internal RAM
  uint32_t uptimeS = 0;
  bool assistant = false;      // a conversation is open
  const char *build = "";
};

// `time` is seconds since the page opened (for the fade-in).
void draw(Canvas &c, const SensorState &s, float time, const InfoData &d);

}  // namespace InfoScreen

#endif
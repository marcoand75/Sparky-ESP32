// Watch face shown instead of the eyes: clock hands, time, temperature and
// humidity on arcs around the round glass.
#ifndef BRAIN_INFOSCREEN_H
#define BRAIN_INFOSCREEN_H

#include "../core/Canvas.h"
#include "Sensors.h"

namespace InfoScreen {
// `net`: the Wi-Fi line (SSID or status) when not connected; `netOk` paints it green.
// `ip`: the device IP to show when connected (may be null).
// `sdMounted`: true when the SD card is present and accessible.
void draw(Canvas &c, const SensorState &s, float time, const char *net = nullptr, bool netOk = false, bool sdMounted = false,
          const char *ip = nullptr);
}

#endif
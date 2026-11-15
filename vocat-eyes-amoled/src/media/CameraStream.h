// A camera on the glass: an MJPEG stream (multipart/x-mixed-replace) or a JPEG snapshot
// URL polled a few times a second. The URL and the optional basic credentials come from
// /config.json ("streams"), so the page can be started from the robot itself.
//
// The work happens in a task of its own: the HTTP read and the JPEG decode are slow and
// must never stall the glass. The decoded frame lives in PSRAM (368x448 RGB565), like the
// gallery's; the screen blits it.
#ifndef MEDIA_CAMERASTREAM_H
#define MEDIA_CAMERASTREAM_H

#include <stdint.h>

namespace CameraStream {

// Starts pulling `url`. Returns false when there is nothing to open (no url, no memory)
// or when a stream is already running.
bool start(const char *url, const char *user, const char *pass);
void stop();
bool active();

// Frames decoded since start (0 = no picture yet) and the last frame, 368x448 RGB565.
uint32_t frames();
const uint16_t *pixels();

// A short word for the UI: "collego", "ok", "http 401", "errore", "memoria".
const char *status();

}  // namespace CameraStream

#endif

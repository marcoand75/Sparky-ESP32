// A very small profiler: how long each part of the loop takes.
//
// It exists to answer "why is the glass slow while a song plays?": the numbers
// are printed every few seconds and can be read from the serial console or from
// /api/perf, so the answer is measured, not guessed.
#ifndef BRAIN_PERF_H
#define BRAIN_PERF_H

#include <stdint.h>

namespace Perf {

enum Slot : uint8_t {
  S_SENSORS = 0,  // sensors.update()
  S_BRAIN,        // brain.update() (the face state machine)
  S_FACE,         // face.render()
  S_WEB,          // WebService::poll()
  S_UI,           // the screen's own update()
  S_PUSH,         // lcd.push()
  S_DECODE,       // one minimp3 frame (music task)
  S_DRAW,         // drawing the active screen
  S_SDREAD,       // one SD read inside the decoder
  S_COUNT
};

void begin();
// Record how long a section took, in microseconds.
void add(Slot s, uint32_t us);
// Call once per frame with the whole frame time (microseconds).
void frame(uint32_t us);
// Print the averages every 5 s; call from the main loop.
void tick(uint32_t nowMs);
// One line for the web / the serial console.
void report(char *out, int n);

}  // namespace Perf

#endif
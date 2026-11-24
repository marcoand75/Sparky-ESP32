// A ring buffer that captures the serial output (the same bytes that go to the
// UART), so the web page can show the log in real time. The Serial object is
// wrapped by LogSerial (see LogSerial.h), which tees every write here.
#ifndef CORE_LOGBUFFER_H
#define CORE_LOGBUFFER_H

#include <Arduino.h>

class LogBuffer {
 public:
  static void push(const uint8_t *b, size_t l);
  // The bytes written since `since` (an absolute counter). If the buffer wrapped,
  // only the newest bytes are returned (the caller sees a gap and can resync).
  static String text(uint32_t since);
  static uint32_t size() { return total_; }

 private:
  static char buf_[8192];
  static uint32_t head_;   // next write position
  static uint32_t total_;  // total bytes ever written
};

#endif
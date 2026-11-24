#include "LogBuffer.h"

char LogBuffer::buf_[8192];
uint32_t LogBuffer::head_ = 0;
uint32_t LogBuffer::total_ = 0;

void LogBuffer::push(const uint8_t *b, size_t l) {
  for (size_t i = 0; i < l; i++) {
    buf_[head_] = (char)b[i];
    head_ = (head_ + 1) % sizeof(buf_);
    total_++;
  }
}

String LogBuffer::text(uint32_t since) {
  String out;
  uint32_t n = total_ - since;
  if (n > sizeof(buf_)) {  // the buffer wrapped: only the newest bytes survive
    since = total_ - sizeof(buf_);
    n = sizeof(buf_);
  }
  // reserve, then append the bytes in order (oldest to newest)
  out.reserve(n);
  for (uint32_t i = 0; i < n; i++) {
    uint32_t idx = (head_ - n + i + sizeof(buf_)) % sizeof(buf_);
    out += buf_[idx];
  }
  return out;
}
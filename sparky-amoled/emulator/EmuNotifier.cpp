// The notifier on the desktop.
//
// The real Notifier (src/core/Notifier.cpp) owns a queue of messages, drives the voice
// and the balloon of the face. On the desktop there is no face and no voice, so the
// queue is not needed: the stub accepts the messages, counts them and answers that
// nothing is on the glass. The firmware only uses it to post system messages and to
// let a touch cancel them, so nothing is lost.
#include "../src/core/Notifier.h"

Notifier notifier;

void Notifier::begin(Player *, Brain *) {}

int Notifier::post(const char *text, const NotifierOpts &o) {
  (void)o;
  if (!text || !*text) return 0;
  shown_++;
  return (int)nextId_++;
}

void Notifier::cancel() {}
void Notifier::clear() {
  nOrder_ = 0;
  cur_ = -1;
}
bool Notifier::active() const { return false; }
int Notifier::queued() const { return 0; }
const char *Notifier::currentText() const { return ""; }
uint32_t Notifier::shown() const { return shown_; }
void Notifier::poll(uint32_t nowMs) { (void)nowMs; }
void Notifier::audioDone(int id) { (void)id; }
bool Notifier::tap(float x, float y) {
  (void)x;
  (void)y;
  return false;
}
bool Notifier::respond(bool yes) {
  (void)yes;
  return false;
}
bool Notifier::awaitingResponse() const { return false; }
uint8_t Notifier::lastResponse() const { return lastResponse_; }
uint32_t Notifier::lastResponseId() const { return lastResponseId_; }
bool Notifier::currentInteractive() const { return false; }
uint32_t Notifier::currentId() const { return 0; }

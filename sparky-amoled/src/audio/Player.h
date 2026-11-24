// Plays sound through the speaker: a queue of 16 kHz mono samples in PSRAM that its own
// task drains into the I2S bus. Any rate (24 kHz, 44.1 kHz, ...) is resampled on the way in,
// and the chirps of the face are synthesized here (the speaker is the buzzer of this robot).
#ifndef AUDIO_PLAYER_H
#define AUDIO_PLAYER_H

#include <stddef.h>
#include <stdint.h>

class AudioIo;
class Codec;

class Player {
 public:
  bool begin(AudioIo *io, Codec *codec);
  // Queues mono 16 kHz samples. Safe from any task.
  void push16k(const int16_t *pcm, size_t n);
  // Queues mono 24 kHz samples (what Gemini sends), resampled to 16 kHz.
  void push24k(const int16_t *pcm, size_t n);
  // Queues mono samples at any rate (8 kHz .. 96 kHz), resampled to 16 kHz. The caller
  // says the rate: the server answers with a WAV, and the rate is the one in its header.
  void pushPcm(const int16_t *pcm, size_t n, int srcRate);
  // Drops what is queued (somebody interrupted the robot).
  void clear();
  // True while sound comes out and for a short tail after.
  bool playing() const;
  // When the first sample really came out of the speaker (0 = never): the speech balloon
  // is timed on this, not on when the chunk was queued (the ring can hold some of it).
  uint32_t firstSoundMs() const { return firstSoundMs_; }
  // Queued seconds.
  float queuedSeconds() const;
  // Diagnostics: was the ring allocated, how big is it, what is queued (in samples).
  bool ok() const { return ring_ != nullptr; }
  uint32_t capacity() const { return size_; }
  uint32_t queuedSamples() const { return (head_ - tail_) & (size_ - 1); }
  uint32_t head() const { return head_; }
  uint32_t tail() const { return tail_; }
  // How many samples push16k wrote since boot: if it stays 0, nothing reaches the queue.
  uint32_t pushedStat() const { return pushed_; }
  // A chirp of the face (CH_*), if nothing else is playing.
  void chirp(uint8_t chirp);

 private:
  static void taskEntry(void *arg);
  void task();
  size_t pop(int16_t *out, size_t n);
  void sweep(float f0, float f1, uint32_t ms);
  void silence(uint32_t ms);

  AudioIo *io_ = nullptr;
  Codec *codec_ = nullptr;
  int16_t *ring_ = nullptr;
  uint32_t size_ = 0;
  volatile uint32_t head_ = 0, tail_ = 0;  // head: next write, tail: next read
  volatile uint32_t lastSoundMs_ = 0;
  volatile uint32_t firstSoundMs_ = 0;  // the first sample that really came out
  // 24 -> 16 kHz: the group of three being collected
  int16_t grp_[3] = {0, 0, 0};
  uint8_t grpN_ = 0;
  // Any rate -> 16 kHz: the position of the next sample inside the chunk being queued
  // (Q16: the integer part is the sample index, the fractional part the interpolation).
  // It is kept between the calls so the chunks join without a click.
  uint64_t pos_ = 0;
  volatile uint32_t pushed_ = 0;  // diagnostic: samples written by push16k
  float phase_ = 0.0f;
};

#endif
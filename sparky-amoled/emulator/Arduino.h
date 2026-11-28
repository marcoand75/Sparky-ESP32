// Arduino API for Windows (ESP32 core 3.x flavour): just enough for the sketch
// to build and run inside the emulator. Inputs and outputs go to EmuHw.
#ifndef Arduino_h
#define Arduino_h

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- device mocks (String, Print, File, Wire, SD_MMC, ESP, heap_caps, ...) --------
// Pulled in FIRST: the HWCDC below derives from Print, and Print needs String.
#include "EmuMocks.h"

#define HIGH 0x1
#define LOW 0x0
#define INPUT 0x01
#define OUTPUT 0x03
#define INPUT_PULLUP 0x05
#define INPUT_PULLDOWN 0x09

#define PROGMEM
#define F(x) (x)
#define constrain(amt, low, high) ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))

typedef uint8_t byte;
typedef bool boolean;

unsigned long millis();
unsigned long micros();
void delay(unsigned long ms);
void delayMicroseconds(unsigned int us);
void yield();

void pinMode(int pin, int mode);
int digitalRead(int pin);
void digitalWrite(int pin, int value);
int analogRead(int pin);

long random(long howbig);
long random(long howsmall, long howbig);
void randomSeed(unsigned long seed);
long map(long x, long in_min, long in_max, long out_min, long out_max);

// LEDC, core 3.x: channels are picked by the pin
bool ledcAttach(uint8_t pin, uint32_t freq, uint8_t resolution);
bool ledcDetach(uint8_t pin);
bool ledcWrite(uint8_t pin, uint32_t duty);
uint32_t ledcWriteTone(uint8_t pin, uint32_t freq);

// The USB-CDC serial of the ESP32-S3: on the device the firmware's `Serial` IS a
// HWCDC, and the emulator mirrors that (main.cpp wraps it in a tee for the log).
class HWCDC : public Print {
 public:
  void begin(unsigned long baud);
  int available();
  int read();
  int peek();
  void flush();
  void setTxTimeoutMs(uint32_t) {}  // no blocking writes on the desktop console

  size_t write(uint8_t c) override;
  size_t write(const uint8_t *buffer, size_t size) override;

 private:
  void out(const char *s);
};

extern HWCDC Serial;
// The old name of the class, kept for the code that still mentions it.
typedef HWCDC HardwareSerial;

// The emulator's monotonic clock (Arduino.cpp).
uint64_t emuMillis();

#endif

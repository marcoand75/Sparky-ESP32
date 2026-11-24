// Desktop implementations of the parts of the firmware that cannot run on a PC:
// the network services (Net, WebService, Ble, VideoStream), the metrics log, the
// board init, the two network-backed screens (News, Stream), the FreeRTOS shims and
// the shared I2C bus. The I2C bus is the interesting one: it is backed by EmuHw so
// the real hardware drivers (Touch, Imu, Battery, Rtc) read a plausible robot.
#include <Arduino.h>

#include <string.h>
#include <math.h>

#include "EmuHw.h"

#include "../src/net/Net.h"
#include "../src/web/WebService.h"
#include "../src/ble/BleManager.h"
#include "../src/ble/VideoStream.h"
#include "../src/brain/Metrics.h"
#include "../src/hw/BoardInit.h"
#include "../src/ui/NewsScreen.h"
#include "../src/ui/StreamScreen.h"

// =====================================================================================
// globals the Arduino mocks declare
// =====================================================================================
SDFSClass SD_MMC;
LittleFSClass LittleFS;
WiFiClass WiFi;
EspClass ESP;

// =====================================================================================
// heap_caps / ps_malloc
// =====================================================================================
void *heap_caps_malloc(size_t size, int caps) { (void)caps; return malloc(size); }
void *heap_caps_calloc(size_t n, size_t size, int caps) { (void)caps; return calloc(n, size); }
void *heap_caps_realloc(void *p, size_t size, int caps) { (void)caps; return realloc(p, size); }
void heap_caps_free(void *p) { free(p); }
size_t heap_caps_get_free_size(int caps) { (void)caps; return 200000; }
size_t heap_caps_get_largest_free_block(int caps) { (void)caps; return 200000; }
size_t heap_caps_get_total_size(int caps) { (void)caps; return 320000; }
void *ps_malloc(size_t size) { return malloc(size); }
void *ps_calloc(size_t n, size_t size) { return calloc(n, size); }
void *ps_realloc(void *p, size_t size) { return realloc(p, size); }

uint32_t esp_random() {
  static uint32_t s = 0x12345678u;
  s = s * 1664525u + 1013904223u;
  return s;
}

// =====================================================================================
// POSIX bits
// =====================================================================================
int setenv(const char *name, const char *value, int overwrite) {
  (void)name; (void)value; (void)overwrite;
  return 0;
}
void configTime(long gmtOffset_sec, int daylightOffset_sec, const char *ntpServer1, ...) {
  (void)gmtOffset_sec; (void)daylightOffset_sec; (void)ntpServer1;
}

// =====================================================================================
// FreeRTOS-lite
// =====================================================================================
UBaseType_t uxTaskGetNumberOfTasks() { return 0; }
UBaseType_t uxTaskGetSystemState(TaskStatus_t *out, UBaseType_t n, uint32_t *total) {
  if (total) *total = 0;
  (void)out; (void)n;
  return 0;
}
UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t task) { (void)task; return 0; }
void vTaskDelay(TickType_t ticks) { (void)ticks; }
void vTaskDelayUntil(TickType_t *prev, TickType_t inc) { (void)prev; (void)inc; }
TaskHandle_t xTaskCreate(void (*f)(void *), const char *n, uint32_t s, void *a, UBaseType_t p,
                         TaskHandle_t *h) {
  (void)f; (void)n; (void)s; (void)a; (void)p;
  if (h) *h = nullptr;
  return nullptr;
}
BaseType_t xTaskCreatePinnedToCore(void (*f)(void *), const char *n, uint32_t s, void *a,
                                  UBaseType_t p, TaskHandle_t *h, BaseType_t core) {
  (void)f; (void)n; (void)s; (void)a; (void)p; (void)core;
  if (h) *h = nullptr;
  return 0;
}
BaseType_t xSemaphoreTake(SemaphoreHandle_t h, TickType_t t) { (void)h; (void)t; return 1; }
BaseType_t xSemaphoreGive(SemaphoreHandle_t h) { (void)h; return 1; }
SemaphoreHandle_t xSemaphoreCreateMutex() { return nullptr; }
SemaphoreHandle_t xSemaphoreCreateBinary() { return nullptr; }
SemaphoreHandle_t xSemaphoreCreateCounting(UBaseType_t a, UBaseType_t b) { (void)a; (void)b; return nullptr; }
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *s) { (void)s; return nullptr; }
QueueHandle_t xQueueCreate(UBaseType_t a, UBaseType_t b) { (void)a; (void)b; return nullptr; }
BaseType_t xQueueSend(QueueHandle_t h, const void *d, TickType_t t) { (void)h; (void)d; (void)t; return 1; }
BaseType_t xQueueReceive(QueueHandle_t h, void *d, TickType_t t) { (void)h; (void)d; (void)t; return 0; }
StreamBufferHandle_t xStreamBufferCreate(size_t a, size_t b) { (void)a; (void)b; return nullptr; }
StreamBufferHandle_t xStreamBufferCreateStatic(size_t a, size_t b, uint8_t *s, StaticStreamBuffer_t *c) {
  (void)a; (void)b; (void)s; (void)c;
  return nullptr;
}
size_t xStreamBufferSend(StreamBufferHandle_t h, const void *d, size_t n, TickType_t t) {
  (void)h; (void)d; (void)t; return n;
}
size_t xStreamBufferReceive(StreamBufferHandle_t h, void *d, size_t n, TickType_t t) {
  (void)h; (void)d; (void)n; (void)t; return 0;
}
TaskHandle_t xTaskGetCurrentTaskHandle() { return nullptr; }
void vTaskDelete(TaskHandle_t h) { (void)h; }

// =====================================================================================
// The shared I2C bus, backed by EmuHw.
//
// The four devices the firmware talks to:
//   0x15 CST820/CST816S touch controller
//   0x6B QMI8658 IMU
//   0x34 AXP2101 PMU (battery)
//   0x51 PCF85063A RTC
// =====================================================================================
namespace {
const uint8_t A_TOUCH = 0x15;
const uint8_t A_IMU = 0x6B;
const uint8_t A_PMU = 0x34;
const uint8_t A_RTC = 0x51;

uint8_t bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

// CST816S event state: the controller reports Down once, Contact while the
// finger remains, and Up on lift-off. The firmware uses that final event for
// an immediate release, so the mock must expose the same transition.
static bool emuTouchWasDown = false;
static int emuTouchLastX = 0, emuTouchLastY = 0;

void fillI2C(uint8_t addr, uint8_t reg, uint8_t *out, uint8_t n) {
  for (uint8_t i = 0; i < n; i++) out[i] = 0;
  if (addr == A_TOUCH) {
    if (reg == 0xA7) { out[0] = 0xB5; return; }  // "I am a CST816S"
    if (reg == 0x00) { out[0] = 0x00; return; }
    if (reg == 0x01) {
      // CST816S layout over the shared 6-byte window: b[1]=fingers,
      // b[2]=event + X-high, b[3]=X-low, b[4..5]=Y.
      int x = emuHw.touchX, y = emuHw.touchY;
      if (x < 0) x = 0;
      if (x >= SCREEN_W) x = SCREEN_W - 1;
      if (y < 0) y = 0;
      if (y >= SCREEN_H) y = SCREEN_H - 1;

      uint8_t event = 1;  // Up
      if (emuHw.touchDown) {
        if (!emuTouchWasDown) event = 0;  // Down
        else event = 2;                    // Contact
        emuTouchWasDown = true;
        emuTouchLastX = x;
        emuTouchLastY = y;
      } else {
        emuTouchWasDown = false;
        x = emuTouchLastX;
        y = emuTouchLastY;
      }

      out[0] = 0;
      out[1] = emuHw.touchDown ? 1 : 0;
      out[2] = (uint8_t)((event << 6) | ((x >> 8) & 0x0F));
      out[3] = (uint8_t)(x & 0xFF);
      out[4] = (uint8_t)((y >> 8) & 0x0F);
      out[5] = (uint8_t)(y & 0xFF);
      return;
    }
    return;
  }
  if (addr == A_IMU) {
    if (reg == 0x00) { out[0] = 0x05; return; }  // WHOAMI = QMI8658
    if (reg == 0x2E) { out[0] = 0x03; return; }  // STATUS0: accel+gyro data ready
    if (reg == 0x35) {
      // accel: 0, 0, ~1 g (m/s^2). rawAz for 1 g = 32768/4 = 8192? No: scale = 4*9.81/32768,
      // so 1 g (9.81 m/s^2) -> raw 8192. But main.cpp treats the magnitude as g (1.0), so we
      // emit the raw that reads back as 1.0 after the driver's scale: rawAz = 835 -> 835*4*9.81/32768 = 1.0.
      int16_t ax = 0, ay = 0, az = 835;
      out[0] = (uint8_t)(ax & 0xFF); out[1] = (uint8_t)((ax >> 8) & 0xFF);
      out[2] = (uint8_t)(ay & 0xFF); out[3] = (uint8_t)((ay >> 8) & 0xFF);
      out[4] = (uint8_t)(az & 0xFF); out[5] = (uint8_t)((az >> 8) & 0xFF);
      return;
    }
    if (reg == 0x3B) {  // gyro: all zero
      return;
    }
    return;
  }
  if (addr == A_PMU) {
    if (reg == 0x03) { out[0] = 0x4A; return; }  // chip id (accepted by Battery::begin)
    if (reg == 0x34) {                            // battery voltage, 14-bit mV
      uint16_t mv = (uint16_t)(emuHw.batteryMv & 0x3FFF);
      out[0] = (uint8_t)((mv >> 8) & 0x3F);
      out[1] = (uint8_t)(mv & 0xFF);
      return;
    }
    if (reg == 0x32) { return; }  // current: 0
    if (reg == 0x00) {            // status1: charge state + usb
      uint8_t s = emuHw.charging ? (uint8_t)(1u << 5) : (uint8_t)(2u << 5);
      if (emuHw.charging) s |= 0x08;
      out[0] = s;
      return;
    }
    if (reg == 0x18) { out[0] = (uint8_t)emuHw.batteryPct; return; }
    return;
  }
  if (addr == A_RTC) {
    double tod = (double)emuHw.rtcBase + (double)emuMillis() / 1000.0;
    long t = (long)tod;
    int sec = (int)(t % 60); if (sec < 0) sec += 60;
    int minute = (int)((t / 60) % 60);
    int hour = (int)((t / 3600) % 24);
    int day = emuHw.rtcDay;
    int month = emuHw.rtcMonth;
    int year = emuHw.rtcYear - 2000;
    if (reg == 0x00) { out[0] = 0x00; return; }  // CTRL1: running
    if (reg == 0x02) { out[0] = bcd((uint8_t)sec); return; }
    if (reg == 0x03) { out[0] = bcd((uint8_t)minute); return; }
    if (reg == 0x04) { out[0] = bcd((uint8_t)hour); return; }
    if (reg == 0x05) { out[0] = bcd((uint8_t)day); return; }
    if (reg == 0x07) { out[0] = bcd((uint8_t)month); return; }
    if (reg == 0x08) { out[0] = bcd((uint8_t)year); return; }
    return;
  }
}
}  // namespace

TwoWire Wire;

void TwoWire::begin() { begun_ = true; }
void TwoWire::begin(int) { begun_ = true; }
void TwoWire::beginTransmission(uint8_t addr) {
  txAddr_ = addr;
  txHasReg_ = false;
}
uint8_t TwoWire::write(uint8_t data) {
  if (!txHasReg_) { txReg_ = data; txHasReg_ = true; }
  return 1;
}
uint8_t TwoWire::write(const uint8_t *data, size_t n) {
  for (size_t i = 0; i < n; i++) write(data[i]);
  return (uint8_t)n;
}
uint8_t TwoWire::endTransmission(bool sendStop) {
  (void)sendStop;
  return 0;  // always ACK
}
void TwoWire::fillResponse(uint8_t addr, uint8_t reg, uint8_t n) {
  if (n > sizeof(rxBuf_)) n = sizeof(rxBuf_);
  fillI2C(addr, reg, rxBuf_, n);
  rxLen_ = n;
  rxIdx_ = 0;
}
uint8_t TwoWire::requestFrom(uint8_t addr, uint8_t n) {
  fillResponse(addr, txHasReg_ ? txReg_ : 0, n);
  txHasReg_ = false;
  return rxLen_;
}
int TwoWire::available() { return (int)(rxLen_ - rxIdx_); }
int TwoWire::read() { return rxIdx_ < rxLen_ ? rxBuf_[rxIdx_++] : -1; }
int TwoWire::peek() { return rxIdx_ < rxLen_ ? rxBuf_[rxIdx_] : -1; }

// =====================================================================================
// Board init (the desktop has no expander/PMU/display power sequence)
// =====================================================================================
void hwI2cBegin() { Wire.begin(); }
bool hwExpanderBegin() { return false; }
bool hwDisplayPowerCycle() { return false; }
bool hwPmuBegin() { return false; }
bool hwBoardInit() {
  Wire.begin();
  return false;
}
bool hwExpanderPresent() { return false; }
bool hwPmuPresent() { return false; }
bool hwSdCsSet(bool select) { (void)select; return false; }
bool hwPwrButtonPressed() { return false; }
void hwPmuDump() {}

// =====================================================================================
// Net
// =====================================================================================
namespace Net {
void begin(Settings *cfg) { (void)cfg; }
void poll(uint32_t nowMs) { (void)nowMs; }
NetworkSaveResult setCredentials(const char *ssid, const char *pass) {
  (void)ssid; (void)pass;
  return NetworkSaveResult::Created;
}
void retry() {}
void reloadFromSettings() {}
void clearCredentials() {}
NetState state() { return NetState::IDLE; }
bool connected() { return false; }
const char *ssid() { return ""; }
const char *ip() { return ""; }
int8_t rssi() { return 0; }
const char *reason() { return ""; }
uint8_t attempts() { return 0; }
uint8_t maxAttempts() { return 0; }
void requestScan() {}
int scanResult(NetAp *out, int max) { (void)out; (void)max; return 0; }
bool scanDone() { return true; }
bool scanBusy() { return false; }
NetworkSaveResult saveNetwork(const char *ssid, const char *pass, bool keepPassword,
                              const char *oldSsid) {
  (void)ssid; (void)pass; (void)keepPassword; (void)oldSsid;
  return NetworkSaveResult::Created;
}
int savedCount() { return 0; }
const NetSaved *savedAt(int i) { (void)i; return nullptr; }
int savedIndex(const char *ssid) { (void)ssid; return -1; }
NetworkForgetResult forgetSaved(const char *ssid) {
  (void)ssid;
  return NetworkForgetResult::Removed;
}
}  // namespace Net

// =====================================================================================
// WebService
// =====================================================================================
namespace WebService {
void begin(Sensors *sensors, SettingsApplyFn apply, GeminiLive *gemini, Codec *codec,
           Player *player, LevelsApplyFn levels, ScreenPowerFn screen, Listener *listener,
           AppJsonFn appJson) {
  (void)sensors; (void)apply; (void)gemini; (void)codec; (void)player; (void)levels; (void)screen;
  (void)listener; (void)appJson;
}
void setScreen(bool on) { (void)on; }
bool screenOn() { return true; }
void setScreenState(bool on) { (void)on; }
void configGet(JsonObject out) { (void)out; }
bool configPost(const String &body, bool &sd) { (void)body; sd = false; return false; }
void setAppJson(AppJsonFn fn) { (void)fn; }
void setAppControl(AppOpenFn open, AppCloseFn close) { (void)open; (void)close; }
void attach(Player *player, Listener *listener) { (void)player; (void)listener; }
void musicWarm() {}
void musicRelease() {}
void poll(Sensors *sensors, uint32_t nowMs) { (void)sensors; (void)nowMs; }
void pollPlayback(Player &player) { (void)player; }
bool isPlaying() { return false; }
const char *nowPlaying() { return ""; }
const char *coverPath() { return ""; }
void stopAll() {}
int musicCount() { return 0; }
const char *musicNameAt(int i) { (void)i; return ""; }
const char *musicCurrentName() { return ""; }
const char *musicPathAt(int i) { (void)i; return ""; }
bool musicPlayIndex(int i, int vol) { (void)i; (void)vol; return false; }
bool musicIsPlaying() { return false; }
bool isMusic() { return false; }
bool musicIsPaused() { return false; }
void musicPause(bool on) { (void)on; }
void musicStop() {}
void setMusicVolume(uint8_t v) { (void)v; }
uint8_t musicVolume() { return 0; }
const char *musicTitle() { return ""; }
void voiceRecordStart() {}
void voiceRecordStop() {}
void voiceTtsStart(const String &text) { (void)text; }
void chatAsk(const String &text) { (void)text; }
bool assistantIsGemini() { return false; }
bool voiceBusy() { return false; }
bool voiceRecording() { return false; }
bool voiceOk() { return false; }
const char *voiceHeard() { return ""; }
const char *voiceError() { return ""; }
bool voicePlaying() { return false; }
uint32_t voiceAudioMs() { return 0; }
uint32_t voiceAudioStartMs() { return 0; }
uint32_t voiceSpeechStartMs() { return 0; }
uint32_t voiceSpeechEndMs() { return 0; }
uint32_t voicePlayedMs() { return 0; }
void voiceAnswerDone() {}
void voiceAbort() {}
bool chatBusy() { return false; }
bool chatOk() { return false; }
const char *chatReply() { return ""; }
void showPhoto(const String &path) { (void)path; }
bool pendingPhoto(char *out, int n) { (void)out; (void)n; return false; }
void musicProgress(uint32_t &posSec, uint32_t &durSec) { posSec = 0; durSec = 0; }
bool musicEnded() { return false; }
bool screenshot(uint8_t *&png, size_t &len) { png = nullptr; len = 0; return false; }
void injectTap(int px, int py) { (void)px; (void)py; }
void injectSideButton(bool boot, bool longPress) { (void)boot; (void)longPress; }
void injectCommand(const char *line) { (void)line; }
}  // namespace WebService

// =====================================================================================
// Ble
// =====================================================================================
namespace Ble {
bool begin() { return false; }
void end() {}
bool started() { return false; }
bool startAdvertising() { return false; }
bool stopAdvertising() { return false; }
State state() { return State::OFF; }
const char *stateName() { return "OFF"; }
bool connected() { return false; }
const char *address() { return ""; }
uint32_t heapBeforeInit() { return 0; }
uint32_t heapAfterInit() { return 0; }
void notify(const char *text) { (void)text; }
char *takeWrite() { return nullptr; }
bool scanStart(uint32_t durationMs) { (void)durationMs; return false; }
bool scanBusy() { return false; }
int scanResults(ScanResult *out, int max) { (void)out; (void)max; return 0; }
int scanCount() { return 0; }
char *inspect(const char *addr, uint32_t timeoutMs) { (void)addr; (void)timeoutMs; return nullptr; }
void disconnect() {}
}  // namespace Ble

// =====================================================================================
// VideoStream
// =====================================================================================
namespace VideoStream {
void begin() {}
void end() {}
bool started() { return false; }
bool open(const char *url) { (void)url; return false; }
void close() {}
const char *url() { return ""; }
bool pump(uint32_t nowMs) { (void)nowMs; return false; }
State state() { return State::OFF; }
const char *stateName() { return "OFF"; }
const char *reason() { return ""; }
uint32_t frames() { return 0; }
uint32_t bytes() { return 0; }
uint32_t fps() { return 0; }
int width() { return 0; }
int height() { return 0; }
bool audioOpen(const char *url) { (void)url; return false; }
void audioClose() {}
bool audioActive() { return false; }
uint32_t audioBytes() { return 0; }
void audioPump() {}
}  // namespace VideoStream

// =====================================================================================
// Metrics (the RAM counters are all the dashboard needs here)
// =====================================================================================
namespace Metrics {
void setEnabled(bool on) { (void)on; }
bool enabled() { return false; }
void begin() {}
void loop(uint32_t nowMs) { (void)nowMs; }
void log(const char *type, const char *detail, float value) { (void)type; (void)detail; (void)value; }
void logPower(uint32_t up, int percent, int milliamps, bool usb, bool charging, int millivolts) {
  (void)up; (void)percent; (void)milliamps; (void)usb; (void)charging; (void)millivolts;
}
String statsJson() { return String("{}"); }
String statsRangeJson(uint32_t hours) { (void)hours; return String("{}"); }
String powerJson() { return String("[]"); }
String historyCsv() { return String(""); }
bool onSd() { return false; }
}  // namespace Metrics

// =====================================================================================
// The two network-backed screens: present so the shell links, but empty.
// =====================================================================================
NewsScreen newsScreen;

void NewsScreen::begin() {}
void NewsScreen::open() { open_ = true; drawn_ = false; }
void NewsScreen::close() { open_ = false; }
void NewsScreen::update(const SensorState &s, uint32_t nowMs) { (void)s; (void)nowMs; }
void NewsScreen::draw(Canvas &c, uint32_t nowMs) { (void)c; (void)nowMs; }
void NewsScreen::move(int d) { (void)d; }
void NewsScreen::requestRefresh() {}
void NewsScreen::lockState() const {}
void NewsScreen::unlockState() const {}

StreamScreen streamScreen;

void StreamScreen::begin() {}
void StreamScreen::open() { open_ = true; drawn_ = false; }
void StreamScreen::close() { open_ = false; playing_ = false; }
void StreamScreen::update(const SensorState &s, uint32_t nowMs) { (void)s; (void)nowMs; }
void StreamScreen::draw(Canvas &c, uint32_t nowMs) { (void)c; (void)nowMs; }
void StreamScreen::select(int i) { (void)i; }
void StreamScreen::move(int d) { (void)d; }
void StreamScreen::play() {}
void StreamScreen::stopPlay() {}
int StreamScreen::rowAt(float y) { (void)y; return 0; }
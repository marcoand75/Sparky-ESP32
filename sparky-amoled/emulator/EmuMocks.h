// Mock of the Arduino/ESP32 API surface the firmware needs to build and run on the
// desktop. Everything here is inert or, where it matters for the picture (the I2C
// devices: touch, IMU, PMU, RTC), backed by EmuHw so the sketch sees a plausible
// robot. It is included at the TOP of Arduino.h, so every file that includes
// <Arduino.h> (directly or through a device header) gets it.
#ifndef EMU_EMUMOCKS_H
#define EMU_EMUMOCKS_H

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <string>
#include <memory>
#include <vector>
#include <filesystem>

// The reason of the last boot (the diagnostics page shows it).
#include "esp_system.h"

// ---- Arduino String (WString) ----------------------------------------------------
class String {
 public:
  String() {}
  String(const char *s) { if (s) buf_ = s; }
  String(char c) { buf_ += c; }
  // The numbers: without them "String(idx)" would silently become a char and
  // the JSON of the host would show an empty field where the device shows the
  // number.
  String(int v) { buf_ = std::to_string(v); }
  String(unsigned int v) { buf_ = std::to_string(v); }
  String(long v) { buf_ = std::to_string(v); }
  String(unsigned long v) { buf_ = std::to_string(v); }
  String(long long v) { buf_ = std::to_string(v); }
  String(unsigned long long v) { buf_ = std::to_string(v); }
  String(float v) { buf_ = std::to_string(v); }
  String(double v) { buf_ = std::to_string(v); }
  const char *c_str() const { return buf_.c_str(); }
  unsigned int length() const { return (unsigned)buf_.size(); }
  bool empty() const { return buf_.empty(); }

  String &operator=(const char *s) { buf_ = s ? s : ""; return *this; }
  String &operator+=(const char *s) { if (s) buf_ += s; return *this; }
  String &operator+=(char c) { buf_ += c; return *this; }
  String &operator+=(const String &s) { buf_ += s.buf_; return *this; }
  String &operator+=(int v) { buf_ += std::to_string(v); return *this; }
  String &operator+=(unsigned int v) { buf_ += std::to_string(v); return *this; }
  String &operator+=(long v) { buf_ += std::to_string(v); return *this; }
  String &operator+=(unsigned long v) { buf_ += std::to_string(v); return *this; }
  String &operator+=(long long v) { buf_ += std::to_string(v); return *this; }
  String &operator+=(unsigned long long v) { buf_ += std::to_string(v); return *this; }
  String &operator+=(float v) { buf_ += std::to_string(v); return *this; }
  String &operator+=(double v) { buf_ += std::to_string(v); return *this; }

  bool operator==(const char *s) const { return buf_ == (s ? s : ""); }
  bool operator==(const String &s) const { return buf_ == s.buf_; }
  bool operator!=(const char *s) const { return !(*this == s); }
  bool operator!=(const String &s) const { return !(*this == s); }
  bool operator<(const char *s) const { return buf_ < (s ? s : ""); }
  bool operator>(const char *s) const { return buf_ > (s ? s : ""); }

  char operator[](unsigned int i) const { return i < buf_.size() ? buf_[i] : 0; }
  char charAt(unsigned int i) const { return (*this)[i]; }
  // Arduino's WString: copies at most size-1 chars and always NUL-terminates.
  void toCharArray(char *dst, size_t size) const {
    if (!dst || size == 0) return;
    size_t n = buf_.size();
    if (n > size - 1) n = size - 1;
    if (n) memcpy(dst, buf_.data(), n);
    dst[n] = '\0';
  }

  int indexOf(char c) const { size_t p = buf_.find(c); return p == std::string::npos ? -1 : (int)p; }
  int indexOf(const char *s) const { size_t p = buf_.find(s ? s : ""); return p == std::string::npos ? -1 : (int)p; }
  int lastIndexOf(char c) const { size_t p = buf_.rfind(c); return p == std::string::npos ? -1 : (int)p; }

  String substring(unsigned int left) const {
    if (left >= buf_.size()) return String();
    return String(buf_.substr(left).c_str());
  }
  String substring(unsigned int left, unsigned int right) const {
    if (left > right || left >= buf_.size()) return String();
    return String(buf_.substr(left, right - left).c_str());
  }

  int toInt() const { return atoi(buf_.c_str()); }
  long toLong() const { return atol(buf_.c_str()); }
  float toFloat() const { return (float)atof(buf_.c_str()); }
  double toDouble() const { return atof(buf_.c_str()); }

  int compareTo(const char *s) const { return strcmp(buf_.c_str(), s ? s : ""); }
  bool equals(const char *s) const { return buf_ == (s ? s : ""); }
  bool equalsIgnoreCase(const char *s) const {
    const char *a = buf_.c_str();
    const char *b = s ? s : "";
    while (*a && *b) {
      if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
      a++; b++;
    }
    return *a == *b;
  }
  bool startsWith(const char *s) const { return buf_.rfind(s ? s : "", 0) == 0; }
  bool endsWith(const char *s) const {
    std::string p = s ? s : "";
    return p.size() <= buf_.size() && buf_.compare(buf_.size() - p.size(), p.size(), p) == 0;
  }

  void remove(unsigned int index) { if (index < buf_.size()) buf_.erase(index); }
  void remove(unsigned int index, unsigned int count) { buf_.erase(index, count); }
  void replace(const char *a, const char *b) {
    size_t p = 0;
    while ((p = buf_.find(a, p)) != std::string::npos) { buf_.replace(p, strlen(a), b); p += strlen(b); }
  }
  void toLowerCase() { for (char &c : buf_) c = (char)tolower((unsigned char)c); }
  void toUpperCase() { for (char &c : buf_) c = (char)toupper((unsigned char)c); }
  void trim() {
    size_t a = 0, b = buf_.size();
    while (a < b && isspace((unsigned char)buf_[a])) a++;
    while (b > a && isspace((unsigned char)buf_[b - 1])) b--;
    buf_ = buf_.substr(a, b - a);
  }
  void concat(const char *s) { if (s) buf_ += s; }
  void concat(char c) { buf_ += c; }
  void concat(const String &s) { buf_ += s.buf_; }
  void clear() { buf_.clear(); }
  void reserve(unsigned int) {}

  friend String operator+(const String &a, const char *b) { String r(a); r += b; return r; }
  friend String operator+(const String &a, char b) { String r(a); r += b; return r; }
  friend String operator+(const String &a, const String &b) { String r(a); r += b; return r; }
  friend String operator+(const char *a, const String &b) { String r(a); r += b; return r; }
  friend String operator+(const String &a, int b) { String r(a); r += b; return r; }
  friend String operator+(const String &a, unsigned int b) { String r(a); r += b; return r; }
  friend String operator+(const String &a, long b) { String r(a); r += b; return r; }
  friend String operator+(const String &a, unsigned long b) { String r(a); r += b; return r; }
  friend String operator+(const String &a, long long b) { String r(a); r += b; return r; }
  friend String operator+(const String &a, unsigned long long b) { String r(a); r += b; return r; }

 private:
  std::string buf_;
};

// ---- Print: the base of every output stream (ESP32 core 3.x) ---------------------
// The firmware wraps the real serial port in a tee (LogSerial in main.cpp), so every
// byte must go through the virtual write(): print/println/printf are built on it.
class Print {
 public:
  virtual ~Print() {}
  virtual size_t write(uint8_t c) = 0;
  virtual size_t write(const uint8_t *buffer, size_t size) {
    size_t n = 0;
    while (size--) n += write(*buffer++);
    return n;
  }
  size_t write(const uint8_t *buffer) {
    return write(buffer, strlen(reinterpret_cast<const char *>(buffer)));
  }

  size_t print(const char *s);
  size_t print(char c);
  size_t print(int v);
  size_t print(unsigned int v);
  size_t print(long v);
  size_t print(unsigned long v);
  size_t print(long long v);
  size_t print(unsigned long long v);
  size_t print(const String &s);
  size_t print(float v, int digits = 2);
  size_t print(double v, int digits = 2);

  size_t println();
  size_t println(const char *s);
  size_t println(char c);
  size_t println(int v);
  size_t println(unsigned int v);
  size_t println(long v);
  size_t println(unsigned long v);
  size_t println(long long v);
  size_t println(unsigned long long v);
  size_t println(const String &s);
  size_t println(float v, int digits = 2);
  size_t println(double v, int digits = 2);

  size_t printf(const char *fmt, ...);
};

// ---- SD card / SDMMC constants ---------------------------------------------------
#ifndef SDMMC_FREQ_DEFAULT
#define SDMMC_FREQ_DEFAULT 400000
#endif
#ifndef SDMMC_FREQ_HIGHSPEED
#define SDMMC_FREQ_HIGHSPEED 40000000
#endif

// ---- File / SD_MMC / LittleFS ----------------------------------------------------
// The firmware sees a REAL filesystem on the desktop: the SD card and the LittleFS
// partition are two directories of the host, with the same paths the device uses
// (/sparky/gbc/...). The implementation (std::filesystem) lives in EmuStubs.cpp.
class FileImpl;

class File {
 public:
  File();
  File(std::shared_ptr<FileImpl> impl);
  File(const File &other);
  File &operator=(const File &other);
  ~File();

  operator bool() const { return impl_ != nullptr; }
  bool operator!() const { return impl_ == nullptr; }

  size_t size() const;
  size_t read(uint8_t *buf, size_t n);
  int read();
  size_t write(const uint8_t *buf, size_t n);
  size_t write(const uint8_t *buf);
  size_t write(uint8_t b);
  bool seek(size_t pos);
  size_t position() const;
  void rewind();
  void close();
  void flush();
  String name() const;
  File openNextFile();
  bool isDirectory() const;

 private:
  std::shared_ptr<FileImpl> impl_;
};

// The Arduino ESP32 headers put the file in the fs namespace and alias it globally.
namespace fs {
using File = ::File;
}

// The mode strings of the Arduino FS API.
#define FILE_READ "r"
#define FILE_WRITE "w"
#define FILE_APPEND "a"

struct SDFSClass {
  void setPins(int8_t clk = -1, int8_t cmd = -1, int8_t d0 = -1);
  bool begin(const char *mountpoint = "/sdcard", bool formatIfMountFailed = false,
             bool mountAtNextBoot = false, uint32_t frequency = SDMMC_FREQ_DEFAULT,
             uint8_t maxOpenFiles = 5);
  void end();
  uint64_t cardSize();
  uint64_t totalBytes();
  uint64_t usedBytes();
  File open(const char *path);
  File open(const char *path, const char *mode);
  File open(const String &path);
  File open(const String &path, const char *mode);
  bool exists(const char *path);
  bool exists(const String &path);
  bool mkdir(const char *path);
  bool mkdir(const String &path);
  bool remove(const char *path);
  bool remove(const String &path);
  bool rmdir(const char *path);
  bool rename(const char *from, const char *to);
  bool rename(const String &from, const String &to);
};

extern SDFSClass SD_MMC;

struct LittleFSClass {
  bool begin(bool formatOnFail = false, const char *basePath = "/littlefs",
             uint8_t maxOpenFiles = 10, const char *partitionLabel = "littlefs");
  void end();
  uint64_t totalBytes();
  uint64_t usedBytes();
  File open(const char *path);
  File open(const char *path, const char *mode);
  File open(const String &path);
  File open(const String &path, const char *mode);
  bool exists(const char *path);
  bool exists(const String &path);
  bool mkdir(const char *path);
  bool mkdir(const String &path);
  bool remove(const char *path);
  bool remove(const String &path);
  bool rmdir(const char *path);
  bool rename(const char *from, const char *to);
  bool rename(const String &from, const String &to);
};

extern LittleFSClass LittleFS;

// ---- WiFi ------------------------------------------------------------------------
struct IPAddress {
  String toString() const { return String(""); }
};
struct WiFiClass {
  IPAddress localIP() const { return IPAddress(); }
  const char *SSID() const { return ""; }
  int32_t RSSI() const { return 0; }
  bool isConnected() const { return false; }
  void mode(int) {}
  void begin(const char *, const char *) {}
  void disconnect() {}
};
extern WiFiClass WiFi;

// ---- ESP object ------------------------------------------------------------------
struct EspClass {
  uint32_t getFreeHeap() const { return 200000; }
  uint32_t getMinFreeHeap() const { return 150000; }
  uint32_t getMaxAllocHeap() const { return 200000; }
  uint32_t getFreePsram() const { return 4000000; }
  uint32_t getPsramSize() const { return 8000000; }
  uint8_t getCpuFreqMhz() const { return 240; }
  uint32_t getCpuFrequencyMhz() const { return 240; }
  void setCpuFrequencyMhz(int mhz) { (void)mhz; }
  void restart() { /* on the desktop a reboot does nothing */ }
  void deepSleep(uint64_t) {}
};
extern EspClass ESP;

// ---- heap_caps -------------------------------------------------------------------
#define MALLOC_CAP_8BIT 0x0001
#define MALLOC_CAP_16BIT 0x0002
#define MALLOC_CAP_32BIT 0x0004
#define MALLOC_CAP_INTERNAL 0x0008
#define MALLOC_CAP_SPIRAM 0x0010
#define MALLOC_CAP_DEFAULT 0x0020

void *heap_caps_malloc(size_t size, int caps);
void *heap_caps_calloc(size_t n, size_t size, int caps);
void *heap_caps_realloc(void *ptr, size_t size, int caps);
void heap_caps_free(void *ptr);
size_t heap_caps_get_free_size(int caps);
size_t heap_caps_get_largest_free_block(int caps);
size_t heap_caps_get_total_size(int caps);
void *ps_malloc(size_t size);
void *ps_calloc(size_t n, size_t size);
void *ps_realloc(void *ptr, size_t size);

uint32_t esp_random();

// ---- Preferences -----------------------------------------------------------------
struct Preferences {
  bool begin(const char *, bool = false) { return true; }
  void end() {}
  String getString(const char *key, const char *def = "") {
    (void)key; return String(def);
  }
  int getInt(const char *key, int def = 0) { (void)key; return def; }
  uint32_t getUInt(const char *key, uint32_t def = 0) { (void)key; return def; }
  bool getBool(const char *key, bool def = false) { (void)key; return def; }
  size_t putString(const char *, const String &) { return 0; }
  size_t putInt(const char *, int) { return 0; }
  size_t putUInt(const char *, uint32_t) { return 0; }
  size_t putBool(const char *, bool) { return 0; }
  bool isKey(const char *) { return false; }
  bool clear() { return true; }
  size_t getStringLength(const char *) { return 0; }
};

// ---- ArduinoJson (minimal: only what the compiled host code needs) ---------------
struct JsonVariant {
  JsonVariant &operator=(const char *) { return *this; }
  JsonVariant &operator=(const String &) { return *this; }
  JsonVariant &operator=(char *) { return *this; }
  JsonVariant &operator=(int) { return *this; }
  JsonVariant &operator=(unsigned int) { return *this; }
  JsonVariant &operator=(long) { return *this; }
  JsonVariant &operator=(unsigned long) { return *this; }
  JsonVariant &operator=(long long) { return *this; }
  JsonVariant &operator=(unsigned long long) { return *this; }
  JsonVariant &operator=(bool) { return *this; }
  JsonVariant &operator=(float) { return *this; }
  JsonVariant &operator=(double) { return *this; }
  // The cast to a nested container: the host only compiles this, never reads it.
  template <typename T>
  T to() { return T(); }
  template <typename T>
  T as() { return T(); }
};

struct JsonArray;

struct JsonObject {
  JsonVariant operator[](const char *) const { return JsonVariant(); }
  JsonVariant operator[](const String &) const { return JsonVariant(); }
  bool containsKey(const char *) const { return false; }
  void clear() {}
};

// The nested array of the app JSON (the Game Boy library): the host only needs
// it to compile, the values are never read here.
struct JsonArray {
  template <typename T>
  T add() { return T(); }
  size_t size() const { return 0; }
};

struct JsonDocument {
  template <typename T>
  T as() { return T(); }
  template <typename T>
  T to() { return T(); }
  JsonObject asObject() { return JsonObject(); }
  void clear() {}
  size_t memoryUsage() const { return 0; }
};

// ---- FreeRTOS-lite (only what the host code touches) -----------------------------
typedef int BaseType_t;
typedef unsigned int UBaseType_t;
typedef uint32_t TickType_t;
typedef void *TaskHandle_t;
typedef void *QueueHandle_t;
typedef void *SemaphoreHandle_t;
typedef void *StreamBufferHandle_t;

#ifndef pdMS_TO_TICKS
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
#endif
#ifndef pdTRUE
#define pdTRUE 1
#endif
#ifndef pdFALSE
#define pdFALSE 0
#endif
#ifndef portMAX_DELAY
#define portMAX_DELAY 0xFFFFFFFFu
#endif
#ifndef configMAX_TASK_NAME_LEN
#define configMAX_TASK_NAME_LEN 16
#endif
#ifndef configMAX_PRIORITIES
#define configMAX_PRIORITIES 25
#endif

typedef enum { eRunning = 0, eReady, eBlocked, eSuspended, eDeleted, eInvalid } eTaskState;

typedef struct {
  const char *pcTaskName;
  UBaseType_t xTaskNumber;
  eTaskState eCurrentState;
  UBaseType_t uxCurrentPriority;
  UBaseType_t uxBasePriority;
  uint32_t ulRunTimeCounter;
  uint16_t usStackHighWaterMark;
} TaskStatus_t;

typedef struct { uint8_t dummy; } StaticStreamBuffer_t;
typedef struct { uint8_t dummy; } StaticQueue_t;
typedef struct { uint8_t dummy; } StaticSemaphore_t;

UBaseType_t uxTaskGetNumberOfTasks();
UBaseType_t uxTaskGetSystemState(TaskStatus_t *out, UBaseType_t n, uint32_t *total);
UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t task);
void vTaskDelay(TickType_t ticks);
void vTaskDelayUntil(TickType_t *prev, TickType_t inc);
TaskHandle_t xTaskCreate(void (*)(void *), const char *, uint32_t, void *, UBaseType_t,
                         TaskHandle_t *);
BaseType_t xTaskCreatePinnedToCore(void (*)(void *), const char *, uint32_t, void *, UBaseType_t,
                                   TaskHandle_t *, BaseType_t);
BaseType_t xSemaphoreTake(SemaphoreHandle_t, TickType_t);
BaseType_t xSemaphoreGive(SemaphoreHandle_t);
SemaphoreHandle_t xSemaphoreCreateMutex();
SemaphoreHandle_t xSemaphoreCreateBinary();
SemaphoreHandle_t xSemaphoreCreateCounting(UBaseType_t, UBaseType_t);
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *);
QueueHandle_t xQueueCreate(UBaseType_t, UBaseType_t);
BaseType_t xQueueSend(QueueHandle_t, const void *, TickType_t);
BaseType_t xQueueReceive(QueueHandle_t, void *, TickType_t);
StreamBufferHandle_t xStreamBufferCreate(size_t, size_t);
StreamBufferHandle_t xStreamBufferCreateStatic(size_t, size_t, uint8_t *, StaticStreamBuffer_t *);
size_t xStreamBufferSend(StreamBufferHandle_t, const void *, size_t, TickType_t);
size_t xStreamBufferReceive(StreamBufferHandle_t, void *, size_t, TickType_t);
TaskHandle_t xTaskGetCurrentTaskHandle();
void vTaskDelete(TaskHandle_t);

// ---- POSIX bits the firmware uses for the clock ----------------------------------
#include <time.h>
#include <sys/time.h>
inline int settimeofday(const struct timeval *tv, void *tz) { (void)tv; (void)tz; return 0; }
inline struct tm *emu_localtime_r(const time_t *t, struct tm *out) {
  struct tm *r = localtime(t);
  if (r && out) *out = *r;
  return out;
}
#ifndef localtime_r
#define localtime_r emu_localtime_r
#endif
int setenv(const char *name, const char *value, int overwrite);
void configTime(long gmtOffset_sec, int daylightOffset_sec, const char *ntpServer1, ...);
inline void setCpuFrequencyMhz(int mhz) { (void)mhz; }
inline uint32_t getCpuFrequencyMhz() { return 240; }

// ---- PNGdec (the emulator draws the JPG path with its own stubs) ------------------
// (PNGdec.h is an empty shim: the emulator AmoledLcd returns false from decodeThumb.)

// ---- TwoWire: the shared I2C bus, backed by EmuHw --------------------------------
class TwoWire {
 public:
  void begin();
  void begin(int);
  void setClock(long) {}
  void setTimeOut(uint16_t) {}
  void beginTransmission(uint8_t addr);
  void beginTransmission(int addr) { beginTransmission((uint8_t)addr); }
  uint8_t write(uint8_t data);
  uint8_t write(const uint8_t *data, size_t n);
  uint8_t write(int data) { return write((uint8_t)data); }
  uint8_t endTransmission(bool sendStop);
  uint8_t endTransmission() { return endTransmission(true); }
  uint8_t requestFrom(uint8_t addr, uint8_t n);
  uint8_t requestFrom(int addr, int n) { return requestFrom((uint8_t)addr, (uint8_t)n); }
  uint8_t requestFrom(uint8_t addr, uint8_t n, uint8_t stop) {
    (void)stop; return requestFrom(addr, n);
  }
  int available();
  int read();
  int peek();

 private:
  void fillResponse(uint8_t addr, uint8_t reg, uint8_t n);

  uint8_t txAddr_ = 0;
  uint8_t txReg_ = 0;
  bool txHasReg_ = false;
  uint8_t rxBuf_[16] = {0};
  uint8_t rxLen_ = 0;
  uint8_t rxIdx_ = 0;
  bool begun_ = false;
};

extern TwoWire Wire;

#endif  // EMU_EMUMOCKS_H

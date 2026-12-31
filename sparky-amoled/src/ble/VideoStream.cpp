#include "VideoStream.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <JPEGDEC.h>

#include "../hw/AmoledLcd.h"
#include "../brain/Metrics.h"
#include "../audio/Player.h"

// The shell owns the display and the speaker: the stream pushes to them.
extern AmoledLcd lcd;
extern Player player;

namespace VideoStream {
namespace {

State gState = State::OFF;
char gUrl[80] = {0};
char gReason[48] = {0};
uint32_t gFrames = 0, gBytes = 0, gFps = 0, gFpsCount = 0, gFpsMark = 0;
int gW = 0, gH = 0;

// ---- the buffers ---------------------------------------------------------------------
// The frame is the whole glass (368*448*2 = 322 KB) and the JPEG is one frame
// compressed (~20 KB; 64 KB to be safe with a high quality). All in PSRAM: the
// internal RAM is what the TLS and the task stacks need.
uint16_t *gFrame = nullptr;
uint8_t *gJpeg = nullptr;
const size_t JPEG_CAP = 64 * 1024;

// The decoder object is 18 KB: a static one would take that much of the internal RAM
// that the TLS needs (one contiguous block).
JPEGDEC *gDec = nullptr;

// ---- the sockets ---------------------------------------------------------------------
WiFiServer *gSrv = nullptr;  // the push mode: the source posts to :8080/mjpe
WiFiClient gIn;              // the connection (push or pull)
bool gInValid = false;
bool gPull = false;
char gHost[48] = {0};
int gPort = 80;
char gPath[96] = {0,};
uint32_t gConnectTryMs = 0;

// ---- the incremental parser ----------------------------------------------------------
// The frame arrives in TCP segments (1460 B): the parser keeps what it read and
// resumes on the next call, so the loop never waits for a whole frame.
enum class Parse : uint8_t { LINE = 0, BODY };
Parse gParse = Parse::LINE;
char gLine[256];
int gLineN = 0;
int gContentLen = -1;
size_t gBodyGot = 0;

// How long the pump may spend in one call (the frame budget is 33 ms; the stream
// gets at most half of it, so the glass, the audio and the web keep their share).
const uint32_t BUDGET_MS = 12;

int jpegDraw(JPEGDRAW *d) {
  if (!gFrame) return 1;
  const int x = d->x, y = d->y;
  const int w = d->iWidth, h = d->iHeight;
  for (int yy = 0; yy < h; yy++) {
    int py = y + yy;
    if (py < 0 || py >= SCREEN_H) continue;
    uint16_t *dst = gFrame + (size_t)py * SCREEN_W;
    const uint16_t *src = d->pPixels + (size_t)yy * w;
    for (int xx = 0; xx < w; xx++) {
      int px = x + xx;
      if (px >= 0 && px < SCREEN_W) dst[px] = src[xx];
    }
  }
  return 1;  // 0 would abort the decode
}

void dropSource() {
  if (gInValid) {
    gIn.stop();
    gInValid = false;
  }
  gParse = Parse::LINE;
  gLineN = 0;
  gContentLen = -1;
  gBodyGot = 0;
  if (gState == State::LIVE) gState = State::IDLE;
}

// Reads one multipart part header, one line at a time, without blocking: when the
// line is complete it is parsed, otherwise the call returns "nothing yet".
bool pumpLine() {
  while (gIn.available() > 0) {
    int c = gIn.read();
    if (c < 0) return false;
    if (c == '\n') {
      gLine[gLineN] = 0;
      if (gLineN == 0) {  // the blank line: the body starts
        gParse = Parse::BODY;
        gBodyGot = 0;
        return true;
      }
      if (!strncasecmp(gLine, "Content-Length:", 15)) gContentLen = atoi(gLine + 15);
      gLineN = 0;
      continue;
    }
    if (c == '\r') continue;
    if (gLineN < (int)sizeof(gLine) - 1) gLine[gLineN++] = (char)c;
  }
  return false;
}

// Decodes gJpeg into gFrame and pushes it. false when the JPEG is broken.
bool showFrame(int n) {
  if (!gDec) return false;
  if (!gDec->openRAM(gJpeg, n, jpegDraw)) return false;
  int w = gDec->getWidth(), h = gDec->getHeight();
  int sc = 0;  // 0 = none, 2/4/8 = half/quarter/eighth (JPEGDEC uses divisors)
  if (w > SCREEN_W || h > SCREEN_H) {
    if (w / 2 <= SCREEN_W && h / 2 <= SCREEN_H) sc = JPEG_SCALE_HALF;
    else if (w / 4 <= SCREEN_W && h / 4 <= SCREEN_H) sc = JPEG_SCALE_QUARTER;
    else sc = JPEG_SCALE_EIGHTH;
  }
  int div = sc ? sc : 1;
  int dw = w / div, dh = h / div;
  int ox = (SCREEN_W - dw) / 2, oy = (SCREEN_H - dh) / 2;
  memset(gFrame, 0, (size_t)SCREEN_W * SCREEN_H * 2);
  bool ok = gDec->decode(ox, oy, sc);
  gDec->close();
  if (!ok) return false;
  gW = dw;
  gH = dh;
  gFrames++;
  gFpsCount++;
  lcd.pushStream(gFrame, SCREEN_W, SCREEN_H);
  return true;
}

// Accepts a client that posts to :8080/mjpe (push mode). The request header is
// drained byte by byte: it is small and the source sends it in one go.
void acceptPush() {
  if (!gSrv) return;
  WiFiClient c = gSrv->available();
  if (!c) return;
  gIn = c;
  gInValid = true;
  gPull = false;
  gState = State::LIVE;
  gParse = Parse::LINE;
  gLineN = 0;
  gContentLen = -1;
  gBodyGot = 0;
  Serial.printf("stream: push from %s\n", c.remoteIP().toString().c_str());
}

void parsePullUrl() {
  const char *p = gUrl;
  if (!strncmp(p, "http://", 7)) p += 7;
  const char *slash = strchr(p, '/');
  const char *colon = strchr(p, ':');
  size_t hostLen = slash ? (size_t)(slash - p) : strlen(p);
  gPort = 80;
  if (colon && (!slash || colon < slash)) {
    hostLen = (size_t)(colon - p);
    gPort = atoi(colon + 1);
  }
  if (hostLen >= sizeof(gHost)) hostLen = sizeof(gHost) - 1;
  memcpy(gHost, p, hostLen);
  gHost[hostLen] = 0;
  snprintf(gPath, sizeof(gPath), "%s", slash ? slash : "/");
}

}  // namespace

// ---- lifecycle -----------------------------------------------------------------------
// Allocates the buffers only: the socket is created later (openServer), when the
// network is up. A WiFiServer::begin() before the TCP/IP stack is initialized calls
// lwip_socket() with no lwIP mutex and the device reboots (assert in sys_arch.c).
void begin() {
  if (gState != State::OFF) return;
  gFrame = (uint16_t *)ps_malloc((size_t)SCREEN_W * SCREEN_H * 2);
  gJpeg = (uint8_t *)ps_malloc(JPEG_CAP);
  gDec = (JPEGDEC *)ps_malloc(sizeof(JPEGDEC));
  if (!gFrame || !gJpeg || !gDec) {
    Serial.printf("stream: no PSRAM (frame %p jpeg %p dec %p)\n", (void *)gFrame, (void *)gJpeg,
                  (void *)gDec);
    gState = State::ERROR;
    return;
  }
  gState = State::IDLE;
  gFpsMark = millis();
  Serial.printf("stream: ready (internal %u, PSRAM %u, port when the link is up)\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

// Creates the listening socket, once, when the TCP/IP stack is up. Returns false when
// it is not (the caller retries on the next frame).
bool openServer() {
  if (gSrv) return true;
  if (WiFi.status() != WL_CONNECTED) return false;
  gSrv = new WiFiServer(8080);
  if (!gSrv) return false;
  gSrv->begin();
  gSrv->setNoDelay(true);
  Serial.printf("stream: listening on :8080 (local %s)\n", WiFi.localIP().toString().c_str());
  return true;
}

void end() {
  if (gInValid) {
    gIn.stop();
    gInValid = false;
  }
  if (gSrv) {
    gSrv->stop();
    delete gSrv;
    gSrv = nullptr;
  }
  if (gFrame) {
    free(gFrame);
    gFrame = nullptr;
  }
  if (gJpeg) {
    free(gJpeg);
    gJpeg = nullptr;
  }
  if (gDec) {
    free(gDec);
    gDec = nullptr;
  }
  gState = State::OFF;
  gFrames = gBytes = gFps = gW = gH = 0;
  Serial.println("stream: stopped");
}

bool started() { return gState != State::OFF; }

bool open(const char *url) {
  if (!gFrame) begin();
  if (!gFrame) return false;
  if (!url || !url[0]) return false;
  strncpy(gUrl, url, sizeof(gUrl) - 1);
  gUrl[sizeof(gUrl) - 1] = 0;
  parsePullUrl();
  // The connect is done by the pump (non-blocking): a source that is off would
// otherwise freeze the loop for 5 s.
  if (gInValid) {
    gIn.stop();
    gInValid = false;
  }
  gConnectTryMs = 0;
  gState = State::CONNECTING;
  Serial.printf("stream: pull %s:%d%s\n", gHost, gPort, gPath);
  return true;
}

void close() {
  if (gInValid) {
    gIn.stop();
    gInValid = false;
  }
  gUrl[0] = 0;
  gReason[0] = 0;
  gPull = false;
  gConnectTryMs = 0;
  gState = gSrv ? State::IDLE : State::OFF;
  gW = gH = 0;
}

const char *url() { return gUrl; }

// ---- the pump ------------------------------------------------------------------------
bool pump(uint32_t nowMs) {
  if (gState == State::OFF) return false;

  // Push mode: a source may connect at any time. The socket is created here, the
  // first time the link is up (a WiFiServer before lwIP is running is a reboot).
  if (!gInValid && !gPull && openServer()) acceptPush();

  if (!gInValid) {
    // Pull mode: connect once, with a deadline, and give up with a reason.
    if (gState == State::CONNECTING) {
      if (!gConnectTryMs) {
        if (WiFi.status() != WL_CONNECTED) { /* no link: wait */ }
        gConnectTryMs = nowMs;
        if (!gIn.connect(gHost, gPort, 3000)) {
          snprintf(gReason, sizeof(gReason), "connect %.38s", gHost);
          gState = State::IDLE;
          Serial.printf("stream: connect failed (%s)\n", gReason);
          return false;
        }
        gInValid = true;
        gPull = true;
        gIn.printf("GET %s HTTP/1.1\r\nHost: %s\r\nAccept: multipart/x-mixed-replace\r\n\r\n", gPath,
                   gHost);
        gParse = Parse::LINE;
        gLineN = 0;
        gContentLen = -1;
        gBodyGot = 0;
        Serial.println("stream: pull connected");
      }
    }
    return false;
  }

  // Read at most BUDGET_MS worth of bytes, resuming the parser where it stopped.
  uint32_t t0 = millis();
  while ((uint32_t)(millis() - t0) < BUDGET_MS) {
    if (gParse == Parse::LINE) {
      if (gIn.available() <= 0) {
        if (!gIn.connected()) {
          dropSource();
          return false;
        }
        return false;  // nothing yet: the next frame will read more
      }
      if (!pumpLine()) continue;
      if (gParse != Parse::BODY) continue;
      if (gContentLen <= 0 || gContentLen > (int)JPEG_CAP) {
        // No length (or a frame too big): drop the parser and resync on the next part.
        gParse = Parse::LINE;
        gLineN = 0;
        continue;
      }
      continue;
    }

    // BODY: read what is there, up to the rest of the frame.
    int avail = gIn.available();
    if (avail <= 0) {
      if (!gIn.connected()) {
        dropSource();
        return false;
      }
      return false;  // the rest of the frame is still in flight
    }
    size_t need = (size_t)gContentLen - gBodyGot;
    size_t want = (size_t)avail < need ? (size_t)avail : need;
    int got = gIn.readBytes(gJpeg + gBodyGot, want);
    if (got <= 0) {
      dropSource();
      return false;
    }
    gBodyGot += (size_t)got;
    gBytes += (uint32_t)got;
    if (gBodyGot < (size_t)gContentLen) {
      if ((uint32_t)(millis() - t0) >= BUDGET_MS) return false;  // resume next frame
      continue;
    }
    // The frame is complete: decode and show it, then reset for the next part.
    int n = gContentLen;
    gParse = Parse::LINE;
    gLineN = 0;
    gContentLen = -1;
    gBodyGot = 0;
    if (showFrame(n)) {
      if ((uint32_t)(nowMs - gFpsMark) >= 1000) {
        gFps = gFpsCount;
        gFpsCount = 0;
        gFpsMark = nowMs;
      }
      return true;  // the frame is on the glass: the shell draws nothing
    }
    return false;
  }
  return false;
}

// ---- the state ---------------------------------------------------------------------------
State state() { return gState; }

const char *stateName() {
  switch (gState) {
    case State::OFF: return "off";
    case State::IDLE: return "idle";
    case State::CONNECTING: return "connecting";
    case State::LIVE: return "live";
    case State::ERROR: return "error";
  }
  return "?";
}

const char *reason() { return gReason; }
uint32_t frames() { return gFrames; }
uint32_t bytes() { return gBytes; }
uint32_t fps() { return gFps; }
int width() { return gW; }
int height() { return gH; }

// ---- the audio half --------------------------------------------------------------------
// 16 kHz mono PCM, straight into the Player ring: no decoder, no resampling.
// ffmpeg: -f s16le -ar 16000 -ac 1 http://<device>:8081/pcm
WiFiServer *gAudSrv = nullptr;
WiFiClient gAudIn;
bool gAudValid = false;
char gAudUrl[80] = {0};
uint32_t gAudBytes = 0;
uint8_t *gAudBuf = nullptr;  // PSRAM: the read chunk (4 KB)

bool audioOpen(const char *url) {
  if (!gAudBuf) gAudBuf = (uint8_t *)ps_malloc(4096);
  if (!gAudBuf) return false;
  if (!gAudSrv) {
    gAudSrv = new WiFiServer(8081);  // the audio, on a port of its own
    gAudSrv->begin();
    gAudSrv->setNoDelay(true);
  }
  if (url && url[0]) {
    strncpy(gAudUrl, url, sizeof(gAudUrl) - 1);
    gAudUrl[sizeof(gAudUrl) - 1] = 0;
    const char *p = gAudUrl;
    if (!strncmp(p, "http://", 7)) p += 7;
    char host[48] = {0};
    int port = 80;
    const char *slash = strchr(p, '/');
    const char *colon = strchr(p, ':');
    size_t hostLen = slash ? (size_t)(slash - p) : strlen(p);
    if (colon && (!slash || colon < slash)) {
      hostLen = (size_t)(colon - p);
      port = atoi(colon + 1);
    }
    if (hostLen >= sizeof(host)) hostLen = sizeof(host) - 1;
    memcpy(host, p, hostLen);
    host[hostLen] = 0;
    if (gAudValid) gAudIn.stop();
    // The connect blocks up to 5 s: it is a user action (the page), not the frame.
    if (!gAudIn.connect(host, port, 5000)) {
      Serial.printf("stream: audio connect failed (%s)\n", host);
      return false;
    }
    gAudValid = true;
    gAudIn.printf("GET %s HTTP/1.1\r\nHost: %s\r\n\r\n", slash ? slash : "/", host);
    // Drain the response header.
    String line;
while (gAudIn.connected() && !line.endsWith("\r\n\r\n") && line.length() < 1024) {
      line += (char)gAudIn.read();
      delay(1);
    }
    Serial.println("stream: audio pull");
    return true;
  }
  Serial.println("stream: audio waiting on :8081/pcm");
  return true;
}

void audioClose() {
  if (gAudValid) {
    gAudIn.stop();
    gAudValid = false;
  }
  if (gAudBuf) {
    free(gAudBuf);
    gAudBuf = nullptr;
  }
  if (gAudSrv) {
    gAudSrv->stop();
    delete gAudSrv;
    gAudSrv = nullptr;
  }
  gAudUrl[0] = 0;
  Serial.println("stream: audio off");
}

bool audioActive() { return gAudValid; }
uint32_t audioBytes() { return gAudBytes; }

void audioPump() {
  if (!gAudValid) {
    if (!gAudSrv) return;
    WiFiClient c = gAudSrv->available();
    if (!c) return;
    gAudIn = c;
    gAudValid = true;
    // The request header (POST /pcm): drain it, the body is PCM.
    String line;
    while (gAudIn.connected() && !line.endsWith("\r\n\r\n") && line.length() < 1024) {
      line += (char)gAudIn.read();
      delay(1);
    }
    Serial.printf("stream: audio from %s\n", c.remoteIP().toString().c_str());
    return;
  }
  int avail = gAudIn.available();
  if (avail <= 0) {
    if (!gAudIn.connected()) {
      gAudIn.stop();
      gAudValid = false;
    }
    return;
  }
  int n = avail > 4096 ? 4096 : avail;
  int got = gAudIn.readBytes(gAudBuf, (size_t)n);
  if (got <= 0) return;
  gAudBytes += (uint32_t)got;
  // An even number of samples: a split frame is repaired by the next read.
  player.push16k((const int16_t *)gAudBuf, (size_t)(got / 2));
}
}  // namespace VideoStream
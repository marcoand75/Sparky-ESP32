#include "CameraStream.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <mbedtls/md5.h>
#include <stdio.h>
#include <string.h>

#include "../ui/NetActivity.h"
#include "../hw/AmoledLcd.h"

namespace {

const int W = 368, H = 448;
const uint32_t CONNECT_TIMEOUT_MS = 8000;
const uint32_t READ_TIMEOUT_MS = 15000;
const int MAX_JPEG = 512 * 1024;
const uint32_t SNAPSHOT_MS = 350;  // a still JPEG is re-fetched ~3 times a second

volatile bool gRun = false;
volatile bool gActive = false;
volatile uint32_t gFrames = 0;
volatile uint32_t gGen = 0;  // which start() owns the task (a stop must not kill the next)
char gStatus[24] = "idle";
uint16_t *gFrame = nullptr;
uint8_t *gJpeg = nullptr;
TaskHandle_t gTask = nullptr;
// The clients are big objects (WiFiClientSecure carries its own buffers): they live in
// .bss, not on the 9 KB stack of the task (a stack canary ended the robot).
WiFiClient gPlain;
WiFiClientSecure gSecure;
char gUrl[128];
char gUser[32];
char gPass[40];

void setStatus(const char *s) { snprintf(gStatus, sizeof(gStatus), "%s", s); }

// ---- base64 for the Authorization header (RFC 7617) ---------------------------------
int b64enc(const uint8_t *in, int n, char *out) {
  static const char *T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int o = 0;
  for (int i = 0; i < n; i += 3) {
    int v = in[i] << 16;
    if (i + 1 < n) v |= in[i + 1] << 8;
    if (i + 2 < n) v |= in[i + 2];
    out[o++] = T[(v >> 18) & 63];
    out[o++] = T[(v >> 12) & 63];
    out[o++] = (i + 1 < n) ? T[(v >> 6) & 63] : '=';
    out[o++] = (i + 2 < n) ? T[v & 63] : '=';
  }
  out[o] = 0;
  return o;
}

// ---- MD5 hex digest (for Digest auth) ----------------------------------------------
static String md5hex(const String &in) {
  uint8_t digest[16];
  mbedtls_md5_context ctx;
  mbedtls_md5_init(&ctx);
  mbedtls_md5_starts(&ctx);
  mbedtls_md5_update(&ctx, (const unsigned char *)in.c_str(), in.length());
  mbedtls_md5_finish(&ctx, digest);
  mbedtls_md5_free(&ctx);
  char hex[33];
  for (int i = 0; i < 16; i++) sprintf(hex + i * 2, "%02x", digest[i]);
  hex[32] = 0;
  return String(hex);
}

// ---- Digest auth helpers (RFC 7616) ------------------------------------------------
// Extract a parameter from a WWW-Authenticate header (realm, nonce, qop, ...).
static String authParam(const String &header, const char *name) {
  String pattern = String(name) + "=\"";
  int start = header.indexOf(pattern);
  if (start >= 0) {
    start += pattern.length();
    int end = header.indexOf('"', start);
    if (end >= 0) return header.substring(start, end);
  }
  pattern = String(name) + "=";
  start = header.indexOf(pattern);
  if (start >= 0) {
    start += pattern.length();
    int end = header.indexOf(',', start);
    if (end < 0) end = header.length();
    String val = header.substring(start, end);
    val.trim();
    return val;
  }
  return "";
}

// Build the Authorization: Digest header value.
static String digestAuthHeader(const String &username, const String &password,
                                const String &realm, const String &nonce,
                                const String &uri, const String &qop,
                                const String &nc, const String &cnonce) {
  String ha1 = md5hex(username + ":" + realm + ":" + password);
  String ha2 = md5hex("GET:" + uri);
  String response;
  if (qop.length() > 0)
    response = md5hex(ha1 + ":" + nonce + ":" + nc + ":" + cnonce + ":" + qop + ":" + ha2);
  else
    response = md5hex(ha1 + ":" + nonce + ":" + ha2);
  String result = "Authorization: Digest username=\"" + username + "\", realm=\"" + realm +
                  "\", nonce=\"" + nonce + "\", uri=\"" + uri + "\"";
  if (qop.length() > 0)
    result += ", qop=" + qop + ", nc=" + nc + ", cnonce=\"" + cnonce + "\"";
  result += ", response=\"" + response + "\"\r\n";
  return result;
}

// The value of a response header, case-insensitive.
String headerValue(const String &head, const char *name) {
  String low = head;
  low.toLowerCase();
  String key = String(name);
  key.toLowerCase();
  key += ":";
  int i = low.indexOf(key);
  if (i < 0) return "";
  int s = i + key.length();
  int e = low.indexOf("\r\n", s);
  String v = head.substring(s, e < 0 ? head.length() : e);
  v.trim();
  return v;
}

// A GET; returns the HTTP code (0 = no connection). The headers end up in `head`.
// Auth: tries Basic first, falls back to Digest (RFC 7616) if the server
// answers 401 with a Digest challenge. Both go through the same connection.
int httpGet(const String &host, int port, bool https, const String &path, const char *user, const char *pass,
            Client **clientOut, String &head) {
  Client *c = nullptr;
  if (https) {
    gSecure.setInsecure();  // a camera on the LAN: no certificate store to keep
    c = &gSecure;
  } else {
    c = &gPlain;
  }
  c->setTimeout(READ_TIMEOUT_MS);
  NetActivity::wifi();
  if (!c->connect(host.c_str(), port)) return 0;

  // ---- first attempt: Basic auth (or no auth) --------------------------------
  String basicAuth;
  if (user && user[0]) {
    char raw[96];
    snprintf(raw, sizeof(raw), "%s:%s", user, pass ? pass : "");
    char enc[160];
    b64enc((const uint8_t *)raw, (int)strlen(raw), enc);
    basicAuth = "Authorization: Basic " + String(enc) + "\r\n";
  }
  c->printf("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: sparky\r\nAccept: */*\r\n%sConnection: close\r\n\r\n",
            path.c_str(), host.c_str(), basicAuth.c_str());
  head = "";
  uint32_t t0 = millis();
  while (millis() - t0 < CONNECT_TIMEOUT_MS) {
    while (c->available()) {
      head += (char)c->read();
      if (head.endsWith("\r\n\r\n")) break;
    }
    if (head.endsWith("\r\n\r\n") || head.length() > 4096) break;
    if (!c->connected()) break;
    delay(5);
  }
  int sp = head.indexOf(' ');
  int code = sp >= 0 ? head.substring(sp + 1).toInt() : 0;

  // ---- if 401 and we have credentials, try Digest auth -----------------------
  if (code == 401 && user && user[0]) {
    String wwwAuth = headerValue(head, "WWW-Authenticate");
    if (wwwAuth.indexOf("Digest") >= 0) {
      String realm = authParam(wwwAuth, "realm");
      String nonce = authParam(wwwAuth, "nonce");
      String qop   = authParam(wwwAuth, "qop");
      // qop may be "auth" or "auth,auth-int": use the first one.
      int comma = qop.indexOf(',');
      if (comma >= 0) qop = qop.substring(0, comma);
      if (qop.length() == 0) qop = "auth";  // default per RFC 7616

      if (realm.length() > 0 && nonce.length() > 0) {
        // Generate a random cnonce (hex, 16 chars).
        char cnonce[17];
        for (int i = 0; i < 8; i++) sprintf(cnonce + i * 2, "%02x", (uint8_t)random(0, 256));
        cnonce[16] = 0;

        String digestAuth = digestAuthHeader(user, pass, realm, nonce, path, qop, "00000001", cnonce);

        // Close and reconnect for the Digest retry (the server closed the
        // first connection after the 401 response).
        c->stop();
        if (!c->connect(host.c_str(), port)) return 0;

        c->printf("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: sparky\r\nAccept: */*\r\n%sConnection: close\r\n\r\n",
                  path.c_str(), host.c_str(), digestAuth.c_str());
        head = "";
        t0 = millis();
        while (millis() - t0 < CONNECT_TIMEOUT_MS) {
          while (c->available()) {
            head += (char)c->read();
            if (head.endsWith("\r\n\r\n")) break;
          }
          if (head.endsWith("\r\n\r\n") || head.length() > 4096) break;
          if (!c->connected()) break;
          delay(5);
        }
        sp = head.indexOf(' ');
        code = sp >= 0 ? head.substring(sp + 1).toInt() : 0;
      }
    }
  }

  *clientOut = c;
  return code;
}

bool decode(const uint8_t *jpg, int len) {
  if (len < 128 || jpg[0] != 0xFF || jpg[1] != 0xD8) return false;
  int dw = 0, dh = 0;
  bool ok = AmoledLcd::decodeThumb(jpg, (size_t)len, gFrame, W, H, &dw, &dh);
  if (ok) gFrames++;
  return ok;
}

// One JPEG out of a multipart stream: from SOI to EOI.
int readMultipartJpeg(Client *c, uint8_t *dst, int cap) {
  int len = 0;
  bool started = false;
  uint8_t prev = 0;
  uint32_t t0 = millis();
  while (millis() - t0 < READ_TIMEOUT_MS) {
    if (!c->available()) {
      if (!c->connected()) return 0;
      delay(2);
      continue;
    }
    int b = c->read();
    if (b < 0) break;
    if (!started) {
      if (prev == 0xFF && b == 0xD8) {
        dst[0] = 0xFF;
        dst[1] = 0xD8;
        len = 2;
        started = true;
        t0 = millis();
      }
      prev = (uint8_t)b;
      continue;
    }
    if (len < cap) dst[len++] = (uint8_t)b;
    if (prev == 0xFF && b == 0xD9) return len;
    prev = (uint8_t)b;
  }
  return 0;
}

void streamTask(void *arg) {
  const uint32_t gen = (uint32_t)(uintptr_t)arg;
  while (gRun && gGen == gen) {
    String url = gUrl;
    bool https = url.startsWith("https://");
    String rest = url.substring(https ? 8 : (url.startsWith("http://") ? 7 : 0));
    int slash = rest.indexOf('/');
    String hostPort = slash >= 0 ? rest.substring(0, slash) : rest;
    String path = slash >= 0 ? rest.substring(slash) : String("/");
    int port = https ? 443 : 80;
    int colon = hostPort.indexOf(':');
    if (colon > 0) {
      port = hostPort.substring(colon + 1).toInt();
      hostPort = hostPort.substring(0, colon);
    }
    if (!hostPort.length()) {
      setStatus("url errata");
      delay(1000);
      continue;
    }

    setStatus("collego");
    Client *c = nullptr;
    String head;
    int code = httpGet(hostPort, port, https, path, gUser, gPass, &c, head);
    if (code == 0) {
      setStatus("offline");
      delay(1500);
      continue;
    }
    char st[24];
    snprintf(st, sizeof(st), "http %d", code);
    setStatus(st);
    if (code < 200 || code >= 300) {
      c->stop();
      delay(2000);
      continue;
    }

    String ct = headerValue(head, "Content-Type");
    bool multipart = ct.indexOf("multipart") >= 0;
    int clen = headerValue(head, "Content-Length").toInt();

    if (multipart) {
      setStatus("stream");
      while (gRun && c->connected()) {
        int n = readMultipartJpeg(c, gJpeg, MAX_JPEG);
        if (n > 0) decode(gJpeg, n);
        else if (!c->connected()) break;
      }
    } else {
      setStatus("foto");
      int len = 0;
      uint32_t t0 = millis();
      while (gRun && len < MAX_JPEG && millis() - t0 < READ_TIMEOUT_MS) {
        int want = MAX_JPEG - len;
        if (clen > 0 && clen - len < want) want = clen - len;
        if (want > 1024) want = 1024;
        if (want <= 0) break;
        if (!c->available()) {
          if (!c->connected()) break;
          delay(2);
          continue;
        }
        int n = c->read(gJpeg + len, want);
        if (n > 0) len += n;
        if (clen > 0 && len >= clen) break;
      }
      if (len > 0) decode(gJpeg, len);
      c->stop();
      uint32_t until = millis() + SNAPSHOT_MS;
      while (gRun && millis() < until) delay(20);
      continue;
    }
    c->stop();
    delay(500);
  }
  // Only the owner of the current generation may publish the exit: a stream restarted
  // right after a stop used to be marked inactive by the old task and the page fell back
  // to the list a second later.
  if (gGen == gen) {
    gActive = false;
    setStatus("stop");
    gTask = nullptr;
  }
  vTaskDelete(nullptr);
}

}  // namespace

namespace CameraStream {

bool start(const char *url, const char *user, const char *pass) {
  if (!url || !url[0]) return false;
  if (gActive) {
    stop();
    // The old task may be inside a blocking read: give it a moment, then take over.
    for (int i = 0; i < 30 && gTask; i++) delay(50);
  }
  if (!gFrame) gFrame = (uint16_t *)ps_malloc((size_t)W * H * 2);
  if (!gJpeg) gJpeg = (uint8_t *)ps_malloc(MAX_JPEG);
  if (!gFrame || !gJpeg) {
    setStatus("memoria");
    return false;
  }
  // The HTTP client and the TLS handshake need a contiguous internal block.
  if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < 30000) {
    setStatus("memoria");
    return false;
  }
  snprintf(gUrl, sizeof(gUrl), "%.127s", url);
  snprintf(gUser, sizeof(gUser), "%.31s", user ? user : "");
  snprintf(gPass, sizeof(gPass), "%.39s", pass ? pass : "");
  gFrames = 0;
  gRun = true;
  gActive = true;
  const uint32_t gen = ++gGen;
  setStatus("collego");
  if (xTaskCreatePinnedToCore(streamTask, "camera", 12288, (void *)(uintptr_t)gen, 1, &gTask, 1) != pdPASS) {
    gRun = false;
    gActive = false;
    setStatus("task ko");
    return false;
  }
  return true;
}

void stop() {
  gRun = false;
  setStatus("stop");
}

bool active() { return gActive; }
uint32_t frames() { return gFrames; }
const uint16_t *pixels() { return gFrame; }
const char *status() { return gStatus; }

}  // namespace CameraStream

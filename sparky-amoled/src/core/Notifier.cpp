#include "Notifier.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <SD_MMC.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>

#include "../brain/Brain.h"
#include "../audio/Player.h"
#include "../face/Acts.h"
#include "../ui/Settings.h"
#include "../net/Mdns.h"

extern Settings settings;  // the one configuration (app/Config.cpp)

namespace {

constexpr int kSlots = 4;    // messages kept in memory (the rest is refused)
constexpr int kText = 512;   // chars per message: the balloon pages it
constexpr int kFile = 48;
constexpr int kUrl = 96;

enum : uint16_t { FREE = 0, QUEUED = 1, ACTIVE = 2 };

struct Slot {
  uint32_t id;
  uint16_t state;
  uint8_t prio;
  uint8_t flags;  // bit0 tts, bit1 file, bit2 url, bit3 b64
  uint8_t interactive;  // 1 = waits for a yes/no tap
  uint8_t response;     // 0 none, 1 yes, 2 no
  char text[kText];
  char file[kFile];
  char url[kUrl];
  char b64[2048];
};

Slot *gPool = nullptr;  // PSRAM: 4 x ~660 B, the internal heap stays free

// The worker (TTS / audio) is a task of its own: a TLS handshake and a 300 KB WAV
// must not stop the glass. It is created on the first begin() and lives for the
// session; it sleeps on a task notification until there is a message to play.
constexpr int kWorkerStack = 8192;

// How long an interactive message stays on the glass waiting for the answer (the text
// is read and the check / cross wait at the bottom). After this it retires on its own.
constexpr float kInteractiveHoldSec = 30.0f;

volatile bool gAbort = false;
volatile bool gAudioDone = true;

String nvsStr(const char *ns, const char *key, const char *def = "") {
  Preferences p;
  if (!p.begin(ns, true)) return String(def);
  String s = p.getString(key, def);
  p.end();
  return s;
}

// The profile the TTS must use: the active one when it has a TTS url, otherwise the
// first that has one (the same rule as the voice of the assistant).
void ttsProfile(String &base, String &key, String &model) {
  String active = nvsStr("assist", "active", "gemini");
  String profs = nvsStr("assist", "prof", "[]");
  JsonDocument d;
  if (deserializeJson(d, profs)) return;
  JsonArray arr = d.as<JsonArray>();
  // The enabled profiles in priority order: the first with a TTS/chat url wins, so the
  // voice follows the same order as the chat.
  struct P {
    JsonObject o;
    int prio;
    int idx;
  };
  P list[16];
  int n = 0, idx = 0;
  for (JsonObject o : arr) {
    if (n >= 16) break;
    bool en = o["enabled"].is<bool>() ? o["enabled"].as<bool>() : true;
    if (!en) { idx++; continue; }
    int pr = o["prio"].is<int>() ? o["prio"].as<int>() : 999;
    list[n] = {o, pr, idx};
    n++;
    idx++;
  }
  for (int i = 1; i < n; i++) {
    P k = list[i];
    int j = i - 1;
    while (j >= 0 && (list[j].prio > k.prio || (list[j].prio == k.prio && list[j].idx > k.idx))) {
      list[j + 1] = list[j];
      j--;
    }
    list[j + 1] = k;
  }
  for (int i = 0; i < n; i++) {
    String u = String(list[i].o["chatUrl"] | "");
    if (!u.length()) u = String(list[i].o["ttsUrl"] | "");
    if (!u.length()) continue;
    base = u;
    key = String(list[i].o["chatKey"] | "");
    model = String(list[i].o["ttsModel"] | "");
    if (!model.length()) model = String(list[i].o["model"] | "");
    if (!base.endsWith("/")) base += "/";
    if (base.endsWith("/v1/")) base = base.substring(0, base.length() - 4);
    return;
  }
  // No enabled custom profile: the servers found on the network (the auto discovery) are
  // the voice, and Gemini is the last resort (it cannot synthesize here).
  if (Mdns::enabled()) {
    int cnt = Mdns::count();
    for (int i = 0; i < cnt; i++) {
      Mdns::Server s;
      if (!Mdns::get(i, s)) continue;
      if (!s.api[0]) continue;
      // A server that is announced but closed must not eat the notification: the first
      // one that answers wins (a short probe, the notification is not a real-time task).
      WiFiClient probe;
      if (!probe.connect(s.ip, s.port, 300)) continue;
      probe.stop();
      base = s.api;
      key = "";
      model = "";
      if (!base.endsWith("/")) base += "/";
      Serial.printf("notifier: the discovered server takes over (%s)\n", base.c_str());
      return;
    }
  }
  if (active == "gemini" || n == 0) {
    key = nvsStr("assist", "gkey");
    base = "https://generativelanguage.googleapis.com/v1beta";
    model = "gemini-2.0-flash";
    return;
  }
}

// Streams a WAV from any Stream (HTTP body or SD file) into the player: the header is
// parsed on the first bytes, then the PCM is pushed in small blocks. A non-WAV body
// (a JSON error, an MP3) is refused: the device has no decoder for it.
bool pushWav(Stream &s, Player *p, size_t maxBytes) {
  uint8_t buf[512];
  size_t got = 0;
  bool header = true;
  uint16_t ch = 1;
  uint32_t rate = 24000;
  size_t dataOff = 0;
  size_t dataLen = 0;
  size_t scanned = 0;
  uint8_t *head = (uint8_t *)malloc(1024);
  if (!head) return false;
  size_t headLen = 0;
  int16_t *mono = (int16_t *)malloc(1024 * sizeof(int16_t));
  if (!mono) { free(head); return false; }
  while (got < maxBytes && !gAbort) {
    size_t n = s.readBytes(buf, sizeof(buf));
    if (n <= 0) break;
    got += (size_t)n;
    if (header) {
      size_t take = (size_t)n;
      if (headLen + take > 1024) take = 1024 - headLen;
      memcpy(head + headLen, buf, take);
      headLen += take;
      // Walk the RIFF chunks.
      size_t pos = 0;
      while (pos + 8 <= headLen) {
        uint32_t csz = (uint32_t)head[pos + 4] | ((uint32_t)head[pos + 5] << 8) |
                       ((uint32_t)head[pos + 6] << 16) | ((uint32_t)head[pos + 7] << 24);
        if (!memcmp(head + pos, "fmt ", 4)) {
          ch = (uint16_t)((uint16_t)head[pos + 10] | ((uint16_t)head[pos + 11] << 8));
          rate = (uint32_t)head[pos + 12] | ((uint32_t)head[pos + 13] << 8) |
                 ((uint32_t)head[pos + 14] << 16) | ((uint32_t)head[pos + 15] << 24);
          if (!ch) ch = 1;
        } else if (!memcmp(head + pos, "data", 4)) {
          dataOff = pos + 8;
          dataLen = csz;
          break;
        }
        pos += 8 + csz + (csz & 1);
      }
      if (dataOff && dataOff + 2 <= headLen) {
        // The first PCM bytes are already in the head buffer.
        size_t avail = headLen - dataOff;
        if (avail > (size_t)dataLen) avail = (size_t)dataLen;
        size_t frames = avail / (2 * ch);
        const int16_t *src = (const int16_t *)(head + dataOff);
        if (ch >= 2) {
          for (size_t i = 0; i < frames; i++) {
            int32_t acc = 0;
            for (uint16_t c = 0; c < ch; c++) acc += src[i * ch + c];
            mono[i] = (int16_t)(acc / ch);
          }
          p->pushPcm(mono, frames, (int)rate);
        } else {
          p->pushPcm(src, frames, (int)rate);
        }
        scanned = avail;
        header = false;
      } else if (headLen >= 1024) {
        // No data chunk in the first KB: not a WAV.
        break;
      }
      if (header && got >= 1024 && !dataOff) break;
    } else {
      size_t off = 0;
      while (off < (size_t)n && !gAbort) {
        size_t frames = ((size_t)n - off) / (2 * ch);
        if (frames > 512) frames = 512;
        const int16_t *src = (const int16_t *)(buf + off);
        if (ch >= 2) {
          for (size_t i = 0; i < frames; i++) {
            int32_t acc = 0;
            for (uint16_t c = 0; c < ch; c++) acc += src[i * ch + c];
            mono[i] = (int16_t)(acc / ch);
          }
          p->pushPcm(mono, frames, (int)rate);
        } else {
          p->pushPcm(src, frames, (int)rate);
        }
        off += frames * 2 * ch;
      }
    }
  }
  free(head);
  free(mono);
  return !header && scanned > 0;
}

bool pushWavFile(const char *path, Player *p, size_t maxBytes) {
  if (!SD_MMC.exists(path)) return false;
  File f = SD_MMC.open(path);
  if (!f) return false;
  bool ok = pushWav(f, p, maxBytes);
  f.close();
  return ok;
}

bool pushWavUrl(const String &url, Player *p, size_t maxBytes) {
  String u = url;
  if (!u.startsWith("http://") && !u.startsWith("https://")) return false;
  bool secure = u.startsWith("https://");
  String host, path;
  int port = secure ? 443 : 80;
  int p0 = u.indexOf("://") + 3;
  int slash = u.indexOf('/', p0);
  if (slash < 0) { host = u.substring(p0); path = "/"; }
  else { host = u.substring(p0, slash); path = u.substring(slash); }
  int colon = host.indexOf(':');
  if (colon > 0) { port = host.substring(colon + 1).toInt(); host = host.substring(0, colon); }
  char hostBuf[64];
  snprintf(hostBuf, sizeof(hostBuf), "%s", host.c_str());
  WiFiClient c;
  WiFiClientSecure cs;
  Stream *s = nullptr;
  if (secure) {
    cs.setInsecure();
    if (!cs.connect(hostBuf, port)) return false;
    s = &cs;
  } else {
    if (!c.connect(hostBuf, port)) return false;
    s = &c;
  }
  s->printf("GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", path.c_str(), hostBuf);
  // Skip the HTTP headers.
  int state = 0;
  char ch;
  while (s->available() || state < 4) {
    if (!s->available()) { delay(1); if (!s->available()) break; }
    size_t n = s->readBytes(&ch, 1);
    if (!n) break;
    if (state == 0 && ch == '\r') state = 1;
    else if (state == 1 && ch == '\n') state = 2;
    else if (state == 2 && ch == '\r') state = 3;
    else if (state == 3 && ch == '\n') state = 4;
    else state = 0;
  }
  bool ok = pushWav(*s, p, maxBytes);
  if (secure) cs.stop(); else c.stop();
  return ok;
}

bool pushWavB64(const char *b64, Player *p, size_t maxBytes) {
  String in(b64);
  int n = in.length();
  uint8_t *bin = (uint8_t *)malloc(n / 4 * 3 + 4);
  if (!bin) return false;
  size_t o = 0;
  int quad[4], qn = 0;
  for (int i = 0; i < n; i++) {
    char c = in[i];
    int v = -1;
    if (c >= 'A' && c <= 'Z') v = c - 'A';
    else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
    else if (c >= '0' && c <= '9') v = c - '0' + 52;
    else if (c == '+') v = 62;
    else if (c == '/') v = 63;
    else if (c == '=') { v = 0; }
    else continue;
    quad[qn++] = v;
    if (qn == 4) {
      bin[o++] = (uint8_t)((quad[0] << 2) | (quad[1] >> 4));
      bin[o++] = (uint8_t)((quad[1] << 4) | (quad[2] >> 2));
      bin[o++] = (uint8_t)((quad[2] << 6) | quad[3]);
      qn = 0;
    }
  }
  // A small WAV in memory: parse it with the same code by wrapping the buffer.
  // (The base64 path is for short notification sounds: a few hundred KB at most.)
  bool ok = false;
  if (o > 12 && !memcmp(bin, "RIFF", 4)) {
    // Find "data".
    size_t pos = 12;
    uint16_t ch = 1;
    uint32_t rate = 24000;
    size_t off = 0, len = 0;
    while (pos + 8 <= o) {
      uint32_t csz = (uint32_t)bin[pos + 4] | ((uint32_t)bin[pos + 5] << 8) |
                     ((uint32_t)bin[pos + 6] << 16) | ((uint32_t)bin[pos + 7] << 24);
      if (!memcmp(bin + pos, "fmt ", 4)) {
        ch = (uint16_t)((uint16_t)bin[pos + 10] | ((uint16_t)bin[pos + 11] << 8));
        rate = (uint32_t)bin[pos + 12] | ((uint32_t)bin[pos + 13] << 8) |
               ((uint32_t)bin[pos + 14] << 16) | ((uint32_t)bin[pos + 15] << 24);
        if (!ch) ch = 1;
      } else if (!memcmp(bin + pos, "data", 4)) {
        off = pos + 8; len = csz; break;
      }
      pos += 8 + csz + (csz & 1);
    }
    if (off && off + 2 <= o) {
      if (len > o - off) len = o - off;
      size_t frames = len / (2 * ch);
      int16_t *mono = (int16_t *)malloc(1024 * sizeof(int16_t));
      if (mono) {
        const int16_t *src = (const int16_t *)(bin + off);
        size_t done = 0;
        while (done < frames && !gAbort) {
          size_t k = frames - done > 512 ? 512 : frames - done;
          if (ch >= 2) {
            for (size_t i = 0; i < k; i++) {
              int32_t acc = 0;
              for (uint16_t c = 0; c < ch; c++) acc += src[(done + i) * ch + c];
              mono[i] = (int16_t)(acc / ch);
            }
            p->pushPcm(mono, k, (int)rate);
          } else {
            p->pushPcm(src + done, k, (int)rate);
          }
          done += k;
          delay(1);
        }
        free(mono);
        ok = done > 0;
      }
    }
  }
  free(bin);
  (void)maxBytes;
  return ok;
}

}  // namespace

void Notifier::begin(Player *player, Brain *brain) {
  if (started_) return;
  player_ = player;
  brain_ = brain;
  gPool = (Slot *)ps_malloc(sizeof(Slot) * kSlots);
  if (!gPool) gPool = (Slot *)calloc(sizeof(Slot) * kSlots, 1);  // last resort
  if (!gPool) return;
  for (int i = 0; i < kSlots; i++) gPool[i].state = FREE;
  started_ = true;
  if (!workerHandle_) {
    if (xTaskCreatePinnedToCore(workerEntry, "notify", kWorkerStack, this, 2, (TaskHandle_t *)&workerHandle_, 0) != pdPASS) {
      workerHandle_ = nullptr;
    }
  }
  Serial.println("notifier: ready");
}

int Notifier::slotIndex(int id) const {
  if (!gPool) return -1;
  for (int i = 0; i < kSlots; i++)
    if (gPool[i].id == id && gPool[i].state != FREE) return i;
  return -1;
}

int Notifier::post(const char *text, const NotifierOpts &o) {
  if (!started_ || !gPool || !text || !*text) return 0;
  NotifierOpts opt = o;
  if (opt.cat != CAT_USER) {
    if (!settings.notifySys) return 0;
    if (!(settings.notifyMask & (1u << opt.cat))) return 0;
    uint32_t now = millis();
    if ((uint32_t)(now - lastCatMs_[opt.cat]) < 20000) return 0;  // anti-flood
    lastCatMs_[opt.cat] = now;
    opt.tts = opt.tts && settings.notifyTts;  // the global voice option
  }
  int slot = -1;
  for (int i = 0; i < kSlots; i++)
    if (gPool[i].state == FREE) { slot = i; break; }
  if (slot < 0) {
    Serial.println("notifier: queue full");
    return 0;
  }
  Slot &s = gPool[slot];
  s.id = nextId_++;
  s.state = QUEUED;
  s.prio = opt.priority ? 1 : 0;
  s.flags = (uint8_t)((opt.tts ? 1 : 0) | (opt.audioFile ? 2 : 0) | (opt.audioUrl ? 4 : 0) | (opt.audioB64 ? 8 : 0));
  s.interactive = opt.interactive ? 1 : 0;
  s.response = 0;
  snprintf(s.text, sizeof(s.text), "%s", text);
  s.file[0] = 0;
  s.url[0] = 0;
  s.b64[0] = 0;
  if (opt.audioFile) snprintf(s.file, sizeof(s.file), "%s", opt.audioFile);
  if (opt.audioUrl) snprintf(s.url, sizeof(s.url), "%s", opt.audioUrl);
  if (opt.audioB64) snprintf(s.b64, sizeof(s.b64), "%s", opt.audioB64);
  // A high priority message goes right after the current one.
  int at = nOrder_;
  if (s.prio) {
    at = 0;
    while (at < nOrder_ && gPool[order_[at]].prio) at++;
  }
  for (int i = nOrder_; i > at; i--) order_[i] = order_[i - 1];
  order_[at] = slot;
  nOrder_++;
  Serial.printf("notifier: queued '%s' (id %u, %d waiting)\n", s.text, (unsigned)s.id, nOrder_ - 1);
  return (int)s.id;
}

void Notifier::startCurrent(uint32_t nowMs) {
  if (cur_ >= 0 || nOrder_ <= 0 || !gPool) return;
  // The assistant's answer is on the glass: it has the balloon, the queue waits.
  if (brain_ && brain_->activity() == Brain::SHOW && brain_->actName() && !strcmp(brain_->actName(), "Say")) return;
  int slot = order_[0];
  for (int i = 1; i < nOrder_; i++) order_[i - 1] = order_[i];
  nOrder_--;
  Slot &s = gPool[slot];
  if (s.state == FREE) return;
  cur_ = slot;
  s.state = ACTIVE;
  gAbort = false;
  gAudioDone = true;
  // An interactive message holds the balloon (and its check / cross) on the glass long
  // enough to be answered; the timing must be set before say() so the act lasts.
  Acts::setSayInteractive(s.interactive);
  respEndMs_ = 0;
  // An interactive message holds the balloon for the answer; any other message goes
  // back to the text-sized timing (a cancelled interactive must not leave a 30 s hold).
  Acts::setSayTiming(0.0f, s.interactive ? kInteractiveHoldSec : 0.0f, 0.15f);
  if (brain_) brain_->say(s.text);
  Acts::SayLayout L = Acts::sayLayout(nullptr);
  float dur = L.duration > 0.2f ? L.duration : 2.0f;
  endMs_ = nowMs + (uint32_t)(dur * 1000.0f) + 500;
  if (s.interactive) respEndMs_ = nowMs + (uint32_t)(kInteractiveHoldSec * 1000.0f) - 500;
  bool audio = (s.flags & (1 | 2 | 4 | 8)) != 0;  // tts, file, url or base64
  if (audio && workerHandle_) {
    gAudioDone = false;
    workerSlot_ = slot;
    xTaskNotifyGive((TaskHandle_t)workerHandle_);
  }
  Serial.printf("notifier: show id %u '%s'%s\n", (unsigned)s.id, s.text, audio ? " (+audio)" : "");
}

void Notifier::finishCurrent(const char *why) {
  if (cur_ < 0 || !gPool) return;
  Slot &s = gPool[cur_];
  Serial.printf("notifier: done id %u (%s), %d waiting\n", (unsigned)s.id, why, nOrder_);
  s.state = FREE;
  s.id = 0;
  cur_ = -1;
  endMs_ = 0;
  respEndMs_ = 0;
  shown_++;
  Acts::setSayInteractive(false);
  Acts::setSayTiming(0.0f, 0.0f, 0.15f);  // back to the text-sized balloon
  if (brain_) brain_->cancelSay();
}

void Notifier::poll(uint32_t nowMs) {
  if (!started_) return;
  if (cur_ < 0) {
    startCurrent(nowMs);
    return;
  }
  // An interactive message does not retire on its own: it waits for the answer, and
  // gives up (as "no answer") only when the window is over.
  if (gPool[cur_].interactive) {
    if (gPool[cur_].response) finishCurrent(gPool[cur_].response == 1 ? "yes" : "no");
    else if (respEndMs_ && (int32_t)(nowMs - respEndMs_) >= 0) finishCurrent("no answer");
    return;
  }
  // The text is over and the audio (if any) has been played: retire it.
  if (nowMs >= endMs_ && gAudioDone && player_ && !player_->playing()) finishCurrent("end");
}

void Notifier::cancel() {
  if (!started_) return;
  gAbort = true;
  if (player_) player_->clear();
  if (cur_ >= 0 && gPool) gPool[cur_].state = FREE;
  cur_ = -1;
  endMs_ = 0;
  respEndMs_ = 0;
  gAudioDone = true;
  workerSlot_ = -1;
  Acts::setSayInteractive(false);
  Acts::setSayTiming(0.0f, 0.0f, 0.15f);
  if (brain_) brain_->cancelSay();
  Serial.println("notifier: cancelled");
}

void Notifier::clear() {
  if (!gPool) return;
  for (int i = 0; i < kSlots; i++) {
    gPool[i].state = FREE;
    gPool[i].id = 0;
  }
  nOrder_ = 0;
  cur_ = -1;
  endMs_ = 0;
  respEndMs_ = 0;
  gAbort = true;
  if (player_) player_->clear();
  Acts::setSayInteractive(false);
  if (brain_) brain_->cancelSay();
  gAudioDone = true;
  Serial.println("notifier: cleared");
}

bool Notifier::active() const { return cur_ >= 0; }
int Notifier::queued() const { return nOrder_ > 0 ? nOrder_ : 0; }
const char *Notifier::currentText() const {
  if (cur_ < 0 || !gPool) return "";
  return gPool[cur_].text;
}
uint32_t Notifier::shown() const { return shown_; }

void Notifier::audioDone(int id) {
  if (cur_ >= 0 && gPool && gPool[cur_].id == id) gAudioDone = true;
}

bool Notifier::tap(float x, float y) {
  if (cur_ < 0 || !gPool || !gPool[cur_].interactive || gPool[cur_].response) return false;
  int hit = Acts::sayHit(x, y);
  if (!hit) return true;  // a tap on an interactive message is consumed anyway
  return respond(hit == 1);
}

bool Notifier::respond(bool yes) {
  if (cur_ < 0 || !gPool || !gPool[cur_].interactive || gPool[cur_].response) return false;
  uint32_t id = gPool[cur_].id;
  gPool[cur_].response = yes ? 1 : 2;
  lastResponse_ = yes ? 1 : 2;
  lastResponseId_ = id;
  Serial.printf("notifier: answer %s to id %u\n", yes ? "yes" : "no", (unsigned)id);
  finishCurrent(yes ? "yes" : "no");
  return true;
}

bool Notifier::awaitingResponse() const {
  return cur_ >= 0 && gPool && gPool[cur_].interactive && !gPool[cur_].response;
}
uint8_t Notifier::lastResponse() const { return lastResponse_; }
uint32_t Notifier::lastResponseId() const { return lastResponseId_; }
bool Notifier::currentInteractive() const {
  return cur_ >= 0 && gPool && gPool[cur_].interactive;
}
uint32_t Notifier::currentId() const {
  return (cur_ >= 0 && gPool) ? gPool[cur_].id : 0;
}

void Notifier::workerEntry(void *arg) { ((Notifier *)arg)->worker(); }

void Notifier::worker() {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (!started_ || !gPool) continue;
    int slot = workerSlot_;
    if (slot < 0) continue;
    Slot &s = gPool[slot];
    gAbort = false;
    bool ok = false;
    if (s.flags & 1) {
      // TTS: the server answers with a WAV (OpenAI-compatible /v1/audio/speech).
      String base, key, model;
      ttsProfile(base, key, model);
      Serial.printf("notifier: tts base %s model %s\n", base.c_str(), model.c_str());
      if (base.length()) {
        String url = base;
        if (!url.endsWith("/")) url += "/";
        // The OpenAI-compatible path: /v1/audio/speech (the server also accepts it).
        if (url.endsWith("/v1/")) url += "audio/speech";
        else url += "v1/audio/speech";
        String body = String("{\"model\":\"") + model + "\",\"input\":\"" + s.text +
                      "\",\"voice\":\"default\",\"speed\":1.0}";
        // POST with a raw client (the body is small, the answer is a stream).
        String host, path;
        int port = 80;
        bool secure = url.startsWith("https://");
        if (secure) port = 443;
        int p = url.indexOf("://") + 3;
        int slash = url.indexOf('/', p);
        if (slash < 0) { host = url.substring(p); path = "/"; }
        else { host = url.substring(p, slash); path = url.substring(slash); }
        int colon = host.indexOf(':');
        if (colon > 0) { port = host.substring(colon + 1).toInt(); host = host.substring(0, colon); }
        char hostBuf[64];
        snprintf(hostBuf, sizeof(hostBuf), "%s", host.c_str());
        WiFiClient c;
        WiFiClientSecure cs;
        Stream *st = nullptr;
        if (secure) {
          cs.setInsecure();
          if (cs.connect(hostBuf, port)) st = &cs;
        } else {
          if (c.connect(hostBuf, port)) st = &c;
        }
        if (st) {
          char auth[96] = {0};
          if (key.length()) snprintf(auth, sizeof(auth), "Authorization: Bearer %s\r\n", key.c_str());
          st->printf("POST %s HTTP/1.1\r\nHost: %s\r\n%sContent-Type: application/json\r\nContent-Length: %u\r\nConnection: close\r\n\r\n%s",
                     path.c_str(), hostBuf, auth, (unsigned)body.length(), body.c_str());
          int state = 0;
          char ch;
          while (state < 4) {
            if (!st->available()) { delay(1); if (!st->available()) break; }
            if (!st->readBytes(&ch, 1)) break;
            if (state == 0 && ch == '\r') state = 1;
            else if (state == 1 && ch == '\n') state = 2;
            else if (state == 2 && ch == '\r') state = 3;
            else if (state == 3 && ch == '\n') state = 4;
            else state = 0;
          }
          Serial.println("notifier: tts connected");
          ok = pushWav(*st, player_, 4u * 1024u * 1024u);
          Serial.printf("notifier: tts wav %s\n", ok ? "ok" : "refused");
          if (secure) cs.stop(); else c.stop();
        }
      }
    } else if (s.flags & 2) {
      ok = pushWavFile(s.file, player_, 4u * 1024u * 1024u);
    } else if (s.flags & 4) {
      ok = pushWavUrl(String(s.url), player_, 4u * 1024u * 1024u);
    } else if (s.flags & 8) {
      ok = pushWavB64(s.b64, player_, 0);
    }
    if (!ok) Serial.printf("notifier: audio refused (id %u)\n", (unsigned)s.id);
    // Wait for the ring to drain (the player has a short tail).
    uint32_t t0 = millis();
    while (!gAbort && player_ && (player_->playing() || player_->queuedSamples() > 0) &&
           (uint32_t)(millis() - t0) < 60000) {
      delay(5);
    }
    gAudioDone = true;
    workerSlot_ = -1;
  }
}

Notifier notifier;
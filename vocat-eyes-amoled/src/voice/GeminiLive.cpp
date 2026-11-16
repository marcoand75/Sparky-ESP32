#include "GeminiLive.h"

#include <Arduino.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <string.h>

#include "../../Config.h"
#include "../audio/Listener.h"
#include "../audio/Player.h"

#ifdef EMULATOR
// On Windows there is no network: a session "connects" and listens, nothing more.
bool GeminiLive::begin(Player *player, Listener *listener) {
  player_ = player;
  listener_ = listener;
  return true;
}
void GeminiLive::start() {
  if (active_) return;
  active_ = connected_ = true;
  startedMs_ = millis();
  emit(TE_CONNECTED, "", "");
}
void GeminiLive::stop() {
  if (!active_) return;
  active_ = connected_ = false;
  emit(TE_CLOSED, "", "");
}
bool GeminiLive::takeEvent(TalkEvent &e) {
  TalkEvent *q = (TalkEvent *)events_;
  if (!q || q->kind == TE_NONE) return false;
  e = *q;
  q->kind = TE_NONE;
  return true;
}
void GeminiLive::emit(uint8_t kind, const char *name, const char *text) {
  if (!events_) events_ = new TalkEvent();
  TalkEvent *q = (TalkEvent *)events_;
  q->kind = kind;
  strncpy(q->name, name, sizeof(q->name) - 1);
  strncpy(q->text, text, sizeof(q->text) - 1);
}
bool GeminiLive::wifiConnected() const { return reconnect_ && millis() - wifiSinceMs_ > 2500; }
const char *GeminiLive::wifiInfo() const { return wifiConnected() ? "192.168.1.42" : "no wifi (emu)"; }
void GeminiLive::requestScan() {}
int GeminiLive::scanResult(WifiNet *, int) { return 0; }
void GeminiLive::doScan() {}
void GeminiLive::setCredentials(const char *ssid, const char *pass) {
  strncpy(ssid_, ssid, sizeof(ssid_) - 1);
  strncpy(pass_, pass, sizeof(pass_) - 1);
  reconnect_ = true;
  wifiSinceMs_ = millis();
  Serial.printf("wifi: would join '%s' (%d chars of password)\n", ssid_, (int)strlen(pass_));
}
void GeminiLive::taskEntry(void *) {}
void GeminiLive::task() {}
void GeminiLive::ensureWifi() {}
bool GeminiLive::openSession() { return false; }
void GeminiLive::closeSession() {}
void GeminiLive::pumpMic() {}
void GeminiLive::onMessage(const char *, size_t) {}
void GeminiLive::sendAudio(const int16_t *, size_t) {}
void GeminiLive::sendToolResponse(const char *, const char *) {}
void GeminiLive::micSink(void *, const int16_t *, size_t) {}
void GeminiLive::probe() { Serial.println("probe: not on the emulator"); }

#else
#include <ArduinoJson.h>
#include <WebSocketsClient.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/stream_buffer.h>
#include <mbedtls/base64.h>
#include <time.h>

#include "../../secrets.h"
#include "google_roots.h"

namespace {
WebSocketsClient *ws = nullptr;
GeminiLive *self = nullptr;
StaticStreamBuffer_t micStatic;

// ArduinoJson keeps the parsed message in PSRAM (the audio chunks are big)
struct PsramAllocator : ArduinoJson::Allocator {
  void *allocate(size_t n) override { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
  void deallocate(void *p) override { heap_caps_free(p); }
  void *reallocate(void *p, size_t n) override { return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
};
PsramAllocator psram;

const char *HOST = "generativelanguage.googleapis.com";
const char *PATH = "/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent?key=";

// scratch buffers in PSRAM
char *txBuf = nullptr;      // JSON with one audio chunk
uint8_t *pcmBuf = nullptr;  // decoded reply audio
const size_t TX_BUF = 16 * 1024;
const size_t PCM_BUF = 96 * 1024;
const size_t CHUNK = 1600;  // 100 ms of microphone per message
}  // namespace

bool GeminiLive::begin(Player *player, Listener *listener) {
  player_ = player;
  listener_ = listener;
  self = this;
  // The key typed on the web Assistant tab is stored in NVS and survives a
  // reboot: load it here, otherwise the saved key is only used by the config
  // endpoints and a restart silently falls back to secrets.h.
  if (!apiKey_.length()) {
    Preferences prefs;
    if (prefs.begin("assist", true)) {
      String k = prefs.getString("gkey", "");
      prefs.end();
      if (k.length()) apiKey_ = k;
    }
  }
  if (!apiKey_.length()) apiKey_ = GEMINI_API_KEY;
  // The Live URL uses ?key=<API key>. An ephemeral token (AQ.xxx, from
  // /v1beta/authTokens) is NOT valid there: the handshake answers 401/403 and the
  // session never opens. Say it clearly instead of failing silently.
  if (apiKey_.startsWith("AQ.") || apiKey_.startsWith("aq.")) {
    Serial.println("gemini: the key is an ephemeral token (AQ.xxx): put the API key");
    Serial.println("gemini: (AIza...) in Assistant -> Save key, the Live uses ?key=");
  }
  // The network is not managed here: Net owns the link, the retry and the badge.
  // This class only opens a session when the link is already up.
  events_ = xQueueCreate(8, sizeof(TalkEvent));
  const size_t bytes = 32000 * sizeof(int16_t);  // two seconds of microphone
  uint8_t *storage = (uint8_t *)ps_malloc(bytes);
  if (storage) mic_ = xStreamBufferCreateStatic(bytes, 1, storage, &micStatic);
  txBuf = (char *)ps_malloc(TX_BUF);
  pcmBuf = (uint8_t *)ps_malloc(PCM_BUF);
  listener_->setSink(micSink, this);
  listener_->setSinkEnabled(true);  // micSink itself drops everything while no session is open
  // The task exists only while a session is wanted: 24 KB of internal stack are too
  // much to hold for a transport that is idle most of the time.
  taskStarted_ = false;
  return true;
}

void GeminiLive::start() {
  if (active_) return;
  want_ = true;
  startTask();
}

void GeminiLive::stop() {
  want_ = false;
  // The task closes the session and goes back to sleep; when it has been idle for a
  // while it deletes itself (the stack goes back to the heap).
  stopRequested_ = true;
}

bool GeminiLive::takeEvent(TalkEvent &e) {
  if (!events_) return false;
  return xQueueReceive((QueueHandle_t)events_, &e, 0) == pdTRUE;
}

void GeminiLive::emit(uint8_t kind, const char *name, const char *text) {
  TalkEvent e;
  e.kind = kind;
  strncpy(e.name, name, sizeof(e.name) - 1);
  strncpy(e.text, text, sizeof(e.text) - 1);
  xQueueSend((QueueHandle_t)events_, &e, 0);
}

bool GeminiLive::wifiConnected() const { return Net::connected(); }
const char *GeminiLive::wifiInfo() const {
  switch (Net::state()) {
    case NetState::CONNECTED: return Net::ip();
    case NetState::SCANNING: return "searching";
    case NetState::CONNECTING: return "connecting";
    case NetState::FAILED: return Net::reason();
    default: return "no network";
  }
}

// The scan and the credentials belong to the network service: the assistant only
// asks for them (the same service the Wi-Fi setup and the badge use).
void GeminiLive::requestScan() { Net::requestScan(); }

int GeminiLive::scanResult(WifiNet *out, int max) {
  NetAp nets[20];
  int n = Net::scanResult(nets, 20);
  if (n < 0) return -1;
  for (int i = 0; i < n && i < max; i++) {
    strncpy(out[i].ssid, nets[i].ssid, sizeof(out[i].ssid) - 1);
    out[i].ssid[sizeof(out[i].ssid) - 1] = 0;
    out[i].rssi = nets[i].rssi;
    out[i].open = nets[i].open;
  }
  return n;
}

void GeminiLive::probe() {
  Serial.printf("probe: time=%ld wifi=%s ip=%s heap=%u\n", (long)time(nullptr), WiFi.isConnected() ? "up" : "down",
                WiFi.localIP().toString().c_str(), (unsigned)ESP.getFreeHeap());
  // No DNS without a link: lwIP is not initialized and the call aborts the device
  // (assert in sys_arch.c). The probe is a diagnostic, not a reason to crash.
  if (!WiFi.isConnected()) {
    Serial.println("probe: no link, skipped");
    return;
  }
  IPAddress ip;
  bool dns = WiFi.hostByName(HOST, ip);
  Serial.printf("probe: dns %s -> %s\n", HOST, dns ? ip.toString().c_str() : "FAILED");
  if (!dns) return;
  WiFiClientSecure c;
  c.setInsecure();  // no CA list: the handshake fits the free RAM
  c.setTimeout(10);
  uint32_t t0 = millis();
  bool ok = c.connect(HOST, 443);
  Serial.printf("probe: tls %s in %lu ms\n", ok ? "ok" : "FAILED", (unsigned long)(millis() - t0));
  if (!ok) {
    char buf[120];
    int e = c.lastError(buf, sizeof(buf));
    Serial.printf("probe: error %d %s\n", e, buf);
    return;
  }
  String req = String("GET ") + PATH + apiKey_ + " HTTP/1.1\r\n";
  req += String("Host: ") + HOST + "\r\n";
  req += "Upgrade: websocket\r\nConnection: Upgrade\r\n";
  req += "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
  c.print(req);
  t0 = millis();
  while (!c.available() && millis() - t0 < 8000) delay(10);
  int n = 0;
  while (c.available() && n < 14) {
    String l = c.readStringUntil('\n');
    l.trim();
    if (l.length()) Serial.printf("probe: < %s\n", l.c_str());
    n++;
  }
  c.stop();
}

// WebSocket event handler
void wsEvent(WStype_t type, uint8_t *payload, size_t length) {
  if (!self) return;
  switch (type) {
    case WStype_DISCONNECTED:
      self->connected_ = false;
      // The payload of the close event is the reason the server gave (often the
      // HTTP status line of the rejected upgrade, e.g. "HTTP/1.1 401 Unauthorized").
      if (length) {
        char r[160];
        size_t k = length < sizeof(r) - 1 ? length : sizeof(r) - 1;
        memcpy(r, payload, k);
        r[k] = 0;
        Serial.printf("gemini: socket closed: %s\n", r);
      } else {
        Serial.println("gemini: socket closed (no reason)");
      }
      break;
    case WStype_CONNECTED:
      self->setupDone_ = false;
      break;
    case WStype_TEXT:
      if (length > 0) self->onMessage((const char *)payload, length);
      break;
    case WStype_ERROR:
      if (length) {
        char r[160];
        size_t k = length < sizeof(r) - 1 ? length : sizeof(r) - 1;
        memcpy(r, payload, k);
        r[k] = 0;
        Serial.printf("gemini: ws error: %s\n", r);
      } else {
        Serial.println("gemini: ws error");
      }
      break;
    default:
      break;
  }
}

bool GeminiLive::openSession() {
  if (!ws) {
    ws = new WebSocketsClient();
    ws->onEvent(wsEvent);
  }
  String url = String("wss://") + HOST + PATH + apiKey_;
  // Diagnostic: the DNS, the TLS and the HTTP status of the upgrade request. If the
  // handshake fails, the line "probe: < HTTP/1.1 ..." says why (401/403/404) instead
  // of the generic "could not reach Gemini".
  probe();
  emit(TE_CONNECTING, "", "");
  closeText_[0] = 0;
  // the certificate check needs the real date: wait for NTP a little, if it is not there yet
  for (int i = 0; i < 50 && time(nullptr) < 1700000000; i++) vTaskDelay(pdMS_TO_TICKS(100));
  if (time(nullptr) < 1700000000) Serial.println("gemini: clock not set yet, the certificate may fail");
  // The TLS handshake needs ~40 KB of internal RAM and the free heap is ~36 KB:
  // free the audio ring and release the SD cache first, otherwise the handshake
  // dies with 'SSL - Memory allocation failed'.
  if (player_) player_->clear();
  Serial.printf("probe: largest free block %u\n", (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  // No CA list: with the chain the handshake needs more RAM than the device has
  // left (SSL - Memory allocation failed) and the session never opens. The same
  // choice as httpGetJson, which works.
  ws->beginSSL(HOST, 443, url.c_str());
  // wait for connection
  uint32_t t0 = millis();
  while (!ws->isConnected() && millis() - t0 < 10000) {
    ws->loop();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  if (!ws->isConnected()) {
    emit(TE_FAILED, "", "could not reach Gemini");
    return false;
  }
  // the setup message
  JsonDocument doc(&psram);
  JsonObject setup = doc["setup"].to<JsonObject>();
  setup["model"] = String("models/") + GEMINI_MODEL;
  JsonObject gen = setup["generationConfig"].to<JsonObject>();
  gen["responseModalities"].add("AUDIO");
  gen["speechConfig"]["voiceConfig"]["prebuiltVoiceConfig"]["voiceName"] = voice_;
  setup["systemInstruction"]["parts"][0]["text"] = prompt_;
  JsonDocument toolsDoc(&psram);
  if (deserializeJson(toolsDoc, tools_) == DeserializationError::Ok) setup["tools"][0]["functionDeclarations"] = toolsDoc.as<JsonArray>();
  setup["outputAudioTranscription"].to<JsonObject>();
  setup["inputAudioTranscription"].to<JsonObject>();
  String msg;
  serializeJson(doc, msg);
  setupDone_ = false;
  ws->sendTXT(msg);
  uint32_t t1 = millis();
  while (!setupDone_ && millis() - t1 < 10000) {
    ws->loop();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  if (!setupDone_) {
    if (closeText_[0]) {
      char why[120];
      snprintf(why, sizeof(why), "Gemini: %.100s", closeText_);
      emit(TE_FAILED, "", why);
    } else {
      emit(TE_FAILED, "", "Gemini did not accept the setup");
    }
    ws->disconnect();
    return false;
  }
  xStreamBufferReset((StreamBufferHandle_t)mic_);
  connected_ = true;
  startedMs_ = lastServerMs_ = lastVoiceMs_ = millis();
  emit(TE_CONNECTED, "", "");
  // a first turn so it greets right away (a text, as if the user had said it)
  JsonDocument hello(&psram);
  JsonObject turn = hello["clientContent"]["turns"].add<JsonObject>();
  turn["role"] = "user";
  char first[200];
  time_t now = time(nullptr);
  struct tm lt;
  localtime_r(&now, &lt);
  if (now > 1700000000) {
    static const char *DAYS[] = {"domingo", "lunes", "martes", "miercoles", "jueves", "viernes", "sabado"};
    snprintf(first, sizeof(first),
             "(te acaban de activar. Ahora son las %02d:%02d del %s %d/%d/%d. "
             "Saluda en una frase corta y pregunta que quiero)",
             lt.tm_hour, lt.tm_min, DAYS[lt.tm_wday], lt.tm_mday, lt.tm_mon + 1, lt.tm_year + 1900);
  } else {
    snprintf(first, sizeof(first), "(te acaban de activar: saluda en una frase corta y pregunta que quiero)");
  }
  turn["parts"][0]["text"] = first;
  turn["turnComplete"] = true;
  hello["clientContent"]["turnComplete"] = true;
  String hi;
  serializeJson(hello, hi);
  ws->sendTXT(hi);
  return true;
}

void GeminiLive::closeSession() {
  if (ws && ws->isConnected()) ws->disconnect();
  connected_ = false;
  player_->clear();
  emit(TE_CLOSED, "", "");
}

void GeminiLive::sendAudio(const int16_t *pcm, size_t n) {
  size_t olen = 0;
  const char *head = "{\"realtimeInput\":{\"audio\":{\"mimeType\":\"audio/pcm;rate=16000\",\"data\":\"";
  const char *tail = "\"}}}";
  size_t hl = strlen(head);
  memcpy(txBuf, head, hl);
  if (mbedtls_base64_encode((unsigned char *)txBuf + hl, TX_BUF - hl - 8, &olen, (const unsigned char *)pcm, n * 2) != 0) return;
  memcpy(txBuf + hl + olen, tail, strlen(tail) + 1);
  ws->sendTXT(txBuf, hl + olen + strlen(tail));
}

void GeminiLive::sendToolResponse(const char *id, const char *name) {
  JsonDocument doc(&psram);
  JsonObject r = doc["toolResponse"]["functionResponses"].add<JsonObject>();
  r["id"] = id;
  r["name"] = name;
  r["response"]["result"] = "ok";
  String msg;
  serializeJson(doc, msg);
  ws->sendTXT(msg);
}

// A text turn on the live session: the model answers with audio and its words are
// transcribed back (outputTranscription), which is exactly what the chat page
// needs. This is the path that works with the ephemeral token.
bool GeminiLive::sendText(const char *text) {
  if (!text || !*text || !connected_) return false;
  JsonDocument doc(&psram);
  doc["clientContent"]["turns"][0]["role"] = "user";
  doc["clientContent"]["turns"][0]["parts"][0]["text"] = text;
  doc["clientContent"]["turnComplete"] = true;
  String msg;
  serializeJson(doc, msg);
  textBuf_ = "";
  textDone_ = false;
  ws->sendTXT(msg);
  Serial.printf("talk: text turn (%u chars)\n", (unsigned)strlen(text));
  return true;
}

bool GeminiLive::takeText(String &out, uint32_t timeoutMs) {
  uint32_t t0 = millis();
  while (!textDone_ && (uint32_t)(millis() - t0) < timeoutMs) delay(20);
  out = textBuf_;
  bool ok = textDone_ && out.length() > 0;
  if (!ok && !textDone_) Serial.println("talk: text turn timed out");
  textDone_ = false;
  textBuf_ = "";
  return ok;
}

// Sends the microphone up, 100 ms at a time, unless the robot is talking (it would hear itself).
void GeminiLive::pumpMic() {
  // 3.2 KB for 100 ms of microphone: in the PSRAM (the internal heap is what the TLS
  // handshake needs). Allocated on the first audio message and kept.
  static int16_t *chunk = nullptr;
  if (!chunk) {
    chunk = (int16_t *)heap_caps_malloc(sizeof(int16_t) * CHUNK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!chunk) {
      vTaskDelay(pdMS_TO_TICKS(10));  // no room: try again later, drop this turn
      return;
    }
  }
  StreamBufferHandle_t sb = (StreamBufferHandle_t)mic_;
  while (xStreamBufferBytesAvailable(sb) >= CHUNK * sizeof(int16_t)) {
    xStreamBufferReceive(sb, chunk, CHUNK * sizeof(int16_t), 0);
    if (player_->playing()) continue;  // half duplex: dropped while it speaks
    sendAudio(chunk, CHUNK);
  }
  if (listener_->voice()) lastVoiceMs_ = millis();
}

void GeminiLive::onMessage(const char *data, size_t len) {
  JsonDocument doc(&psram);
  if (deserializeJson(doc, data, len) != DeserializationError::Ok) return;
  if (doc["setupComplete"].is<JsonObject>()) {
    setupDone_ = true;
    return;
  }
  JsonObject sc = doc["serverContent"];
  if (sc) {
    lastServerMs_ = millis();
    if (sc["interrupted"] | false) {
      player_->clear();
      emit(TE_INTERRUPTED, "", "");
    }
    JsonArray parts = sc["modelTurn"]["parts"];
    bool first = !player_->playing();
    for (JsonObject p : parts) {
      const char *b64 = p["inlineData"]["data"];
      if (!b64) continue;
      size_t olen = 0;
      if (mbedtls_base64_decode(pcmBuf, PCM_BUF, &olen, (const unsigned char *)b64, strlen(b64)) != 0) continue;
      if (first) {
        emit(TE_AUDIO, "", "");
        first = false;
      }
      player_->push24k((const int16_t *)pcmBuf, olen / 2);
    }
    const char *heard = sc["inputTranscription"]["text"];
    if (heard && *heard) Serial.printf("you: %s\n", heard);
    const char *tr = sc["outputTranscription"]["text"];
    if (tr && *tr) {
      emit(TE_TEXT, "", tr);
      if (textBuf_.length() < 900) textBuf_ += tr;
    }
    if (sc["turnComplete"] | false) {
      emit(TE_TURN_DONE, "", "");
      textDone_ = true;
    }
    return;
  }
  JsonArray calls = doc["toolCall"]["functionCalls"];
  if (calls) {
    for (JsonObject c : calls) {
      const char *name = c["name"] | "";
      const char *id = c["id"] | "";
      char arg[120] = {0};
      JsonObject args = c["args"];
      for (JsonPair kv : args) {
        if (kv.value().is<const char *>()) {
          strncpy(arg, kv.value().as<const char *>(), sizeof(arg) - 1);
          break;
        }
        if (kv.value().is<float>()) {
          snprintf(arg, sizeof(arg), "%g", kv.value().as<float>());
          break;
        }
      }
      emit(TE_TOOL, name, arg);
      sendToolResponse(id, name);
    }
    return;
  }
  if (doc["goAway"].is<JsonObject>()) want_ = false;
}

void GeminiLive::micSink(void *arg, const int16_t *pcm, size_t n) {
  GeminiLive *g = (GeminiLive *)arg;
  if (!g->mic_ || !g->connected_) return;
  xStreamBufferSend((StreamBufferHandle_t)g->mic_, pcm, n * sizeof(int16_t), 0);
}

void GeminiLive::taskEntry(void *arg) { ((GeminiLive *)arg)->task(); }

// Creates the worker on demand: the 24 KB of internal stack are the biggest block the
// assistant needs, and it is needed only while a conversation is open.
void GeminiLive::startTask() {
  if (taskStarted_) return;
  if (xTaskCreatePinnedToCore(taskEntry, "gemini", 24 * 1024, this, 3, nullptr, 0) != pdPASS) {
    Serial.printf("gemini: task create failed (heap %u)\n", (unsigned)esp_get_free_heap_size());
    return;
  }
  taskStarted_ = true;
  Serial.println("gemini: task started");
}

// The task exists only while a conversation is wanted: it opens the session, keeps it
// alive, and deletes itself when the conversation has been idle for a while. That is
// what gives the 24 KB of internal stack back to the rest of the system.
void GeminiLive::task() {
  bool clockSet = false;
  uint32_t idleSince = millis();
  for (;;) {
    if (want_ && !active_) {
      active_ = true;
      if (!Net::connected()) {
        emit(TE_FAILED, "wifi", Net::state() == NetState::FAILED ? Net::reason() : "not connected");
        active_ = want_ = false;
      } else if (!openSession()) {
        active_ = false;
      } else {
        idleSince = millis();
      }
    }

    if (active_) {
      ws->loop();
      pumpMic();
      uint32_t now = millis();
      bool quiet = now - lastServerMs_ > idleEndMs_ && now - lastVoiceMs_ > idleEndMs_ && !player_->playing();
      if (quiet || now - startedMs_ > TALK_MAX_MS) {
        want_ = false;
        active_ = false;
        closeSession();
      }
      idleSince = now;
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }

    // Idle: the session is closed. Give the stack back after a moment (the user may
    // start again right away, and a repeated create/delete churns the heap).
    if (want_ || millis() - idleSince < IDLE_KEEP_MS) {
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }
    Serial.printf("gemini: task done (free heap %u)\n", (unsigned)esp_get_free_heap_size());
    taskStarted_ = false;
    vTaskDelete(nullptr);
  }
}
#endif

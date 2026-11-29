#include "Mdns.h"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>

#include "Net.h"

namespace Mdns {
namespace {

// The DNS-SD service of the AiLocalVoiceServer: the name and the protocol WITHOUT the
// leading underscore (the library adds it).
constexpr const char *kService = "ailocalvoiceserver";
constexpr const char *kProto = "tcp";

// How often the network is browsed. The servers can restart or change IP, so the list
// is refreshed: a minute is enough for a house, and the query costs nothing when
// nothing answers.
constexpr uint32_t kScanPeriodMs = 30000;

// The mDNS stack needs a moment after the link is up before it answers.
constexpr uint32_t kStartDelayMs = 2000;

// The task stack: the query itself lives in the IDF (its own allocation), the task only
// walks the answers.
constexpr uint32_t kTaskStack = 6144;

// The hostname of the robot on the network (the mDNS responder needs one).
constexpr const char *kHostname = "sparky-esp32";

struct State {
  bool responder = false;    // the mDNS stack is up
  bool task = false;         // the scan task is running
  volatile bool wantScan = false;
  volatile bool stop = false;
  volatile bool scanning = false;
  volatile int count = 0;
  Server servers[kMaxServers];
  char error[48] = {0};
  uint32_t lastScanMs = 0;
  uint32_t startMs = 0;
  uint32_t lastPeriodicMs = 0;
};
State S;

// The setting lives in the NVS, but it is read once: the main loop calls poll() every
// frame and opening the NVS every time would be a waste of the flash and the CPU.
bool gEnabled = false;
bool gEnabledLoaded = false;

// The list is written by the scan task and read by the web handlers: the copy is short
// and happens in a critical section (the same core, a few microseconds).
portMUX_TYPE sMux = portMUX_INITIALIZER_UNLOCKED;

bool nvsGetEnabled() {
  Preferences p;
  if (!p.begin("assist", true)) return false;
  bool v = p.getBool("discover", false);
  p.end();
  return v;
}

void nvsSetEnabled(bool v) {
  Preferences p;
  if (!p.begin("assist", false)) return;
  p.putBool("discover", v);
  p.end();
}

// Copies a String into a fixed field without overflowing it.
void copyField(char *dst, size_t n, const String &src) { snprintf(dst, n, "%s", src.c_str()); }

// The scan: it runs in the task, it blocks for up to 3 s.
void runScan() {
  int found = 0;
  Server list[kMaxServers];
  char error[48] = {0};

  int n = MDNS.queryService(kService, kProto);
  Serial.printf("mdns: %d server(s) for _%s._%s\n", n, kService, kProto);

  for (int i = 0; i < n && found < kMaxServers; i++) {
    IPAddress ip = MDNS.address(i);
    uint16_t port = MDNS.port(i);
    if ((uint32_t)ip == 0 || port == 0) continue;  // the answer is not resolved yet

    Server s;
    s.port = port;
    copyField(s.ip, sizeof(s.ip), ip.toString());
    copyField(s.host, sizeof(s.host), MDNS.hostname(i));

    String inst = MDNS.instanceName(i);
    String name = MDNS.hasTxt(i, "name") ? MDNS.txt(i, "name") : String();
    String api = MDNS.hasTxt(i, "api") ? MDNS.txt(i, "api") : String();
    String plat = MDNS.hasTxt(i, "platform") ? MDNS.txt(i, "platform") : String();
    String ver = MDNS.hasTxt(i, "version") ? MDNS.txt(i, "version") : String();

    if (!name.length()) name = inst;
    if (!name.length()) name = s.host;
    copyField(s.name, sizeof(s.name), name);
    copyField(s.platform, sizeof(s.platform), plat);
    copyField(s.version, sizeof(s.version), ver);

    // The base URL: the TXT "api" when the server publishes a usable one, otherwise the
    // address and the port of the answer.
    String base = api;
    if (!base.startsWith("http://") && !base.startsWith("https://")) {
      base = "http://" + String(s.ip) + ":" + String(port);
    }
    while (base.endsWith("/")) base.remove(base.length() - 1);
    copyField(s.api, sizeof(s.api), base);

    s.seenMs = millis();
    list[found++] = s;
    Serial.printf("mdns:   [%d] '%s' %s:%u (%s%s)\n", i, s.name, s.ip, s.port, s.platform,
                  ver.length() ? ver.c_str() : "");
  }

  if (!found) snprintf(error, sizeof(error), "nessun server trovato");

  portENTER_CRITICAL(&sMux);
  memcpy(S.servers, list, sizeof(list));
  S.count = found;
  snprintf(S.error, sizeof(S.error), "%s", error);
  S.lastScanMs = millis();
  portEXIT_CRITICAL(&sMux);
}

void scanTask(void *) {
  for (;;) {
    if (S.stop) break;
    if (!S.wantScan) {
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }
    S.wantScan = false;
    S.scanning = true;
    runScan();
    S.scanning = false;
  }
  // The task ends by itself: the responder goes down with it.
  if (S.responder) {
    MDNS.end();
    S.responder = false;
  }
  S.task = false;
  vTaskDelete(nullptr);
}

}  // namespace

void poll(uint32_t nowMs) {
  if (!gEnabledLoaded) {
    gEnabledLoaded = true;
    gEnabled = nvsGetEnabled();
    Serial.printf("mdns: the auto discovery is %s\n", gEnabled ? "on" : "off");
  }

  const bool want = gEnabled;
  const bool up = Net::connected();

  if (want && up) {
    if (!S.responder) {
      // The stack is started once the link is really up: a begin() on a link without an
      // address fails and leaves the responder half-open.
      if (S.startMs == 0) S.startMs = nowMs;
      if ((uint32_t)(nowMs - S.startMs) >= kStartDelayMs) {
        if (MDNS.begin(kHostname)) {
          S.responder = true;
          S.startMs = 0;
          Serial.printf("mdns: the responder is up (%s)\n", kHostname);
        } else {
          Serial.println("mdns: begin failed");
          S.startMs = nowMs;
        }
      }
    }
    if (S.responder && !S.task) {
      S.task = true;
      S.stop = false;
      if (xTaskCreate(scanTask, "mdns", kTaskStack, nullptr, 3, nullptr) != pdPASS) {
        S.task = false;
        Serial.println("mdns: the task could not be created");
      } else {
        S.wantScan = true;  // the first scan right away
        Serial.println("mdns: the scan task is running");
      }
    }
    // The periodic scan.
    if (S.task && (uint32_t)(nowMs - S.lastPeriodicMs) >= kScanPeriodMs) {
      S.lastPeriodicMs = nowMs;
      S.wantScan = true;
    }
  } else {
    // The setting is off or the link is down: the task ends and the responder stops.
    if (S.task) {
      S.stop = true;
    } else if (S.responder) {
      MDNS.end();
      S.responder = false;
    }
    S.startMs = 0;
    S.lastPeriodicMs = 0;
  }
}

bool enabled() {
  if (!gEnabledLoaded) {
    gEnabledLoaded = true;
    gEnabled = nvsGetEnabled();
  }
  return gEnabled;
}

void setEnabled(bool on) {
  gEnabledLoaded = true;
  gEnabled = on;
  nvsSetEnabled(on);
  Serial.printf("mdns: the auto discovery is %s\n", on ? "on" : "off");
}

bool scanNow() {
  if (!S.task) return false;
  S.wantScan = true;
  return true;
}

int count() {
  portENTER_CRITICAL(&sMux);
  int n = S.count;
  portEXIT_CRITICAL(&sMux);
  return n;
}

bool get(int i, Server &out) {
  if (i < 0 || i >= count()) return false;
  portENTER_CRITICAL(&sMux);
  out = S.servers[i];
  portEXIT_CRITICAL(&sMux);
  return true;
}

bool lastError(String &out) {
  portENTER_CRITICAL(&sMux);
  out = S.error;
  portEXIT_CRITICAL(&sMux);
  return out.length() > 0;
}

uint32_t lastScanMs() { return S.lastScanMs; }

}  // namespace Mdns

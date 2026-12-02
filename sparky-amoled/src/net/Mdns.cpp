#include "Mdns.h"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <mdns.h>

#include "Net.h"

namespace Mdns {
namespace {

// The DNS-SD service of the AiLocalVoiceServer: the name and the protocol WITH the
// leading underscore (the API of the ESP-IDF wants them, the Arduino wrapper adds them
// when they are missing).
// The label of a DNS-SD service type can be at most 15 bytes ("ailocalvoice" is 13):
// "ailocalvoiceserver" is 18 and every real publisher (Android NsdManager, zeroconf,
// Avahi) refuses it, so the short name is the one that works.
constexpr const char *kService = "_ailocalvoice";
constexpr const char *kProto = "_tcp";

// How long the browse waits for the answers of the network. The window must be
// LONGER than the period of the announcements of the server (a few seconds): the
// browse only collects the answers that arrive while it is open, so a short
// window would miss the servers whose query cannot be answered (a PC with another
// mDNS responder on the port 5353 takes the multicast queries).
constexpr uint32_t kBrowseTimeoutMs = 10000;

// How long the TXT query waits: it is a unicast query to the server that answered.
constexpr uint32_t kTxtTimeoutMs = 1200;

// The pause between two browses: the list stays fresh and the network is not
// flooded with queries.
constexpr uint32_t kScanPauseMs = 500;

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

// The IPv4 address of an answer, as a string ("" when the answer has no address).
String resultIp(const mdns_result_t *r) {
  for (const mdns_ip_addr_t *a = r->addr; a; a = a->next) {
    if (a->addr.type == MDNS_IP_PROTOCOL_V4) {
      return IPAddress(a->addr.u_addr.ip4.addr).toString();
    }
  }
  return String();
}

// The label of the instance ("NITRO5"), without the domain: the TXT query wants the
// label, not the full name.
String instanceLabel(const char *instanceName) {
  if (!instanceName) return String();
  const char *dot = strchr(instanceName, '.');
  if (!dot) return String(instanceName);
  return String(instanceName, dot - instanceName);
}

// Reads the keys of the TXT that the robot uses.
void applyTxt(const mdns_txt_item_t *items, size_t count, Server &s, String &api) {
  for (size_t i = 0; i < count; i++) {
    const char *key = items[i].key;
    const char *value = items[i].value;
    if (!key || !value) continue;
    Serial.printf("mdns:   '%s' = '%s'\n", key, value);
    if (!strcmp(key, "name")) copyField(s.name, sizeof(s.name), value);
    else if (!strcmp(key, "platform")) copyField(s.platform, sizeof(s.platform), value);
    else if (!strcmp(key, "version")) copyField(s.version, sizeof(s.version), value);
    else if (!strcmp(key, "api")) api = value;
  }
}

// The TXT record of an instance (name, port, ip, version, platform, api).
// The browse of the ESP-IDF attaches to the answer the TXT that comes with the
// announcement: it is used when it is there. If the server did not send it with
// the announcement, the TXT is asked for on its own (a unicast query to the server
// that answered).
void fillTxt(const mdns_result_t *r, Server &s, String &api) {
  const String label = instanceLabel(r->instance_name);
  if (!label.length()) return;

  if (r->txt && r->txt_count) {
    Serial.printf("mdns: the txt of '%s' -> %u item(s) (from the announcement)\n",
                  label.c_str(), (unsigned)r->txt_count);
    applyTxt(r->txt, r->txt_count, s, api);
    return;
  }

  mdns_result_t *txt = nullptr;
  esp_err_t terr = mdns_query_txt(label.c_str(), kService, kProto, kTxtTimeoutMs, &txt);
  Serial.printf("mdns: the txt of '%s' -> %s (%u item(s))\n", label.c_str(), esp_err_to_name(terr),
                txt ? (unsigned)txt->txt_count : 0);
  if (terr != ESP_OK || !txt) {
    return;
  }
  applyTxt(txt->txt, txt->txt_count, s, api);
  mdns_query_results_free(txt);
}

// The scan: it runs in the task, it blocks for up to 3 s.
void runScan() {
  int found = 0;
  Server list[kMaxServers];
  char error[48] = {0};

  mdns_result_t *results = nullptr;
  esp_err_t err = mdns_query_ptr(kService, kProto, kBrowseTimeoutMs, 20, &results);
  int n = 0;
  for (mdns_result_t *r = results; r; r = r->next) n++;
  Serial.printf("mdns: %d server(s) for %s.%s\n", n, kService, kProto);

  for (mdns_result_t *r = results; r && found < kMaxServers; r = r->next) {
    String ip = resultIp(r);
    uint16_t port = r->port;
    if (!ip.length() || port == 0) continue;  // the answer is not resolved yet

    Server s;
    s.port = port;
    copyField(s.ip, sizeof(s.ip), ip);
    copyField(s.host, sizeof(s.host), r->hostname ? r->hostname : "");

    String api;
    fillTxt(r, s, api);

    // The name: the TXT "name" when the server publishes it, else the instance name.
    if (!s.name[0]) copyField(s.name, sizeof(s.name), instanceLabel(r->instance_name));
    if (!s.name[0]) copyField(s.name, sizeof(s.name), s.host);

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
    Serial.printf("mdns:   '%s' %s:%u (%s%s)\n", s.name, s.ip, s.port, s.platform,
                  s.version[0] ? s.version : "");
  }
  if (results) mdns_query_results_free(results);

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
    S.scanning = true;
    runScan();
    S.scanning = false;
    // The browse goes on and on: the servers announce themselves every few
    // seconds and the list stays fresh. Between two browses there is a short
    // pause (and an on-demand scan cuts it short).
    for (uint32_t i = 0; i * 100 < kScanPauseMs; i++) {
      if (S.stop || S.wantScan) break;
      vTaskDelay(pdMS_TO_TICKS(100));
    }
    S.wantScan = false;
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
  } else {
    // The setting is off or the link is down: the task ends and the responder stops.
    if (S.task) {
      S.stop = true;
    } else if (S.responder) {
      MDNS.end();
      S.responder = false;
    }
    S.startMs = 0;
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

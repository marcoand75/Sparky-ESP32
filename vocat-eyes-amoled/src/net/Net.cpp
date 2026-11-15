#include "Net.h"

#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>

#include "../brain/Metrics.h"

namespace Net {
namespace {

// ---- the policy ---------------------------------------------------------------------
// A quick cycle first (so a router that is rebooting comes back in seconds), then longer
// and longer pauses up to five minutes. The device never gives up: after the fast
// attempts the state becomes FAILED for the UI, but a retry is still scheduled at the
// slow interval, so a network that appears later is picked up on its own.
const uint8_t GIVE_UP_AFTER = 8;  // after these, the UI says "failed" and the wait is 5 min
const uint32_t BACKOFF_MS[] = {1500, 3000, 6000, 12000, 30000, 60000, 120000, 300000};
const uint8_t BACKOFF_N = (uint8_t)(sizeof(BACKOFF_MS) / sizeof(BACKOFF_MS[0]));
const uint32_t BACKOFF_MAX_MS = BACKOFF_MS[BACKOFF_N - 1];

// The link is considered up only after it has been stable for a moment: the ESP32
// reports WL_CONNECTED before DHCP has an address, and the web server would answer
// on a link that is not usable yet.
const uint32_t SETTLE_MS = 1500;

struct State {
  NetState state = NetState::IDLE;
  char ssid[33] = {0};
  char pass[65] = {0};
  char ip[20] = {0};
  char reason[40] = {0};
  int8_t rssi = 0;
  uint8_t attempts = 0;
  uint32_t sinceMs = 0;     // when the current state began
  uint32_t nextTryMs = 0;   // when the next join is due (CONNECTING)
  bool started = false;     // WiFi.mode/begin done at least once
  bool settle = false;      // link seen up, waiting for SETTLE_MS
  uint32_t upSinceMs = 0;   // when the link was first seen up

  // scan
  volatile int8_t scanState = 0;  // 0 idle, 1 asked, 2 done
  int scanCount = 0;
  NetAp scanNets[20];

  // the saved list (the connectivity page)
  uint8_t savedN = 0;
  NetSaved saved[NET_MAX];
};

State S;
char gLastIp[20] = {0};

void setState(NetState s, uint32_t now) {
  if (S.state == s) return;
  S.state = s;
  S.sinceMs = now;
  Metrics::log("wifi", "state");
}

const char *stateName(NetState s) {
  switch (s) {
    case NetState::IDLE: return "idle";
    case NetState::SCANNING: return "scanning";
    case NetState::CONNECTING: return "connecting";
    case NetState::CONNECTED: return "connected";
    case NetState::FAILED: return "failed";
  }
  return "?";
}

void stopRadio() {
  WiFi.disconnect(true, false);  // stop the driver, free the buffers
  delay(50);
  WiFi.mode(WIFI_OFF);
  S.started = false;
}

// The reason the router gave, in the words the glass shows.
const char *reasonText(uint8_t r) {
  switch (r) {
    case 201: return "wrong password";       // WIFI_REASON_AUTH_FAIL
    case 202: return "wrong password";       // 4WAY_HANDSHAKE_TIMEOUT
    case 204: return "no network";           // NO_AP_FOUND
    case 205: return "signal too low";       // NO_AP_FOUND_IN_RSSI_THRESHOLD
    case 15:  return "no network";           // NO_AP_FOUND (older ids)
    case 0:   return "";
    default:  return "link error";
  }
}

}  // namespace

// ---- lifecycle ----------------------------------------------------------------------
void begin() {
  Preferences p;
  if (p.begin("wifi", true)) {
    String s = p.getString("ssid", "");
    if (s.length()) {
      strncpy(S.ssid, s.c_str(), sizeof(S.ssid) - 1);
      strncpy(S.pass, p.getString("pass", "").c_str(), sizeof(S.pass) - 1);
    }
    // The saved list: one blob per entry, "ssid\tpass" (the SSID has no tab, so the
    // split is unambiguous). It is the human-editable list of the connectivity page.
    int n = p.getUChar("n", 0);
    if (n > NET_MAX) n = NET_MAX;
    S.savedN = (uint8_t)n;
    for (int i = 0; i < n; i++) {
      String blob = p.getString(("s" + String(i)).c_str(), "");
      int tab = blob.indexOf('\t');
      String ss = tab >= 0 ? blob.substring(0, tab) : blob;
      String pw = tab >= 0 ? blob.substring(tab + 1) : "";
      snprintf(S.saved[i].ssid, sizeof(S.saved[i].ssid), "%.32s", ss.c_str());
      snprintf(S.saved[i].pass, sizeof(S.saved[i].pass), "%.64s", pw.c_str());
    }
    p.end();
  }
  S.state = NetState::IDLE;
  S.started = false;
  S.attempts = 0;
  Serial.printf("net: %s (%u saved)\n", S.ssid[0] ? S.ssid : "no credentials", (unsigned)S.savedN);
}

// The saved list is a small array in RAM, written to NVS as one key per entry: NVS
// has no array type, and a single blob with a separator is cheaper than a JSON array
// on every write (the page saves a password, and flash wears).
static void saveList() {
  Preferences p;
  if (!p.begin("wifi", false)) return;
  p.putUChar("n", S.savedN);
  for (int i = 0; i < S.savedN; i++) {
    String blob = String(S.saved[i].ssid) + "\t" + String(S.saved[i].pass);
    p.putString(("s" + String(i)).c_str(), blob);
  }
  p.end();
}

void saveNetwork(const char *ssid, const char *pass) {
  if (!ssid || !ssid[0]) return;
  int slot = -1;
  for (int i = 0; i < S.savedN; i++)
    if (!strcmp(S.saved[i].ssid, ssid)) {
      slot = i;  // already known: update the password
      break;
    }
  if (slot < 0) {
    if (S.savedN >= NET_MAX) {
      // Full: replace the oldest (the list is short and the user manages it).
      slot = 0;
      memmove(&S.saved[0], &S.saved[1], (NET_MAX - 1) * sizeof(NetSaved));
      S.savedN = NET_MAX - 1;
    }
    slot = S.savedN++;
  }
  snprintf(S.saved[slot].ssid, sizeof(S.saved[slot].ssid), "%.32s", ssid);
  snprintf(S.saved[slot].pass, sizeof(S.saved[slot].pass), "%.64s", pass ? pass : "");
  saveList();
  Serial.printf("net: saved '%s' (%u in the list)\n", ssid, (unsigned)S.savedN);
}

int savedCount() { return S.savedN; }

const NetSaved *savedAt(int i) {
  if (i < 0 || i >= S.savedN) return nullptr;
  return &S.saved[i];
}

void forgetSaved(int i) {
  if (i < 0 || i >= S.savedN) return;
  memmove(&S.saved[i], &S.saved[i + 1], (S.savedN - i - 1) * sizeof(NetSaved));
  S.savedN--;
  saveList();
  Serial.printf("net: forgot entry %d (%u left)\n", i, (unsigned)S.savedN);
}

void setCredentials(const char *ssid, const char *pass) {
  strncpy(S.ssid, ssid, sizeof(S.ssid) - 1);
  strncpy(S.pass, pass, sizeof(S.pass) - 1);
  S.ssid[sizeof(S.ssid) - 1] = 0;
  S.pass[sizeof(S.pass) - 1] = 0;
  // The active network is also the first entry of the list: the page shows it as
  // "in use" without a second concept to keep in sync.
  Preferences p;
  if (p.begin("wifi", false)) {
    p.putString("ssid", S.ssid);
    p.putString("pass", S.pass);
    p.end();
  }
  saveNetwork(ssid, pass);
  // A new network: start over, from the scan, right away.
  S.attempts = 0;
  S.settle = false;
  S.started = false;
  S.nextTryMs = 0;
  setState(NetState::SCANNING, millis());
  Serial.printf("net: joining '%s'\n", S.ssid);
}

void retry() {
  if (!S.ssid[0]) return;
  S.attempts = 0;
  S.settle = false;
  S.started = false;
  S.nextTryMs = 0;
  setState(NetState::SCANNING, millis());
  Serial.println("net: retry");
}

void clearCredentials() {
  Preferences p;
  if (p.begin("wifi", false)) {
    p.remove("ssid");
    p.remove("pass");
    p.end();
  }
  S.ssid[0] = 0;
  S.pass[0] = 0;
  stopRadio();
  S.attempts = 0;
  setState(NetState::IDLE, millis());
}

// ---- the state machine --------------------------------------------------------------
void poll(uint32_t now) {
  // A scan asked by the Wi-Fi setup: it runs here, not on the glass.
  if (S.scanState == 1) {
    S.scanCount = WiFi.scanNetworks(false, true, false, 300);
    if (S.scanCount < 0) S.scanCount = 0;
    int n = S.scanCount > 20 ? 20 : S.scanCount;
    for (int i = 0; i < n; i++) {
      strncpy(S.scanNets[i].ssid, WiFi.SSID(i).c_str(), sizeof(S.scanNets[i].ssid) - 1);
      S.scanNets[i].ssid[sizeof(S.scanNets[i].ssid) - 1] = 0;
      S.scanNets[i].rssi = WiFi.RSSI(i);
      S.scanNets[i].open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
    }
    Serial.printf("net: scan %d networks\n", n);
    // The results are valid only now: the page that polls sees the count and the
    // "done" flag flip together (the scan itself runs blocking here).
    S.scanState = 2;
    // A scan leaves the radio idle: the next poll starts the join.
    S.nextTryMs = 0;
  }

  if (!S.ssid[0]) {
    if (S.state != NetState::IDLE) setState(NetState::IDLE, now);
    return;
  }

  switch (S.state) {
    case NetState::IDLE:
      setState(NetState::SCANNING, now);
      break;

    case NetState::SCANNING:
      S.attempts = 0;
      S.started = false;
      S.nextTryMs = 0;
      setState(NetState::CONNECTING, now);
      break;

    case NetState::CONNECTING: {
      wl_status_t st = WiFi.status();
      if (st == WL_CONNECTED) {
        if (!S.settle) {
          S.settle = true;
          S.upSinceMs = now;
          S.rssi = WiFi.RSSI();
          snprintf(S.ip, sizeof(S.ip), "%s", WiFi.localIP().toString().c_str());
          Serial.printf("net: link up, settling (%s)\n", S.ip);
        } else if (now - S.upSinceMs >= SETTLE_MS) {
          S.settle = false;
          S.attempts = 0;
          snprintf(S.reason, sizeof(S.reason), "%s", "");
          setState(NetState::CONNECTED, now);
          Metrics::log("wifi", "connected");
        }
        break;
      }
      S.settle = false;
      // A join is in progress or has failed: start it when it is due.
      if (!S.started) {
        if (S.nextTryMs && now < S.nextTryMs) break;
        S.attempts++;
        if (S.attempts > GIVE_UP_AFTER && S.state != NetState::FAILED) {
          // Enough: show the failure, but keep the radio and a slow retry. The glass can
          // still open the Wi-Fi setup, and the link comes back by itself if the network
          // does.
          snprintf(S.reason, sizeof(S.reason), "%s", "in attesa");
          S.started = false;
          S.nextTryMs = now + BACKOFF_MAX_MS;
          setState(NetState::FAILED, now);
          Metrics::log("wifi", "slow retry");
          Serial.printf("net: too many attempts, retrying every %u s\n",
                        (unsigned)(BACKOFF_MAX_MS / 1000));
          break;
        }
        Serial.printf("net: join attempt %u (max %u) -> '%s'\n", (unsigned)S.attempts,
                      (unsigned)(GIVE_UP_AFTER + 1), S.ssid);
        WiFi.mode(WIFI_STA);
        WiFi.setSleep(false);
        WiFi.setAutoReconnect(false);  // the retry is ours, with a backoff
        WiFi.setMinSecurity(WIFI_AUTH_WPA_PSK);
        WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
        WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
        WiFi.begin(S.ssid, S.pass);
        S.started = true;
        S.nextTryMs = now + 8000;  // if the join does not settle, start a new one
        break;
      }
      // The join was started: give it time, then start a new one.
      if (now - S.sinceMs > 0 && S.nextTryMs && now >= S.nextTryMs) {
        uint8_t r = WiFi.status() == WL_CONNECT_FAILED ? 201 : 0;
        if (r) snprintf(S.reason, sizeof(S.reason), "%s", reasonText(r));
        WiFi.disconnect(false, false);
        S.started = false;
        // The wait of the attempt that just failed: 1.5 s, 3 s ... up to 5 minutes.
        uint8_t a = S.attempts ? (uint8_t)(S.attempts - 1) : 0;
        uint32_t wait = a < BACKOFF_N ? BACKOFF_MS[a] : BACKOFF_MAX_MS;
        S.nextTryMs = now + wait;
      }
      break;
    }

    case NetState::CONNECTED: {
      if (WiFi.status() == WL_CONNECTED) {
        S.rssi = WiFi.RSSI();
        snprintf(S.ip, sizeof(S.ip), "%s", WiFi.localIP().toString().c_str());
        // A quiet watchdog: the link can drop without a state change.
        if (now - S.sinceMs > 30000 && WiFi.RSSI() == 0) {
          S.settle = false;
          S.attempts = 0;
          S.started = false;
          S.nextTryMs = 0;
          setState(NetState::CONNECTING, now);
        }
      } else {
        // The link is gone: reconnect with a fresh cycle.
        S.settle = false;
        S.attempts = 0;
        S.started = false;
        S.nextTryMs = 0;
        setState(NetState::CONNECTING, now);
        Metrics::log("wifi", "lost");
      }
      break;
    }

    case NetState::FAILED: {
      // The long pause (up to 5 minutes): the radio stays up and a new attempt is made
      // when the timer expires. Before this the state was a dead end.
      if (S.nextTryMs && now >= S.nextTryMs) {
        S.started = false;
        S.nextTryMs = 0;
        setState(NetState::CONNECTING, now);
      }
      break;
    }
  }
}

// ---- accessors ----------------------------------------------------------------------
NetState state() { return S.state; }
bool connected() { return S.state == NetState::CONNECTED; }
const char *ssid() { return S.ssid; }
const char *ip() {
  if (S.state == NetState::CONNECTED) snprintf(S.ip, sizeof(S.ip), "%s", WiFi.localIP().toString().c_str());
  return S.ip;
}
int8_t rssi() { return S.state == NetState::CONNECTED ? S.rssi : 0; }
const char *reason() { return S.reason; }
uint8_t attempts() { return S.attempts; }
uint8_t maxAttempts() { return GIVE_UP_AFTER + 1; }

void requestScan() {
  if (S.scanState == 0) {
    S.scanState = 1;
    S.scanCount = 0;
  } else if (S.scanState == 2) {
    // A second request right after a scan: run it again (the page's "Scansiona").
    S.scanState = 1;
    S.scanCount = 0;
  }
}
int scanResult(NetAp *out, int max) {
  if (S.scanState != 2) return -1;
  int n = S.scanCount > max ? max : S.scanCount;
  for (int i = 0; i < n; i++) out[i] = S.scanNets[i];
  return n;
}

bool scanDone() { return S.scanState == 2; }
bool scanBusy() { return S.scanState == 1; }  // asked and not finished yet: 2 means "done", not busy

}  // namespace Net
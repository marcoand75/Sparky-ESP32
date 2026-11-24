#include "Net.h"

#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>

#include "../brain/Metrics.h"
#include "../app/Config.h"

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
  bool radioOff = false;  // the radio was switched off to save the battery (settings)
  bool settle = false;      // link seen up, waiting for SETTLE_MS
  uint32_t upSinceMs = 0;   // when the link was first seen up

  // scan
  volatile int8_t scanState = 0;  // 0 idle, 1 asked, 2 done
  int scanCount = 0;
  NetAp scanNets[20];

  // The Wi-Fi group (/wifi.json): Net needs the credentials to join a network, so this is
  // the one list that stays in RAM for as long as the network service runs. The working
  // arrays are views of it: there is no second copy.
  NetworkStore wifi;
  SavedNet (&saved)[NET_MAX] = wifi.networks;  // the working view of the list
  uint8_t &savedN = wifi.networkCount;         // ... and of its count
  uint8_t cand = 0;                            // which entry is being tried right now
  Settings *cfg = nullptr;  // the system settings (wifiSleep, applied without a reboot)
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
// The list and "the last one that worked" live in /wifi.json: one small file, written
// only when the list really changes (a volume change must not rewrite it).
static bool saveList() {
  bool ok = Config::saveWifi(S.wifi);
  Serial.printf("net: list saved (%u networks, %s)\n", (unsigned)S.savedN, ok ? "ok" : "FAILED");
  return ok;
}

static void rememberLast(const char *ssid) {
  if (!ssid || !ssid[0]) return;
  snprintf(S.wifi.wifiLast, sizeof(S.wifi.wifiLast), "%s", ssid);
}

static void useCandidate(uint8_t i) {
  if (i >= S.savedN) return;
  S.cand = i;
  snprintf(S.ssid, sizeof(S.ssid), "%s", S.saved[i].ssid);
  snprintf(S.pass, sizeof(S.pass), "%s", S.saved[i].pass);
}

// Two failed joins on one network are enough: try the next one. When the end is
// reached it wraps, so the loop is "any network that answers", not "the first one".
static void hopToNext() {
  if (S.savedN < 2) return;
  useCandidate((uint8_t)((S.cand + 1) % S.savedN));
  Serial.printf("net: next network '%s' (%u/%u)\n", S.ssid, (unsigned)(S.cand + 1), (unsigned)S.savedN);
}

void begin(Settings *cfg) {
  S.cfg = cfg;
  Config::migrateLegacy();  // one-time: the old single config file -> the four JSON files
  Config::loadWifi(S.wifi);
  // Migration from the oldest firmware: the active network was in the NVS "wifi" key and
  // the list in "wifi"/"s0..s7". Those keys are read once and written into /wifi.json.
  if (S.savedN == 0) {
    Preferences p;
    if (p.begin("wifi", true)) {
      String ac = p.getString("ssid", "");
      if (ac.length()) {
        snprintf(S.saved[0].ssid, sizeof(S.saved[0].ssid), "%.32s", ac.c_str());
        snprintf(S.saved[0].pass, sizeof(S.saved[0].pass), "%.64s", p.getString("pass", "").c_str());
        S.savedN = 1;
      }
      int n = p.getUChar("n", 0);
      if (n > NET_MAX) n = NET_MAX;
      for (int i = 0; i < n; i++) {
        String blob = p.getString(("s" + String(i)).c_str(), "");
        int tab = blob.indexOf('\t');
        String ss = tab >= 0 ? blob.substring(0, tab) : blob;
        if (!ss.length()) continue;
        bool dup = false;
        for (int k = 0; k < S.savedN; k++)
          if (!strcmp(S.saved[k].ssid, ss.c_str())) dup = true;
        if (dup || S.savedN >= NET_MAX) continue;
        snprintf(S.saved[S.savedN].ssid, sizeof(S.saved[0].ssid), "%.32s", ss.c_str());
        snprintf(S.saved[S.savedN].pass, sizeof(S.saved[0].pass), "%.64s",
                 tab >= 0 ? blob.substring(tab + 1).c_str() : "");
        S.savedN++;
      }
      p.end();
    }
    if (S.savedN) {
      Serial.printf("net: migrated %u networks from the NVS\n", (unsigned)S.savedN);
      saveList();
    }
  }
  // Start from the one that connected last (the "wifiLast" of /wifi.json), then the
  // others in file order.
  S.cand = 0;
  if (S.wifi.wifiLast[0])
    for (int i = 0; i < S.savedN; i++)
      if (!strcmp(S.saved[i].ssid, S.wifi.wifiLast)) {
        S.cand = (uint8_t)i;
        break;
      }
  if (S.savedN) useCandidate(S.cand);
  S.state = NetState::IDLE;
  S.started = false;
  S.attempts = 0;
  Serial.printf("net: %s (%u networks, first '%s')\n", S.savedN ? S.ssid : "no credentials",
                (unsigned)S.savedN, S.savedN ? S.saved[S.cand].ssid : "");
}

int savedCount() { return S.savedN; }

const NetSaved *savedAt(int i) {
  if (i < 0 || i >= S.savedN) return nullptr;
  return &S.saved[i];
}

int savedIndex(const char *ssid) {
  if (!ssid || !ssid[0]) return -1;
  for (int i = 0; i < S.savedN; i++)
    if (!strcmp(S.saved[i].ssid, ssid)) return i;
  return -1;
}

NetworkForgetResult forgetSaved(const char *ssid) {
  if (!ssid || !ssid[0]) return NetworkForgetResult::Invalid;
  int index = savedIndex(ssid);
  if (index < 0) return NetworkForgetResult::NotFound;

  bool wasCurrent = !strcmp(S.ssid, ssid);
  bool wasLast = !strcmp(S.wifi.wifiLast, ssid);
  memmove(&S.saved[index], &S.saved[index + 1], (S.savedN - index - 1) * sizeof(SavedNet));
  S.savedN--;
  if (S.cand > index) S.cand--;
  if (wasLast) S.wifi.wifiLast[0] = 0;

  bool stored = saveList();
  if (wasCurrent) {
    S.ssid[0] = 0;
    S.pass[0] = 0;
    S.cand = 0;
    stopRadio();
    S.attempts = 0;
    S.settle = false;
    S.started = false;
    S.nextTryMs = 0;
    if (S.savedN) {
      useCandidate(0);
      setState(NetState::SCANNING, millis());
    } else {
      setState(NetState::IDLE, millis());
    }
  } else if (S.savedN && S.cand >= S.savedN) {
    S.cand = S.savedN - 1;
    useCandidate(S.cand);
  }
  Serial.printf("net: forgot '%s' (%u left, %s)\n", ssid, (unsigned)S.savedN,
                stored ? "saved" : "FAILED");
  return stored ? NetworkForgetResult::Removed : NetworkForgetResult::StorageFailed;
}

static NetworkSaveResult upsertNetwork(const char *ssid, const char *pass, bool keepPassword,
                                       const char *oldSsid = nullptr) {
  if (!ssid || !ssid[0] || strlen(ssid) >= sizeof(S.saved[0].ssid) ||
      (pass && strlen(pass) >= sizeof(S.saved[0].pass)))
    return NetworkSaveResult::Invalid;

  int slot = savedIndex(ssid);
  bool created = slot < 0;
  if (oldSsid && oldSsid[0] && strcmp(oldSsid, ssid)) {
    int oldSlot = savedIndex(oldSsid);
    // A rename cannot silently merge two different saved entries.
    if (oldSlot >= 0 && slot >= 0 && slot != oldSlot) return NetworkSaveResult::Invalid;
    if (created && oldSlot >= 0) slot = oldSlot;
  }
  if (slot < 0) {
    if (S.savedN >= NET_MAX) return NetworkSaveResult::Full;
    slot = S.savedN++;
    created = true;
  }
  const bool renamed = oldSsid && oldSsid[0] && strcmp(oldSsid, ssid) && !strcmp(S.saved[slot].ssid, oldSsid);
  snprintf(S.saved[slot].ssid, sizeof(S.saved[slot].ssid), "%s", ssid);
  if (!keepPassword || created)
    snprintf(S.saved[slot].pass, sizeof(S.saved[slot].pass), "%s", pass ? pass : "");
  // If this is the current candidate, the live credentials must follow the saved copy.
  if (!strcmp(S.ssid, ssid) || (renamed && !strcmp(S.ssid, oldSsid))) {
    snprintf(S.ssid, sizeof(S.ssid), "%s", ssid);
    snprintf(S.pass, sizeof(S.pass), "%s", S.saved[slot].pass);
  }
  if (oldSsid && oldSsid[0] && !strcmp(S.wifi.wifiLast, oldSsid))
    snprintf(S.wifi.wifiLast, sizeof(S.wifi.wifiLast), "%s", ssid);
  return created ? NetworkSaveResult::Created : NetworkSaveResult::Updated;
}

NetworkSaveResult saveNetwork(const char *ssid, const char *pass, bool keepPassword,
                              const char *oldSsid) {
  NetworkSaveResult changed = upsertNetwork(ssid, pass, keepPassword, oldSsid);
  if (changed == NetworkSaveResult::Invalid || changed == NetworkSaveResult::Full) return changed;
  bool stored = saveList();
  Serial.printf("net: saved '%s' (%u in the list, %s)\n", ssid, (unsigned)S.savedN,
                stored ? "saved" : "FAILED");
  return stored ? changed : NetworkSaveResult::StorageFailed;
}

void radioOff(const char *why) {
  if (S.radioOff) return;
  if (!S.started) { S.radioOff = true; return; }  // already off (no driver to stop)
  stopRadio();  // disconnect + WIFI_OFF: the buffers go back to the heap
  S.radioOff = true;
  S.settle = false;
  setState(NetState::IDLE, millis());
  Serial.printf("net: radio off (%s), heap %u\n", why ? why : "", (unsigned)ESP.getFreeHeap());
}

void radioOn() {
  if (!S.radioOff) return;
  S.radioOff = false;
  S.started = false;
  S.attempts = 0;
  S.settle = false;
  S.nextTryMs = 0;
  if (S.savedN) useCandidate(S.cand);
  setState(NetState::SCANNING, millis());
  Serial.println("net: radio on, joining again");
}

bool radioOff() { return S.radioOff; }

NetworkSaveResult setCredentials(const char *ssid, const char *pass) {
  // The network the user just chose becomes the "last used": the next boot starts from it.
  // The list order stays stable; wifiLast carries the recency.
  NetworkSaveResult changed = upsertNetwork(ssid, pass, false);
  if (changed == NetworkSaveResult::Invalid || changed == NetworkSaveResult::Full) {
    Serial.printf("net: cannot save '%s'\n", ssid ? ssid : "");
    return changed;
  }
  rememberLast(ssid);
  bool stored = saveList();
  int index = savedIndex(ssid);
  if (index >= 0) useCandidate((uint8_t)index);
  // A new network: start over, from the scan, right away.
  S.attempts = 0;
  S.settle = false;
  S.started = false;
  S.nextTryMs = 0;
  setState(NetState::SCANNING, millis());
  Serial.printf("net: joining '%s'\n", S.ssid);
  return stored ? changed : NetworkSaveResult::StorageFailed;
}

bool connectSaved(const char *ssid) {
  if (!ssid || !ssid[0]) return false;
  const int i = savedIndex(ssid);
  if (i < 0) return false;
  rememberLast(ssid);
  saveList();  // wifiLast travels with the list (/wifi.json)
  useCandidate((uint8_t)i);
  // Start over now, from the scan: the same policy as a new network.
  S.attempts = 0;
  S.settle = false;
  S.started = false;
  S.nextTryMs = 0;
  setState(NetState::SCANNING, millis());
  Serial.printf("net: forced join '%s'\n", S.ssid);
  return true;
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

// Called when the web saved a new configuration: the Wi-Fi group may have changed under
// our feet. The file is read into a temporary store (PSRAM), compared with the live one
// and then freed: nothing restarts unless the list or the last-used network really differs
// (a volume change must not drop the link).
void reloadFromSettings() {
  NetworkStore *fresh = (NetworkStore *)Config::allocStore(sizeof(NetworkStore));
  if (!fresh) {
    Serial.println("net: reload failed (out of memory)");
    return;
  }
  Config::loadWifi(*fresh);
  // The radio preference is a system setting: apply it without waiting for a reboot.
  if (S.started && S.cfg) WiFi.setSleep(S.cfg->wifiSleep);
  uint8_t n = fresh->networkCount > NET_MAX ? NET_MAX : fresh->networkCount;
  bool same = (n == S.savedN);
  for (int i = 0; same && i < n; i++)
    same = !strcmp(S.saved[i].ssid, fresh->networks[i].ssid) && !strcmp(S.saved[i].pass, fresh->networks[i].pass);
  if (!same) {
    S.savedN = 0;
    for (int i = 0; i < n; i++) S.saved[S.savedN++] = fresh->networks[i];
  }
  uint8_t want = 0;
  if (fresh->wifiLast[0])
    for (int i = 0; i < S.savedN; i++)
      if (!strcmp(S.saved[i].ssid, fresh->wifiLast)) {
        want = (uint8_t)i;
        break;
      }
  snprintf(S.wifi.wifiLast, sizeof(S.wifi.wifiLast), "%s", fresh->wifiLast);
  free(fresh);
  uint8_t prevCand = S.cand;
  if (S.savedN) useCandidate(want);
  bool restart = !same || prevCand != S.cand || !S.ssid[0];
  if (!restart) return;
  S.attempts = 0;
  S.settle = false;
  S.started = false;
  S.nextTryMs = 0;
  if (S.savedN) {
    setState(NetState::SCANNING, millis());
  } else {
    S.ssid[0] = 0;
    S.pass[0] = 0;
    stopRadio();
    setState(NetState::IDLE, millis());
  }
  Serial.printf("net: config reloaded (%u networks, first '%s')\n", (unsigned)S.savedN, S.ssid);
}

void clearCredentials() {  // Forget everything: the list is part of the settings, so it is the config that is
  // rewritten (an empty "networks" array, no "wifiLast").
  S.savedN = 0;
  S.cand = 0;
  S.savedN = 0;
  S.wifi.wifiLast[0] = 0;
  saveList();
  S.ssid[0] = 0;
  S.pass[0] = 0;
  stopRadio();
  S.attempts = 0;
  setState(NetState::IDLE, millis());
}

// ---- the state machine --------------------------------------------------------------
void poll(uint32_t now) {
  // The radio is off (the Wi-Fi timeout): the state machine is suspended, no join
  // attempts and no backoff until radioOn() brings it back.
  if (S.radioOff) return;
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
    // The results are copied into S.scanNets: the driver's copy is the big one (up to
    // tens of KB with many APs) and nothing else needs it.
    WiFi.scanDelete();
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
          // This is the network that worked: the next boot starts from it.
          rememberLast(S.ssid);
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
        // The setting: true = modem sleep (less current, a little more latency). It has
        // to be set after WiFi.mode(), or the call is ignored.
        WiFi.setSleep(S.cfg ? S.cfg->wifiSleep : false);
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
        // Every WiFi.begin() runs a scan; its results stay in the driver until deleted.
        // With a dozen APs around that is tens of KB of internal RAM, and the robot only
        // has ~160 KB: free them after each attempt.
        WiFi.scanDelete();
        S.started = false;
        // The wait of the attempt that just failed: 1.5 s, 3 s ... up to 5 minutes.
        uint8_t a = S.attempts ? (uint8_t)(S.attempts - 1) : 0;
        uint32_t wait = a < BACKOFF_N ? BACKOFF_MS[a] : BACKOFF_MAX_MS;
        // More than one network configured: two failed joins on this SSID are enough to
        // move to the next one, and when the list ends it wraps. The loop ends as soon
        // as one network answers — "the first available", not "the first in the file".
        if (S.savedN > 1 && S.attempts >= 2) {
          hopToNext();
          wait = 1500;
        }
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
// The network, as a state machine.
//
// WHY THIS EXISTS
// The Wi-Fi used to live inside GeminiLive: the task of the AI transport was also the
// network manager, so the network only existed if the assistant was compiled in, and
// a failing link retried forever with a fixed 6 s period (the radio never stopped).
//
// Now the network is a service of its own, with one owner:
//
//   IDLE        no credentials: nothing to join (the badge says "searching")
//   SCANNING    looking for the configured network
//   CONNECTING  a join is in progress (with a bounded number of attempts)
//   CONNECTED   the link is up (the web server and every app are reachable)
//   FAILED      the attempts are exhausted: the radio stops until the user asks again
//
// The retry policy is the one the user asked for: a "reasonable" number of attempts
// with an exponential backoff, then it stops. Nothing is retried forever.
#ifndef NET_NET_H
#define NET_NET_H

#include <stdint.h>

#include "../ui/Settings.h"  // SavedNet, NET_MAX: the network list lives in the config

// The four states the badge can show, plus the transient ones.
enum class NetState : uint8_t {
  IDLE = 0,      // no credentials configured
  SCANNING,      // searching for the network
  CONNECTING,    // join in progress
  CONNECTED,     // link up
  FAILED         // gave up (the user has to ask again)
};

// One network seen by a scan (kept here so the Wi-Fi setup and the badge agree).
struct NetAp {
  char ssid[33];
  int8_t rssi;
  bool open;
};

// One entry of the saved list: the SSID and its password. The password stays on the
// device and is never returned by the web API.
typedef SavedNet NetSaved;

enum class NetworkSaveResult : uint8_t {
  Created,
  Updated,
  Invalid,
  Full,
  StorageFailed,
};

enum class NetworkForgetResult : uint8_t {
  Removed,
  NotFound,
  Invalid,
  StorageFailed,
};

namespace Net {

// Reads the network list from `cfg` (the one Settings instance of the firmware) and
// starts the state machine. A robot coming from the previous firmware, whose
// credentials were in the "wifi" NVS key, is migrated once (the list is written back to
// the config). Without any network it stays IDLE and the badge shows "searching".
void begin(Settings *cfg = nullptr);
// Drives the state machine: call it from the loop, it never blocks.
void poll(uint32_t nowMs);

// New credentials (the Wi-Fi setup on the glass, or the web): saved, and the machine
// restarts from SCANNING right away.
NetworkSaveResult setCredentials(const char *ssid, const char *pass);
// Joins a network that is already in the saved list, with the password the device keeps
// (the web sends only the SSID: a password never leaves the robot). This is the
// "Connetti" of the saved list; the choice becomes wifiLast, so a reboot keeps it.
bool connectSaved(const char *ssid);
// After a FAILED: clears the failure and tries again now (the user asked for it).
void retry();
// The radio can be switched off to save the battery (the Wi-Fi timeout of the
// settings, counted from the screen going dark). While it is off the state machine
// is suspended: no join attempts, no backoff. radioOn() restarts from the scan.
void radioOff(const char *why);
void radioOn();
bool radioOff();  // is the radio off right now?
// The configuration was edited (web config editor): adopt the new network list and the
// new "wifiLast"; if anything changed the state machine starts over from that one.
void reloadFromSettings();
// Forgets the network and goes back to IDLE (the badge says "searching").
void clearCredentials();

// ---- state ---------------------------------------------------------------------
NetState state();
bool connected();          // state() == CONNECTED
const char *ssid();
const char *ip();          // "" when not connected
int8_t rssi();             // 0 when not connected
const char *reason();      // why it failed ("" when it did not)
uint8_t attempts();        // how many joins were tried in this cycle
uint8_t maxAttempts();     // the cap of the current cycle

// ---- scan ----------------------------------------------------------------------
void requestScan();                        // ask for a scan (runs in the net task)
int scanResult(NetAp *out, int max);       // -1 while running, then the count
bool scanDone();                           // the last scan is complete (the page polls this)
bool scanBusy();                           // a scan is running (the radio is busy)

// ---- the saved list (the connectivity page) ----------------------------------------
// The list order is stable. "wifiLast" carries the preferred network, while "active"
// in the web API means the SSID currently used by the state machine.
NetworkSaveResult saveNetwork(const char *ssid, const char *pass, bool keepPassword = false,
                              const char *oldSsid = nullptr);
int savedCount();
const NetSaved *savedAt(int i);
int savedIndex(const char *ssid);
NetworkForgetResult forgetSaved(const char *ssid);

}  // namespace Net

#endif
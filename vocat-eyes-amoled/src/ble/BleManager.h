// Bluetooth Low Energy: a peripheral, isolated from the rest of the firmware.
//
// WHY THIS MODULE EXISTS
// The robot is an instrument: a phone or a PC should be able to connect, read its
// state and drive a few things without going through the Wi-Fi. BLE is the natural
// door for that, and it must be optional: the internal RAM of this board is tight
// (see the notes on the framebuffer), so the stack is initialized only when the user
// asks for it, and released when he turns it off.
//
// WHAT IT EXPOSES
//   Name:        Waveshare-S3-BLE
//   Service:     0000FFE0-0000-1000-8000-00805F9B34FB
//   Char:        0000FFE1-0000-1000-8000-00805F9B34FB  (read / write / notify)
//   Write:       the payload is pushed into a ring (the BLE stack owns the callback:
//                it must not be blocked by the loop, and it must not allocate)
//   Notify:      the loop calls poll(); anything queued there goes out to the
//                subscribed clients without blocking.
//
// NON-BLOCKING CONTRACT
//   - the BLE callbacks (onConnect/onDisconnect/onWrite) only flip flags and fill a
//     ring: no Serial, no allocation, no delay (the NimBLE host calls them from the
//     NimBLE task, and a delay there is a stack overflow or a watchdog);
//   - scan and connect are done from a *task of ours* (a 6 KB stack): they block for
//   2-5 s and the loop must not be the one to wait;
//   - the loop only polls (poll()) and reads the results (scanResult()).
#ifndef BLE_BLEMANAGER_H
#define BLE_BLEMANAGER_H

#include <stdint.h>

#include "../core/Canvas.h"

namespace Ble {

// The scan is a snapshot: the results are copied out, so the phone's list survives
// the end of the scan and the loop can draw it a frame at a time.
struct ScanResult {
  char name[32];   // the advertised name (or "?" when it has none)
  char addr[18];   // "AA:BB:CC:DD:EE:FF"
  int8_t rssi;
  uint16_t uuid;   // the first 16-bit service UUID advertised, 0 when none
  bool connectable;  // it accepts a connection (beacons only advertise)
  uint8_t addrType;  // the address type: the inspector must connect with THIS one
};

enum class State : uint8_t {
  OFF = 0,       // the stack is not initialized (nothing in RAM)
  IDLE,          // initialized, not advertising
  ADVERTISING,   // advertising: a phone can see it
  CONNECTED,     // a client is connected
  FAILED         // init failed (no RAM / no controller)
};

// ---- lifecycle ---------------------------------------------------------------------
// Initializes the stack and starts advertising. Called after the display buffer is in
// PSRAM (the TLS/controller needs internal RAM and must not compete with the LCD).
// Returns false when there is not enough contiguous internal heap.
bool begin();
// Stops advertising and releases the stack (NimBLE deinit): the RAM goes back.
// Returns false when the stack could NOT be released: a scan is running (its task is
// inside NimBLE: releasing the stack under it would crash) or the stack was not up.
bool end();
bool started();

// The loop's half of the module: it restarts the advertising when a client disconnects
// (the callback only asks for it: a NimBLE call from inside a NimBLE callback would
// deadlock) and it puts the radio back on the air if the stack is up but idle.
void poll();

// Starts/stops advertising without touching the initialized stack.
bool startAdvertising();
bool stopAdvertising();

// ---- state -------------------------------------------------------------------------
State state();
const char *stateName();
bool connected();
const char *address();      // the BLE MAC, as text ("AA:BB:CC:DD:EE:FF")
uint32_t heapBeforeInit();  // free internal heap just before begin(), 0 when never
uint32_t heapAfterInit();   // free internal heap just after begin(), 0 when never

// ---- the custom characteristic ------------------------------------------------------
// Queues a string to be written to the FFE1 characteristic (the BLE stack sends it in
// the NimBLE task: the payload is copied into the ring first).
void notify(const char *text);
// Takes one payload written by a client (null when the ring is empty). The caller owns
// the returned buffer (allocated with ps_malloc, free() it).
char *takeWrite();

// ---- scan ---------------------------------------------------------------------------
// Starts a scan of `durationMs` (1000..10000) in the BLE task. The results are copied
// into `out` (up to `max`); returns how many, or -1 while the scan is running.
bool scanStart(uint32_t durationMs = 5000);
bool scanBusy();
int scanResults(ScanResult *out, int max);
// The number of devices seen since the last scanStart().
int scanCount();

// ---- central (connect and inspect a device) -----------------------------------------
// Connects to `addr` and lists its services/characteristics. Runs in the BLE task:
// it blocks (up to 8 s) and the caller is not the loop. `out` is a JSON-ish text with
// one service per line ("uuid  handle  props"); returns "" on failure.
// The result is copied: the caller must free() it.
char *inspect(const char *addr, uint32_t timeoutMs = 12000);
// Disconnects (if connected) and stops the client.
void disconnect();

}  // namespace Ble

#endif
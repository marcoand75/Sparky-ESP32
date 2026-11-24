#include "BleManager.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../brain/Metrics.h"

namespace Ble {
namespace {

// ---- what the module exposes -------------------------------------------------------
const char *const kName = "Waveshare-S3-BLE";
const char *const kSvcUuid = "0000FFE0-0000-1000-8000-00805F9B34FB";
const char *const kChrUuid = "0000FFE1-0000-1000-8000-00805F9B34FB";

// The write ring: the BLE callback fills it, the loop drains it. Sized for a few
// commands: the callback must never block and the payload is small (a chat line).
const int WR_N = 8;
const size_t WR_SZ = 512;
struct Wr {
  char b[WR_N][WR_SZ];
  uint16_t n[WR_N];
  volatile uint8_t head = 0, tail = 0;
};
Wr gWr;

State gState = State::OFF;
bool gStarted = false;
uint32_t gHeapBefore = 0, gHeapAfter = 0;
char gAddr[18] = {0};
volatile bool gConnected = false;
volatile bool gAdvRestart = false;  // the disconnect callback only asks for it

NimBLEServer *gServer = nullptr;
NimBLECharacteristic *gChr = nullptr;
NimBLEAdvertising *gAdv = nullptr;

// ---- the scan ------------------------------------------------------------------------
const int SCAN_MAX = 20;
ScanResult gScan[SCAN_MAX];
int gScanN = 0;
volatile bool gScanBusy = false;
volatile uint32_t gScanMs = 3000;  // how long the blocking scan runs
TaskHandle_t gScanTask = nullptr;

// ---- the central (inspect) -------------------------------------------------------------
volatile bool gInspectBusy = false;
TaskHandle_t gInspectTask = nullptr;

// The BLE callbacks run in the NimBLE task: no Serial, no allocation, no delay.
class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *s, NimBLEConnInfo &) override {
    gConnected = true;
    gState = State::CONNECTED;
    // The loop restarts the advertising when the client leaves: doing it here would
    // be a NimBLE API call from inside a NimBLE callback (a deadlock).
    if (s) s->stopAdvertising();
    Metrics::log("ble", "connected");
  }
  void onDisconnect(NimBLEServer *s, NimBLEConnInfo &, int) override {
    gConnected = false;
    gAdvRestart = true;
    if (gState == State::CONNECTED) gState = State::ADVERTISING;
    Metrics::log("ble", "disconnected");
    (void)s;
  }
};

class ChrCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &) override {
    // Copy out and return: the NimBLE stack must not be blocked here.
    std::string v = c->getValue();
    if (v.empty()) return;
    uint8_t h = gWr.head;
    uint8_t next = (uint8_t)((h + 1) % WR_N);
    if (next == gWr.tail) return;  // full: drop the oldest policy would need a lock
    size_t n = v.size() < WR_SZ - 1 ? v.size() : WR_SZ - 1;
    memcpy(gWr.b[h], v.data(), n);
    gWr.b[h][n] = 0;
    gWr.n[h] = (uint16_t)n;
    gWr.head = next;
  }
  void onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &, uint16_t) override {}
};

ServerCallbacks gServerCb;
ChrCallbacks gChrCb;

// ---- the scan task --------------------------------------------------------------------
// Names read from the GATT (the GAP Device Name) during an inspect. A scan rebuilds the
// list, so without this the "?" would come back after every scan for the same device.
struct NamedDev {
  char addr[18];
  char name[32];
};
NamedDev gNames[8];
int gNamesN = 0;

void rememberName(const char *addr, const char *name) {
  if (!addr || !addr[0] || !name || !name[0]) return;
  for (int i = 0; i < gNamesN; i++) {
    if (!strcmp(gNames[i].addr, addr)) {
      snprintf(gNames[i].name, sizeof(gNames[i].name), "%.31s", name);
      return;
    }
  }
  if (gNamesN >= 8) return;
  snprintf(gNames[gNamesN].addr, sizeof(gNames[gNamesN].addr), "%s", addr);
  snprintf(gNames[gNamesN].name, sizeof(gNames[gNamesN].name), "%.31s", name);
  gNamesN++;
}

void scanTask(void *) {
  NimBLEScan *scan = NimBLEDevice::getScan();
  gScanN = 0;
  // getResults(duration) starts a scan and waits for it: the plain getResults() only
  // returns what a previous scan left behind (nothing), which is why the list was always
  // empty while the task reported "scan done, 0 devices".
  NimBLEScanResults res = scan->getResults(gScanMs);
  int n = res.getCount();
  int c = 0;
  for (int i = 0; i < n && c < SCAN_MAX; i++) {
    const NimBLEAdvertisedDevice *d = res.getDevice(i);
    if (!d) continue;
    ScanResult &r = gScan[c];
    r.name[0] = 0;
    r.addr[0] = 0;
    r.rssi = d->getRSSI();
    r.uuid = 0;
    // 0x00 (ADV_IND) and 0x01 (ADV_DIRECT_IND) connect; 0x02 (SCAN_IND) and 0x03
    // (NONCONN_IND) only advertise (beacons): connecting to them always fails.
    r.connectable = d->getAdvType() <= 0x01;
    r.addrType = d->getAddressType();
    std::string nm = d->getName();
    snprintf(r.name, sizeof(r.name), "%.31s", nm.empty() ? "?" : nm.c_str());
    snprintf(r.addr, sizeof(r.addr), "%s", d->getAddress().toString().c_str());
    if (!strcmp(r.name, "?")) {
      // No name in the advertising data: use the one read from the GATT in a previous
      // inspection (same device, same address).
      for (int i = 0; i < gNamesN; i++) {
        if (!strcmp(gNames[i].addr, r.addr)) {
          snprintf(r.name, sizeof(r.name), "%.31s", gNames[i].name);
          break;
        }
      }
    }
    if (d->getServiceUUIDCount() > 0) {
      // The 16-bit UUID is the first four hex digits of the full one
      // ("0000FFE0-..."): the API exposes the UUID, not the handle, so parse it.
      std::string u = d->getServiceUUID(0).toString();
      if (u.size() >= 8 && u[0] == '0' && u[1] == '0' && u[2] == '0' && u[3] == '0')
        r.uuid = (uint16_t)strtol(u.substr(4, 4).c_str(), nullptr, 16);
    }
    c++;
  }
  gScanN = c;
  gScanBusy = false;
  gScanTask = nullptr;
  Serial.printf("ble: scan done, %d devices\n", c);
  vTaskDelete(nullptr);
}

// ---- the inspect task ------------------------------------------------------------------
char *gInspectResult = nullptr;

// The alert shows the list as text: the 16-bit UUIDs are the standard services, and the
// name makes them readable ("0x180f (Battery)" instead of "0x180f").
const char *uuidName(const char *u) {
  if (!u) return "";
  if (!strcasecmp(u, "0x1800")) return " (Generic Access)";
  if (!strcasecmp(u, "0x1801")) return " (Generic Attribute)";
  if (!strcasecmp(u, "0x1805")) return " (Current Time)";
  if (!strcasecmp(u, "0x1809")) return " (Health Thermometer)";
  if (!strcasecmp(u, "0x180a")) return " (Device Info)";
  if (!strcasecmp(u, "0x180f")) return " (Battery)";
  if (!strcasecmp(u, "0x1816")) return " (Cycling Speed)";
  if (!strcasecmp(u, "0x1818")) return " (Cycling Power)";
  if (!strcasecmp(u, "0x1848")) return " (Weight Scale)";
  if (!strcasecmp(u, "0x184d")) return " (Glucose)";
  return "";
}

void inspectTask(void *arg) {
  char *addr = (char *)arg;
  char *out = nullptr;
  NimBLEClient *client = NimBLEDevice::createClient();
  if (!client) {
    out = strdup("nessun client BLE");
  } else {
    // The NimBLE default connection timeout is ~30 s: the web handler would give up long
    // before ("timeout") and the task would keep waiting for a device that is not there.
    // 6 s is enough for a real peripheral and keeps the answer inside the caller's budget.
    client->setConnectTimeout(6000);
    // The address comes from the scan as text; NimBLEAddress wants a std::string, and the
    // TYPE matters: connecting to a random (private/static) address as if it were public
    // always fails, which is why every inspect answered "connect failed" for the devices
    // found by the scan. The top two bits of the first octet tell the type: 0b00 = public,
    // 0b11 = static random, 0b01 = resolvable private (still a random address).
    // The scan stored the address type: connect with THAT one. A random address connected
    // as public always fails (that was the "connessione non riuscita" for every device).
    // If the address is not in the scan (typed by hand), the top bits of the first octet
    // tell the type: 0b00 = public, otherwise random.
    uint8_t type = 0;
    bool known = false;
    for (int i = 0; i < SCAN_MAX; i++) {
      if (gScan[i].addr[0] && !strcmp(gScan[i].addr, addr)) {
        type = gScan[i].addrType;
        known = true;
        break;
      }
    }
  if (!known) {
    uint8_t hi = (uint8_t)strtoul(addr, nullptr, 16);
    type = ((hi & 0xC0u) == 0x00) ? BLE_ADDR_PUBLIC : BLE_ADDR_RANDOM;
  }
  NimBLEAddress peer(std::string(addr), type);
    if (!client->connect(peer, true, false, true)) {
      out = strdup("connessione non riuscita");
    } else {
      // Many devices leave the name out of the advertising data (the scan shows "?"):
      // the GAP "Device Name" (0x2A00) is the name the device reports about itself.
      std::string selfName;
      NimBLEAttValue nv = client->getValue(NimBLEUUID("1800"), NimBLEUUID("2a00"));
      if (nv.length() > 0 && nv.length() < 32) selfName.assign((const char *)nv.data(), nv.length());
      // Build the list by hand: the answer is read on the glass too, and a plain text
      // list is enough for both.
      std::string txt;
      auto svcs = client->getServices(true);
      if (svcs.empty()) txt = "nessun servizio\n";
      for (auto *s : svcs) {
        if (!s) continue;
        char line[160];
        std::string su = s->getUUID().toString();
        snprintf(line, sizeof(line), "%s%s  h=%u\n", su.c_str(), uuidName(su.c_str()),
                 (unsigned)s->getHandle());
        txt += line;
        auto chars = s->getCharacteristics();
        for (auto *c : chars) {
          if (!c) continue;
          // The remote characteristic exposes the properties as predicates, not as a
          // mask: build the mask for the printout.
          uint16_t props = 0;
          if (c->canRead()) props |= 0x02;
          if (c->canWrite()) props |= 0x08;
          if (c->canWriteNoResponse()) props |= 0x04;
          if (c->canNotify()) props |= 0x10;
          if (c->canIndicate()) props |= 0x20;
          char cl[200];
          snprintf(cl, sizeof(cl), "    %s  h=%u  props=0x%02x\n", c->getUUID().toString().c_str(),
                   (unsigned)c->getHandle(), (unsigned)props);
          txt += cl;
        }
      }
      if (!selfName.empty()) {
        rememberName(addr, selfName.c_str());
        // Remember it in the scan list: the page shows the real name (instead of "?")
        // until the next scan replaces the results.
        for (int i = 0; i < SCAN_MAX; i++) {
          if (gScan[i].addr[0] && !strcmp(gScan[i].addr, addr)) {
            snprintf(gScan[i].name, sizeof(gScan[i].name), "%.31s", selfName.c_str());
            break;
          }
        }
        txt = "nome: " + selfName + "\n" + txt;
      }
      out = strdup(txt.c_str());
      NimBLEDevice::deleteClient(client);
    }
  }
  gInspectResult = out;
  gInspectBusy = false;
  gInspectTask = nullptr;
  free(addr);
  vTaskDelete(nullptr);
}

}  // namespace

// ---- lifecycle -----------------------------------------------------------------------
bool begin() {
  if (gStarted) return gState != State::FAILED;
  gHeapBefore = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  // NimBLE needs one CONTIGUOUS block for the controller and the host, and it takes
  // ~64 KB of internal RAM. The stack is started at boot, BEFORE WiFi and the web
  // server, so the guard looks at the heap as it is before the radios: the web server
  // needs ~16 KB more and the WiFi stack ~44 KB, and a web server next to BLE left
  // 1 KB free (the device aborted with "allocate_dma_buf: not enough mem").
  //
  // The rule: start only if, after BLE, there is still enough ROOM for WiFi + the web
  // server + the MP3 decoder task (8 KB of stack). That means a big free heap AND a
  // big contiguous block. Below the limits BLE is skipped and the device keeps the
  // web server, the music and the news.
  const uint32_t kMinFree = 90000;    // BLE (64) + WiFi (44) + web (16) + margin
  const uint32_t kMinLargest = 32000;  // NimBLE's biggest single chunk (measured)
  uint32_t largest = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  Serial.printf("ble: init (free internal heap %u, largest %u)\n", (unsigned)gHeapBefore, (unsigned)largest);
  if (gHeapBefore < kMinFree || largest < kMinLargest) {
    Serial.printf("ble: not enough internal heap (%u free, %u largest; need %u/%u), skipped\n",
                  (unsigned)gHeapBefore, (unsigned)largest, (unsigned)kMinFree, (unsigned)kMinLargest);
    // Nothing was started: the radio is simply OFF (FAILED is for a real init error), so
    // the page shows "Attiva BLE" and not "Disattiva".
    gState = State::OFF;
    gHeapAfter = gHeapBefore;
    return false;
  }
  NimBLEDevice::init(kName);
  NimBLEDevice::setMTU(185);  // the config allows 256; 185 is the usual negotiated value
  gServer = NimBLEDevice::createServer();
  if (!gServer) {
    Serial.println("ble: no server");
    NimBLEDevice::deinit(false);  // give the 63 KB back: a failed init must not leave them
    gState = State::FAILED;
    gHeapAfter = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    return false;
  }
  gServer->setCallbacks(&gServerCb);
  gServer->advertiseOnDisconnect(false);  // we restart it from the loop
  NimBLEService *svc = gServer->createService(kSvcUuid);
  if (!svc) {
    Serial.println("ble: no service");
    NimBLEDevice::deinit(false);
    gState = State::FAILED;
    gHeapAfter = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    return false;
  }
  gChr = svc->createCharacteristic(kChrUuid, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE |
                                                NIMBLE_PROPERTY::NOTIFY);
  if (!gChr) {
    Serial.println("ble: no characteristic");
    NimBLEDevice::deinit(false);
    gState = State::FAILED;
    gHeapAfter = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    return false;
  }
  gChr->setCallbacks(&gChrCb);
  NimBLEDevice::startSecurity(0, nullptr);  // no pairing: it is a debug/verification door
  gStarted = true;
  gState = State::IDLE;
  gHeapAfter = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  const char *a = NimBLEDevice::getAddress().toString().c_str();
  snprintf(gAddr, sizeof(gAddr), "%s", a);
  Serial.printf("ble: ready, MAC %s (heap %u -> %u, %ld bytes)\n", gAddr, (unsigned)gHeapBefore, (unsigned)gHeapAfter,
                (long)((int32_t)gHeapAfter - (int32_t)gHeapBefore));
  // The radio goes on the air here, not later: whoever turned the BLE on (the web
  // switch, the app, the boot flag) expects a peripheral that a phone can see. Before
  // this the stack was initialized but never advertised, so "BLE attivo" left the
  // robot invisible.
  startAdvertising();
  return true;
}

bool end() {
  if (!gStarted) return true;
  if (gScanBusy) {
    // The scan task is inside NimBLE right now: releasing the stack under it would
    // leave the task with a freed scan object (the crash shows up as a random
    // exception in the "ble_scan" task). The caller has to wait for the scan.
    Serial.println("ble: scan in corso, la radio resta accesa");
    return false;
  }
  if (gAdv) gAdv->stop();
  // The clients first: a peer connected to a stack that disappears under it is a
  // dead connection (and the phone never sees the disconnection).
  if (gServer) {
    std::vector<uint16_t> peers = gServer->getPeerDevices();
    for (uint16_t h : peers) gServer->disconnect(h);
  }
  // deinit(false): the stack is stopped and the controller is released, but the
  // wrapper's own objects are NOT deleted. With clearAll=true this framework build
  // frees them twice (the wrapper holds static pointers that survive the deinit)
  // and the device reboots with "free() target pointer is outside heap areas".
  // The leak is bounded (a few hundred bytes) and BLE is not restarted in the same
  // session: a reboot reclaims everything.
  NimBLEDevice::deinit(false);
  gStarted = false;
  gServer = nullptr;
  gChr = nullptr;
  gAdv = nullptr;
  gConnected = false;
  gAdvRestart = false;
  gState = State::OFF;
  Serial.printf("ble: stopped (free internal heap %u)\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  return true;
}

// The loop calls it every frame: the radio is put back on the air when a client
// disconnects (the callback cannot do it itself) and when the stack is up but idle
// (the advertising failed once, e.g. the phone was connected).
void poll() {
  if (!gStarted) return;
  if (gAdvRestart) {
    gAdvRestart = false;
    if (!gConnected) startAdvertising();
    return;
  }
  if (gState == State::IDLE && !gConnected) startAdvertising();
}

bool startAdvertising() {
  if (!gStarted || !gServer) return false;
  gAdv = NimBLEDevice::getAdvertising();
  if (!gAdv) return false;
  gAdv->reset();
  gAdv->setName(kName);
  gAdv->addServiceUUID(kSvcUuid);
  gAdv->setAppearance(0x03C0);  // generic tag
  if (!gAdv->start(0)) {
    Serial.println("ble: advertising failed");
    gState = State::FAILED;
    return false;
  }
  gState = gConnected ? State::CONNECTED : State::ADVERTISING;
  Serial.println("ble: advertising started");
  return true;
}

bool stopAdvertising() {
  if (!gAdv) return false;
  bool ok = gAdv->stop();
  if (ok && !gConnected) gState = State::IDLE;
  Serial.println("ble: advertising stopped");
  return ok;
}

// ---- state ------------------------------------------------------------------------------
State state() { return gState; }

const char *stateName() {
  switch (gState) {
    case State::OFF: return "off";
    case State::IDLE: return "idle";
    case State::ADVERTISING: return "advertising";
    case State::CONNECTED: return "connected";
    case State::FAILED: return "failed";
  }
  return "?";
}

bool connected() { return gConnected; }
const char *address() { return gAddr; }
uint32_t heapBeforeInit() { return gHeapBefore; }
uint32_t heapAfterInit() { return gHeapAfter; }
bool started() { return gStarted; }

// ---- the custom characteristic -------------------------------------------------------------
void notify(const char *text) {
  if (!gChr || !gConnected || !text) return;
  size_t n = strlen(text);
  if (n > 240) n = 240;  // one notification, MTU 185: the rest would be fragmented
  gChr->setValue((const uint8_t *)text, n);
  gChr->notify();
}

char *takeWrite() {
  if (gWr.head == gWr.tail) return nullptr;
  uint8_t t = gWr.tail;
  char *out = strdup(gWr.b[t]);
  gWr.n[t] = 0;
  gWr.tail = (uint8_t)((t + 1) % WR_N);
  return out;
}

// ---- scan -----------------------------------------------------------------------------------
bool scanStart(uint32_t durationMs) {
  if (!gStarted) return false;
  if (gScanBusy) return false;
  if (durationMs < 1000) durationMs = 1000;
  if (durationMs > 10000) durationMs = 10000;
  gScanN = 0;
  gScanBusy = true;
  gScanMs = durationMs;
  NimBLEScan *scan = NimBLEDevice::getScan();
  scan->clearResults();
  scan->setActiveScan(true);
  scan->setInterval(160);
  scan->setWindow(160);
  // The scan is blocking in the caller: run it in a task of ours (the loop must not
    // stop for 5 s, and a scan needs the NimBLE host to keep running).
  if (xTaskCreatePinnedToCore(scanTask, "ble_scan", 6144, nullptr, 2, &gScanTask, 0) != pdPASS) {
    gScanTask = nullptr;
    gScanBusy = false;
    Serial.println("ble: scan task create failed");
    return false;
  }
  return true;
}

bool scanBusy() { return gScanBusy; }

int scanResults(ScanResult *out, int max) {
  int n = gScanN < max ? gScanN : max;
  if (out && n > 0) memcpy(out, gScan, n * sizeof(ScanResult));
  return gScanN;
}

int scanCount() { return gScanN; }

// ---- central -------------------------------------------------------------------------------
char *inspect(const char *addr, uint32_t timeoutMs) {
  if (!gStarted || !addr) return nullptr;
  if (gInspectBusy) return strdup("busy");
  if (timeoutMs < 1000) timeoutMs = 1000;
  if (timeoutMs > 15000) timeoutMs = 15000;
  gInspectBusy = true;
  char *a = strdup(addr);
  if (xTaskCreatePinnedToCore(inspectTask, "ble_insp", 8192, a, 2, &gInspectTask, 0) != pdPASS) {
    gInspectTask = nullptr;
    gInspectBusy = false;
    free(a);
    return strdup("task create failed");
  }
  // Wait for the task: the answer is copied out, the caller frees it.
  uint32_t t0 = millis();
  while (gInspectBusy && (uint32_t)(millis() - t0) < timeoutMs + 2000) vTaskDelay(pdMS_TO_TICKS(20));
  // Still busy: the task owns gInspectResult and gInspectBusy. Clearing them here would
  // let a second inspect start while the first one is still discovering (two tasks on the
  // same result), so only report the timeout and let the task finish on its own.
  if (gInspectBusy) return strdup("timeout: nessuna risposta dal dispositivo");
  char *out = gInspectResult ? strdup(gInspectResult) : strdup("nessun risultato");
  free(gInspectResult);
  gInspectResult = nullptr;
  return out;
}

void disconnect() {
  if (!gStarted || !gServer) return;
  // The server knows the connections: it is the only handle the loop has (NimBLE
  // 2.x removed the "client by id" of the older releases).
  std::vector<uint16_t> peers = gServer->getPeerDevices();
  for (uint16_t h : peers) gServer->disconnect(h);
  gConnected = false;
  gAdvRestart = true;
}

}  // namespace Ble
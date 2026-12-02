// The mDNS client: finds the AiLocalVoiceServer (the desktop .NET app or the Android
// app) on the same Wi-Fi network without a hard-coded IP.
//
// The server announces the DNS-SD service _ailocalvoice._tcp with a TXT record
// (name, port, ip, version, platform, api). The firmware browses that service with the
// mDNS support already in the Arduino core (ESPmDNS.h): no extra library.
//
// The label of the service type must be at most 15 bytes (the DNS-SD rule): the
// publisher registers "_ailocalvoice._tcp", not "_ailocalvoiceserver._tcp" (18 bytes,
// refused by every real publisher).
//
// THE TXT RECORD
// The TXT travels in ONE record whose rdata is the sequence of the length-prefixed
// strings "name=...", "port=...", "ip=...", "version=...", "platform=...", "api=..."
// (one string per key, the standard DNS shape: it is what NsdManager and zeroconf
// send). The ESP-IDF parses every string of the record into its own item, so all the
// keys arrive; one record PER key does not work, the first answer wins and the rest
// are dropped. The IP and the port also come from the A and SRV records: the TXT "api"
// is the base URL and it wins when the server announces one.
//
// WHY A TASK OF ITS OWN
// MDNS.queryService() blocks for up to 10 s (it waits for the answers of the network):
// on the main loop it would freeze the glass, the decoder and the web server. The scan
// therefore runs in a task, and everything else only reads the cached list.
//
// WHY THE BROWSE GOES ON AND ON
// The servers announce themselves every few seconds: the browse only keeps the answers
// that arrive while it is open, so a short window would miss the servers whose query
// cannot be answered (a PC with another mDNS responder on the port 5353 takes the
// multicast queries). The browse therefore repeats, with a short pause in between, and
// the window is longer than the period of the announcements. The path that always
// works is the answer of the server to the query (the publisher answers in unicast
// when the QU bit is set); the announcements are the second way in.
//
// WHAT THE DISCOVERY IS FOR
// The auto discovery is a FALLBACK, not a replacement: the configured profiles are used
// when they are there and they answer; the discovered servers take over when they do not
// (the laptop closed, the phone changed IP, the profile was never written).
#ifndef NET_MDNS_H
#define NET_MDNS_H

#include <Arduino.h>

namespace Mdns {

// A server found on the network.
struct Server {
  char name[48] = {0};      // the device name in operation (the TXT "name", else the instance name)
  char host[64] = {0};      // the mDNS host (e.g. "android-xyz.local")
  char ip[16] = {0};        // the IPv4 address of the server
  uint16_t port = 0;        // the HTTP port
  char api[96] = {0};       // the base URL (http://ip:port)
  char platform[16] = {0};  // windows | android
  char version[16] = {0};   // the version of the server
  uint32_t seenMs = 0;      // when it was seen for the last time
};

constexpr int kMaxServers = 4;

// The lifecycle and the continuous scan: call it from the main loop (it never blocks).
void poll(uint32_t nowMs);

// The setting: the auto discovery is on (saved in the NVS, namespace "assist").
bool enabled();
void setEnabled(bool on);

// Asks for a scan right away (the web button). The scan itself runs in the task.
bool scanNow();

// The servers of the last scan.
int count();
bool get(int i, Server &out);

// Why the last scan found nothing ("" when it found something). The text is copied into
// the caller's buffer: the scan task may be writing it.
bool lastError(String &out);

// When the last scan ran (0 = never).
uint32_t lastScanMs();

}  // namespace Mdns

#endif  // NET_MDNS_H

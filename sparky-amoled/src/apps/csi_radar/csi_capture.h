// Wi-Fi CSI capture, lock-free SPSC RingBuffer in internal SRAM, and ICMP ping generator.
#ifndef APPS_CSI_RADAR_CAPTURE_H
#define APPS_CSI_RADAR_CAPTURE_H

#include <Arduino.h>
#include <esp_wifi.h>
#include <stdint.h>

#include "csi_radar_config.h"

namespace CsiRadar {

// Compact CSI sample copied inside the Wi-Fi callback (<50 us).
struct CsiPacket {
  uint32_t tsMs;
  uint8_t nodeId;                       // 0=SOL, 1=P1, 2=PT
  int8_t rssi;
  uint8_t mac[6];
  uint8_t len;                          // Valid bytes (up to 128)
  int8_t raw[kRawSubcarriers * 2];      // I/Q int8 pairs (64 subcarriers * 2)
};

// Scan entry for 2.4 GHz BSSID discovery
struct ScanApInfo {
  char ssid[33];
  char bssid[18];
  int8_t rssi;
  uint8_t channel;
};

class CsiCapture {
 public:
  bool start(const RadarConfig &cfg);
  void stop();
  void updateConfig(const RadarConfig &cfg);

  bool running() const { return running_; }
  // Pop one packet from the lock-free SPSC ring buffer (called by Core 1 DSP task).
  bool pop(CsiPacket &out);

  uint32_t rxCount() const { return rxCount_; }
  uint32_t droppedCount() const { return droppedCount_; }
  uint32_t pingCount() const { return pingCount_; }
  bool hasAnyMac() const;

  // Synchronous quick scan (called from REST endpoint only; pauses promiscuous briefly).
  int scanNetworks(ScanApInfo *out, int maxItems);

 private:
  static void onCsiRx(void *ctx, wifi_csi_info_t *info);
  static void pingTaskEntry(void *arg);
  void handleCsi(wifi_csi_info_t *info);
  void pingLoop();
  void applyFilterMacs(const RadarConfig &cfg);

  static constexpr uint32_t kRingSize = 64;  // Power of 2, ~9.2 KB in internal SRAM
  static constexpr uint32_t kRingMask = kRingSize - 1;

  CsiPacket *ring_ = nullptr;
  volatile uint32_t head_ = 0;  // Written by Core 0 Wi-Fi callback
  volatile uint32_t tail_ = 0;  // Written by Core 1 DSP task

  volatile bool running_ = false;
  volatile bool stopPing_ = false;
  volatile bool secondaryPing_ = false;
  TaskHandle_t pingTask_ = nullptr;

  uint8_t macs_[kNodeCount][6] = {{0}};
  bool macValid_[kNodeCount] = {false};
  uint32_t pingIps_[kNodeCount] = {0};
  uint8_t gwMac_[6] = {0};
  bool gwMacValid_ = false;
  bool lockGatewayMac_ = true;
  bool anyConfiguredMac_ = false;
  uint8_t savedPsMode_ = 0;

  volatile uint32_t rxCount_ = 0;
  volatile uint32_t droppedCount_ = 0;
  volatile uint32_t pingCount_ = 0;
};

}  // namespace CsiRadar

#endif

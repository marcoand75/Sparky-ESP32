#include "csi_capture.h"

#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_wifi.h>
#include <lwip/inet.h>
#include <lwip/inet_chksum.h>
#include <lwip/ip4.h>
#include <lwip/raw.h>
#include <lwip/sockets.h>
#include <string.h>

namespace CsiRadar {

namespace {
CsiCapture *gCaptureInstance = nullptr;

struct IcmpEchoHdr {
  uint8_t type;
  uint8_t code;
  uint16_t chksum;
  uint16_t id;
  uint16_t seq;
  uint32_t payload;
};

bool sendIcmpPing(int sock, uint32_t dstIp, uint16_t seq) {
  if (sock < 0 || dstIp == 0) return false;
  IcmpEchoHdr pkt;
  pkt.type = 8;  // ICMP Echo Request
  pkt.code = 0;
  pkt.chksum = 0;
  pkt.id = htons(0x5244);  // "RD"
  pkt.seq = htons(seq);
  pkt.payload = millis();
  pkt.chksum = inet_chksum(&pkt, sizeof(pkt));

  struct sockaddr_in to;
  memset(&to, 0, sizeof(to));
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = dstIp;
  return sendto(sock, &pkt, sizeof(pkt), MSG_DONTWAIT, (struct sockaddr *)&to, sizeof(to)) > 0;
}

}  // namespace

void CsiCapture::applyFilterMacs(const RadarConfig &cfg) {
  bool any = false;
  for (int i = 0; i < kNodeCount; i++) {
    memcpy(macs_[i], cfg.nodes[i].mac, 6);
    macValid_[i] = cfg.nodes[i].macValid;
    if (cfg.nodes[i].macValid) any = true;
    pingIps_[i] = cfg.nodes[i].pingIp[0] ? inet_addr(cfg.nodes[i].pingIp) : 0;
    if (pingIps_[i] == INADDR_NONE) pingIps_[i] = 0;
  }
  anyConfiguredMac_ = any;
  secondaryPing_ = cfg.secondaryPing;
  lockGatewayMac_ = cfg.lockGatewayMac;
}

bool CsiCapture::hasAnyMac() const { return anyConfiguredMac_; }

void CsiCapture::getDiag(CaptureDiag &out) const {
  out.rawCb = rawCbCount_;
  out.lenDrop = lenDropCount_;
  out.rssiDrop = rssiDropCount_;
  out.macDrop = macDropCount_;
  out.lastRawRssi = lastRawRssi_;
  out.lastRawLen = lastRawLen_;
  memcpy(out.lastRawMac, lastRawMac_, 6);
  memcpy(out.gwMac, gwMac_, 6);
  out.gwMacValid = gwMacValid_;
}

void CsiCapture::updateConfig(const RadarConfig &cfg) { applyFilterMacs(cfg); }

bool CsiCapture::start(const RadarConfig &cfg) {
  if (running_) {
    updateConfig(cfg);
    return true;
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("csi_radar: Wi-Fi not connected, cannot start capture");
    return false;
  }

  // Allocate compact lock-free ring buffer in internal SRAM (4.6 KB).
  if (!ring_) {
    ring_ = (CsiPacket *)heap_caps_calloc(kRingSize, sizeof(CsiPacket),
                                          MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!ring_) {
      Serial.println("csi_radar: SRAM alloc failed for ring buffer");
      return false;
    }
  }
  head_ = 0;
  tail_ = 0;
  rxCount_ = 0;
  droppedCount_ = 0;
  pingCount_ = 0;
  rawCbCount_ = 0;
  lenDropCount_ = 0;
  rssiDropCount_ = 0;
  macDropCount_ = 0;
  lastRawRssi_ = -100;
  lastRawLen_ = 0;
  memset(lastRawMac_, 0, 6);

  applyFilterMacs(cfg);

  // Record connected AP BSSID for automatic fallback when user hasn't configured MACs yet.
  uint8_t *bssid = WiFi.BSSID();
  if (bssid) {
    memcpy(gwMac_, bssid, 6);
    gwMacValid_ = true;
  } else {
    gwMacValid_ = false;
  }

  // Save current Wi-Fi power-save mode and disable it (no DTIM gaps).
  wifi_ps_type_t curPs = WIFI_PS_MIN_MODEM;
  if (esp_wifi_get_ps(&curPs) == ESP_OK) {
    savedPsMode_ = (uint8_t)curPs;
  }
  esp_wifi_set_ps(WIFI_PS_NONE);

  // Configure CSI acquisition (LLTF + HTLTF enabled, no channel smoothing).
  wifi_csi_config_t csiCfg = {};
  csiCfg.lltf_en = true;
  csiCfg.htltf_en = true;
  csiCfg.stbc_htltf2_en = false;
  csiCfg.ltf_merge_en = true;
  csiCfg.channel_filter_en = false;
  csiCfg.manu_scale = false;
  csiCfg.shift = 0;
  csiCfg.dump_ack_en = false;

  // Enable promiscuous mode with DATA | MGMT mask while keeping STA alive.
  wifi_promiscuous_filter_t filt = {};
  filt.filter_mask = WIFI_PROMIS_FILTER_MASK_DATA | WIFI_PROMIS_FILTER_MASK_MGMT;
  esp_wifi_set_promiscuous_filter(&filt);
  esp_wifi_set_promiscuous(true);

  esp_err_t err = esp_wifi_set_csi_config(&csiCfg);
  if (err != ESP_OK) {
    Serial.printf("csi_radar: esp_wifi_set_csi_config failed: %d\n", (int)err);
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_ps((wifi_ps_type_t)savedPsMode_);
    return false;
  }

  gCaptureInstance = this;
  err = esp_wifi_set_csi_rx_cb(&CsiCapture::onCsiRx, this);
  if (err != ESP_OK) {
    Serial.printf("csi_radar: esp_wifi_set_csi_rx_cb failed: %d\n", (int)err);
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_ps((wifi_ps_type_t)savedPsMode_);
    gCaptureInstance = nullptr;
    return false;
  }

  err = esp_wifi_set_csi(true);
  if (err != ESP_OK) {
    Serial.printf("csi_radar: esp_wifi_set_csi(true) failed: %d\n", (int)err);
    esp_wifi_set_csi_rx_cb(nullptr, nullptr);
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_ps((wifi_ps_type_t)savedPsMode_);
    gCaptureInstance = nullptr;
    return false;
  }

  running_ = true;
  scanning_ = false;
  stopPing_ = false;

  // Start ICMP ping generator on Core 0 (50 Hz to gateway + optional secondary nodes).
  BaseType_t ok = xTaskCreatePinnedToCore(&CsiCapture::pingTaskEntry, "csi_ping", 2560,
                                          this, 3, &pingTask_, 0);
  if (ok != pdPASS) {
    pingTask_ = nullptr;
    Serial.println("csi_radar: csi_ping task creation failed (low SRAM)");
  }

  char gwStr[18] = "-";
  if (gwMacValid_) formatMac(gwMac_, gwStr);
  Serial.printf("csi_radar: capture started (ring=%u B SRAM, gwMac=%s, anyMac=%d, heap=%u)\n",
                (unsigned)(kRingSize * sizeof(CsiPacket)), gwStr,
                (int)anyConfiguredMac_, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  return true;
}

void CsiCapture::stop() {
  if (!running_ && !pingTask_ && !ring_) return;
  running_ = false;
  stopPing_ = true;

  esp_wifi_set_csi(false);
  esp_wifi_set_csi_rx_cb(nullptr, nullptr);
  esp_wifi_set_promiscuous(false);
  esp_wifi_set_ps((wifi_ps_type_t)savedPsMode_);
  gCaptureInstance = nullptr;

  if (pingTask_) {
    uint32_t t0 = millis();
    while (pingTask_ && (uint32_t)(millis() - t0) < 500) {
      delay(10);
    }
    if (pingTask_) {
      vTaskDelete(pingTask_);
      pingTask_ = nullptr;
    }
  }

  if (ring_) {
    heap_caps_free(ring_);
    ring_ = nullptr;
  }
  Serial.printf("csi_radar: capture stopped (heap=%u)\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

void CsiCapture::onCsiRx(void *ctx, wifi_csi_info_t *info) {
  CsiCapture *self = static_cast<CsiCapture *>(ctx ? ctx : gCaptureInstance);
  if (self && self->running_ && !self->scanning_ && info) self->handleCsi(info);
}

// Fast path executed on Core 0 inside Wi-Fi driver context (<50 us, zero allocations).
void IRAM_ATTR CsiCapture::handleCsi(wifi_csi_info_t *info) {
  rawCbCount_ = rawCbCount_ + 1;
  lastRawRssi_ = info->rx_ctrl.rssi;
  lastRawLen_ = info->len;
  memcpy(lastRawMac_, info->mac, 6);

  if (!ring_ || !info->buf || info->len < 64) {
    lenDropCount_ = lenDropCount_ + 1;
    return;
  }
  const int8_t rssi = info->rx_ctrl.rssi;
  if (rssi < kMinRssiDbm) {
    rssiDropCount_ = rssiDropCount_ + 1;
    return;
  }

  // Match source MAC against the 3 configured Deco BSSIDs.
  int matched = -1;
  if (anyConfiguredMac_) {
    for (int i = 0; i < kNodeCount; i++) {
      if (macValid_[i] && memcmp(info->mac, macs_[i], 6) == 0) {
        matched = i;
        break;
      }
    }
    if (matched < 0) {
      macDropCount_ = macDropCount_ + 1;
      return;
    }
  } else if (lockGatewayMac_ && gwMacValid_ && memcmp(info->mac, gwMac_, 6) == 0) {
    // Out-of-the-box fallback before user configures the 3 Deco MACs: map connected AP to P1.
    matched = NODE_P1;
  } else {
    macDropCount_ = macDropCount_ + 1;
    return;
  }

  const uint32_t nextHead = (head_ + 1) & kRingMask;
  if (nextHead == tail_) {
    droppedCount_ = droppedCount_ + 1;
    return;
  }

  CsiPacket &slot = ring_[head_];
  slot.tsMs = (uint32_t)(esp_timer_get_time() / 1000ULL);
  slot.nodeId = (uint8_t)matched;
  slot.rssi = rssi;
  memcpy(slot.mac, info->mac, 6);

  uint16_t copyLen = info->len;
  if (copyLen > sizeof(slot.raw)) copyLen = sizeof(slot.raw);
  memcpy(slot.raw, info->buf, copyLen);
  if (info->first_word_invalid && copyLen >= 4) {
    slot.raw[0] = 0;
    slot.raw[1] = 0;
    slot.raw[2] = 0;
    slot.raw[3] = 0;
  }
  slot.len = (uint8_t)copyLen;

  __sync_synchronize();
  head_ = nextHead;
  rxCount_ = rxCount_ + 1;
}

bool CsiCapture::pop(CsiPacket &out) {
  if (!ring_ || tail_ == head_) return false;
  out = ring_[tail_];
  __sync_synchronize();
  tail_ = (tail_ + 1) & kRingMask;
  return true;
}

void CsiCapture::pingTaskEntry(void *arg) {
  CsiCapture *self = static_cast<CsiCapture *>(arg);
  self->pingLoop();
  self->pingTask_ = nullptr;
  vTaskDelete(nullptr);
}

void CsiCapture::pingLoop() {
  int sock = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
  if (sock < 0) {
    Serial.println("csi_radar: RAW ICMP socket unavailable, ping disabled");
    return;
  }
  struct timeval tv;
  tv.tv_sec = 0;
  tv.tv_usec = 50000;
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  uint16_t seq = 1;
  uint32_t lastSecMs = 0;
  uint8_t secIdx = 0;
  uint8_t drainBuf[64];

  while (!stopPing_) {
    if (!scanning_ && WiFi.status() == WL_CONNECTED) {
      uint32_t gwIp = (uint32_t)WiFi.gatewayIP();
      if (gwIp && sendIcmpPing(sock, gwIp, seq++)) {
        pingCount_ = pingCount_ + 1;
      }

      // Optional round-robin secondary pings (20-25 Hz total across auxiliary IPs)
      uint32_t now = millis();
      if (secondaryPing_ && (uint32_t)(now - lastSecMs) >= 40) {
        lastSecMs = now;
        for (int tries = 0; tries < kNodeCount; tries++) {
          uint8_t idx = (secIdx + tries) % kNodeCount;
          if (pingIps_[idx] != 0) {
            sendIcmpPing(sock, pingIps_[idx], seq++);
            pingCount_ = pingCount_ + 1;
            secIdx = (idx + 1) % kNodeCount;
            break;
          }
        }
      }

      // Non-blocking drain of ICMP replies so socket buffer never fills.
      while (recv(sock, drainBuf, sizeof(drainBuf), MSG_DONTWAIT) > 0) {}
    }
    vTaskDelay(pdMS_TO_TICKS(20));  // 50 Hz cadence
  }

  close(sock);
}

int CsiCapture::scanNetworks(ScanApInfo *out, int maxItems) {
  if (!out || maxItems <= 0) return 0;
  bool wasRunning = running_;
  scanning_ = true;
  if (wasRunning) {
    esp_wifi_set_csi(false);
    esp_wifi_set_promiscuous(false);
    delay(20);
  }

  int n = WiFi.scanNetworks(false, true, false, 180);
  int written = 0;
  if (n > 0) {
    for (int i = 0; i < n && written < maxItems; i++) {
      int ch = WiFi.channel(i);
      if (ch < 1 || ch > 14) continue;  // 2.4 GHz only
      strlcpy(out[written].ssid, WiFi.SSID(i).c_str(), sizeof(out[written].ssid));
      uint8_t *b = WiFi.BSSID(i);
      if (b) {
        formatMac(b, out[written].bssid);
      } else {
        out[written].bssid[0] = 0;
      }
      out[written].rssi = (int8_t)WiFi.RSSI(i);
      out[written].channel = (uint8_t)ch;
      written++;
    }
    WiFi.scanDelete();
  }

  if (wasRunning && running_) {
    wifi_promiscuous_filter_t filt = {};
    filt.filter_mask = WIFI_PROMIS_FILTER_MASK_DATA | WIFI_PROMIS_FILTER_MASK_MGMT;
    esp_wifi_set_promiscuous_filter(&filt);
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_csi(true);
  }
  scanning_ = false;
  return written;
}

}  // namespace CsiRadar

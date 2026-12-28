// Multi-floor DSP Engine: per-node AGC normalization, Moving Variance Segmentation (MVS),
// independent 30s baseline calibration, 4th-order Butterworth bandpass + 512-pt FFT breathing,
// and PSRAM CSV history ring buffer.
#ifndef APPS_CSI_RADAR_DSP_H
#define APPS_CSI_RADAR_DSP_H

#include <Arduino.h>
#include <stdint.h>

#include "csi_capture.h"
#include "csi_radar_config.h"

namespace CsiRadar {

struct CsvRecord {
  uint32_t tsMs;
  uint8_t nodeId;
  int8_t rssi;
  float pps;
  float motion;
  uint8_t status;
  uint8_t amps[kUsefulSubcarriers];
};

class CsiDsp {
 public:
  bool start(CsiCapture *capture, const RadarConfig &cfg);
  void stop();
  void updateConfig(const RadarConfig &cfg);

  void startCalibration(uint16_t durationSec = 30);
  void setPaused(bool paused);
  bool paused() const { return paused_; }
  bool calibrating() const { return calibrating_; }

  // Thread-safe copy of the latest state for UI / WebSocket.
  void getSnapshot(RadarSnapshot &out);
  // Copy CSV history rows (oldest first). Returns count copied.
  int copyCsvHistory(CsvRecord *out, int maxRows);

 private:
  static constexpr int kMaxMvsWin = 50;  // ~1 s @ 50 Hz (adaptive for secondary nodes)
  static constexpr int kTopSubcarriers = 15;
  static constexpr int kBreathTopK = 3;

  struct NodeDspState {
    float winBuf[kMaxMvsWin][kUsefulSubcarriers];
    uint16_t winHead = 0;
    uint16_t winCount = 0;

    float lastAmps[kUsefulSubcarriers] = {0};
    uint8_t normAmps[kUsefulSubcarriers] = {0};

    // Per-second PPS tracking
    uint32_t pktTimestamps[64] = {0};
    uint8_t pktTsHead = 0;
    uint8_t pktTsCount = 0;

    // Smoothed metrics
    int8_t rssi = -100;
    float rssiSmooth = -100.0f;
    float pps = 0.0f;
    float variance = 0.0f;
    float baselineVar = 0.008f;     // Independent per-node noise baseline
    float motion = 0.0f;            // 0..100
    ZoneStatus status = ZONE_NO_SIGNAL;
    uint32_t lastRxMs = 0;
    uint32_t quietSinceMs = 0;

    // Calibration accumulators
    double calibSum = 0.0;
    uint32_t calibCount = 0;
  };

  struct Biquad {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0;
    double a1 = 0.0, a2 = 0.0;
    double z1 = 0.0, z2 = 0.0;
    void reset() { z1 = z2 = 0.0; }
    double process(double x) {
      double y = b0 * x + z1;
      z1 = b1 * x - a1 * y + z2;
      z2 = b2 * x - a2 * y;
      return y;
    }
  };

  struct PsramArena {
    NodeDspState nodes[kNodeCount];
    // Breathing buffer @ 20 Hz for all 52 subcarriers (512 * 52 * 4B = 106 KB in PSRAM)
    float breathRing[kBreathFftLen][kUsefulSubcarriers];
    float fftRe[kBreathFftLen];
    float fftIm[kBreathFftLen];
    float hannWin[kBreathFftLen];
    // CSV export ring buffer in PSRAM
    CsvRecord csv[kCsvRingCap];
    // Motion 60s timeline
    float motionHist[kNodeCount][kHistoryLen];
    // Filtered breathing wave display buffer
    float breathWaveHist[96];
    // Scratch arrays (kept in PSRAM to shrink task_csi_dsp internal stack)
    float tmpAmps[kUsefulSubcarriers];
    float tmpMean[kUsefulSubcarriers];
    float tmpVar[kUsefulSubcarriers];
    float tmpSnr[kUsefulSubcarriers];
    int tmpTopIdx[kTopSubcarriers];
  };

  static void dspTaskEntry(void *arg);
  void dspLoop();
  void processPacket(const CsiPacket &pkt);
  void updateNodeMetrics(int id, uint32_t nowMs);
  void initBreathFilters();
  void feedBreathingSample(int nodeId, const float amps[kUsefulSubcarriers], uint32_t nowMs);
  void computeBreathingFft(int nodeId);
  void pushCsvRecord(int nodeId, uint32_t nowMs);

  CsiCapture *capture_ = nullptr;
  PsramArena *arena_ = nullptr;
  SemaphoreHandle_t lock_ = nullptr;
  TaskHandle_t task_ = nullptr;

  volatile bool running_ = false;
  volatile bool stopReq_ = false;
  volatile bool paused_ = false;
  volatile bool calibrating_ = false;
  uint32_t calibStartMs_ = 0;
  uint32_t calibDurMs_ = 30000;
  uint8_t calibProgress_ = 100;

  // Config mirror
  float nodeThresholds_[kNodeCount] = {45.0f, 45.0f, 45.0f};
  float sensMult_ = 1.0f;
  uint8_t breathNodeManual_ = 255;

  // Breathing engine state
  int activeBreathNode_ = NODE_P1;
  uint16_t breathHead_ = 0;
  uint16_t breathCount_ = 0;
  uint32_t lastBreathSampleMs_ = 0;
  uint32_t lastBreathFftMs_ = 0;
  Biquad hp1_, hp2_, lp1_, lp2_;  // Cascaded biquads -> 4th-order bandpass 0.1-0.5 Hz
  float breathBpm_ = 0.0f;
  uint8_t breathConf_ = 0;
  float breathWave_ = 0.0f;
  bool breathReady_ = false;
  float breathQuietSec_ = 0.0f;
  uint8_t breathSpec_[kBreathSpecBins] = {0};
  uint8_t breathWaveIdx_ = 0;

  // History tracking
  uint32_t lastHistMs_ = 0;
  uint8_t histIdx_ = 0;
  uint8_t histCount_ = 0;
  uint32_t lastCsvMs_ = 0;
  uint16_t csvHead_ = 0;
  uint16_t csvCount_ = 0;
};

}  // namespace CsiRadar

#endif

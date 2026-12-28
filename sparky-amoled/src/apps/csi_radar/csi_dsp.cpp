#include "csi_dsp.h"

#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>

namespace CsiRadar {

namespace {

constexpr float kPi = 3.14159265358979323846f;

// Map useful subcarrier index k (0..51) to raw 64-FFT index (drops guard 0..5, 59..63 and DC 32).
inline int usefulToRawIdx(int k) {
  return (k < 26) ? (6 + k) : (33 + (k - 26));
}

// Fast in-place radix-2 Cooley-Tukey FFT (N must be power of 2).
void fftRadix2(float *re, float *im, int n) {
  // Bit-reversal permutation
  int j = 0;
  for (int i = 1; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      float tr = re[i]; re[i] = re[j]; re[j] = tr;
      float ti = im[i]; im[i] = im[j]; im[j] = ti;
    }
  }
  for (int len = 2; len <= n; len <<= 1) {
    float ang = -2.0f * kPi / (float)len;
    float wlenRe = cosf(ang);
    float wlenIm = sinf(ang);
    for (int i = 0; i < n; i += len) {
      float wRe = 1.0f, wIm = 0.0f;
      int half = len >> 1;
      for (int k = 0; k < half; k++) {
        float uRe = re[i + k];
        float uIm = im[i + k];
        float vRe = re[i + k + half] * wRe - im[i + k + half] * wIm;
        float vIm = re[i + k + half] * wIm + im[i + k + half] * wRe;
        re[i + k] = uRe + vRe;
        im[i + k] = uIm + vIm;
        re[i + k + half] = uRe - vRe;
        im[i + k + half] = uIm - vIm;
        float nwRe = wRe * wlenRe - wIm * wlenIm;
        wIm = wRe * wlenIm + wIm * wlenRe;
        wRe = nwRe;
      }
    }
  }
}

// Small insertion sort helper for top-K descending indices
void topKIndices(const float *vals, int count, int *idxOut, int k) {
  for (int i = 0; i < k; i++) idxOut[i] = 0;
  for (int i = 0; i < count; i++) {
    float v = vals[i];
    for (int j = 0; j < k; j++) {
      if (i < k && j == i) {
        idxOut[j] = i;
        break;
      }
      if (v > vals[idxOut[j]] || (i < k && j >= i)) {
        for (int m = k - 1; m > j; m--) idxOut[m] = idxOut[m - 1];
        idxOut[j] = i;
        break;
      }
    }
  }
}

}  // namespace

void CsiDsp::initBreathFilters() {
  // 20 Hz sample rate: bandpass 0.1 Hz .. 0.5 Hz (6 .. 30 BPM)
  // Cascaded 2nd-order Butterworth highpass (0.1 Hz) + lowpass (0.5 Hz) = 4th-order bandpass
  const double fs = 20.0;
  auto makeLowpass = [fs](double fc, double q, Biquad &b) {
    double k = tan(M_PI * fc / fs);
    double norm = 1.0 / (1.0 + k / q + k * k);
    b.b0 = k * k * norm;
    b.b1 = 2.0 * b.b0;
    b.b2 = b.b0;
    b.a1 = 2.0 * (k * k - 1.0) * norm;
    b.a2 = (1.0 - k / q + k * k) * norm;
    b.reset();
  };
  auto makeHighpass = [fs](double fc, double q, Biquad &b) {
    double k = tan(M_PI * fc / fs);
    double norm = 1.0 / (1.0 + k / q + k * k);
    b.b0 = 1.0 * norm;
    b.b1 = -2.0 * b.b0;
    b.b2 = b.b0;
    b.a1 = 2.0 * (k * k - 1.0) * norm;
    b.a2 = (1.0 - k / q + k * k) * norm;
    b.reset();
  };

  makeHighpass(0.10, 0.5411961, hp1_);
  makeHighpass(0.10, 1.3065630, hp2_);
  makeLowpass(0.50, 0.5411961, lp1_);
  makeLowpass(0.50, 1.3065630, lp2_);

  if (arena_) {
    for (int i = 0; i < kBreathFftLen; i++) {
      arena_->hannWin[i] = 0.5f * (1.0f - cosf(2.0f * kPi * (float)i / (float)(kBreathFftLen - 1)));
    }
  }
}

void CsiDsp::updateConfig(const RadarConfig &cfg) {
  if (lock_) xSemaphoreTake(lock_, portMAX_DELAY);
  for (int i = 0; i < kNodeCount; i++) {
    nodeThresholds_[i] = cfg.nodes[i].threshold;
  }
  sensMult_ = sensitivityMultiplier(cfg.sensitivity);
  breathNodeManual_ = cfg.breathNodeManual;
  if (lock_) xSemaphoreGive(lock_);
}

bool CsiDsp::start(CsiCapture *capture, const RadarConfig &cfg) {
  if (running_) {
    updateConfig(cfg);
    return true;
  }
  capture_ = capture;
  if (!lock_) lock_ = xSemaphoreCreateMutex();
  if (!arena_) {
    // Allocate heavy DSP buffers in OPI PSRAM to protect ESP32-S3 internal SRAM.
    arena_ = (PsramArena *)heap_caps_calloc(1, sizeof(PsramArena),
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!arena_) {
      Serial.println("csi_radar: PSRAM alloc failed for DSP arena");
      return false;
    }
  } else {
    memset(arena_, 0, sizeof(PsramArena));
  }

  for (int i = 0; i < kNodeCount; i++) {
    arena_->nodes[i].rssi = -100;
    arena_->nodes[i].rssiSmooth = -100.0f;
    arena_->nodes[i].baselineVar = 0.008f;
    arena_->nodes[i].status = ZONE_NO_SIGNAL;
  }

  initBreathFilters();
  updateConfig(cfg);

  paused_ = false;
  calibrating_ = false;
  calibProgress_ = 100;
  breathHead_ = 0;
  breathCount_ = 0;
  breathBpm_ = 0.0f;
  breathConf_ = 0;
  breathWave_ = 0.0f;
  breathReady_ = false;
  breathQuietSec_ = 0.0f;
  memset(breathSpec_, 0, sizeof(breathSpec_));
  breathWaveIdx_ = 0;
  histIdx_ = 0;
  histCount_ = 0;
  csvHead_ = 0;
  csvCount_ = 0;
  lastHistMs_ = millis();
  lastCsvMs_ = millis();
  lastBreathSampleMs_ = millis();
  lastBreathFftMs_ = millis();

  stopReq_ = false;
  running_ = true;

  BaseType_t ok = xTaskCreatePinnedToCore(&CsiDsp::dspTaskEntry, "task_csi_dsp", 4096,
                                          this, 4, &task_, 1);
  if (ok != pdPASS) {
    task_ = nullptr;
    running_ = false;
    heap_caps_free(arena_);
    arena_ = nullptr;
    Serial.println("csi_radar: task_csi_dsp create failed (low SRAM)");
    return false;
  }
  Serial.printf("csi_radar: DSP started on Core 1 (arena=%u KB PSRAM, heap=%u)\n",
                (unsigned)(sizeof(PsramArena) / 1024),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  return true;
}

void CsiDsp::stop() {
  if (!running_ && !task_) return;
  stopReq_ = true;
  running_ = false;
  if (task_) {
    uint32_t t0 = millis();
    while (task_ && (uint32_t)(millis() - t0) < 600) {
      delay(10);
    }
    if (task_) {
      vTaskDelete(task_);
      task_ = nullptr;
    }
  }
  if (arena_) {
    heap_caps_free(arena_);
    arena_ = nullptr;
  }
  Serial.println("csi_radar: DSP stopped, PSRAM arena released");
}

void CsiDsp::startCalibration(uint16_t durationSec) {
  if (!arena_) return;
  if (durationSec < 5) durationSec = 5;
  if (durationSec > 120) durationSec = 120;
  xSemaphoreTake(lock_, portMAX_DELAY);
  for (int i = 0; i < kNodeCount; i++) {
    arena_->nodes[i].calibSum = 0.0;
    arena_->nodes[i].calibCount = 0;
  }
  calibStartMs_ = millis();
  calibDurMs_ = (uint32_t)durationSec * 1000UL;
  calibProgress_ = 0;
  calibrating_ = true;
  xSemaphoreGive(lock_);
  Serial.printf("csi_radar: calibration started (%us)\n", (unsigned)durationSec);
}

void CsiDsp::setPaused(bool paused) { paused_ = paused; }

void CsiDsp::dspTaskEntry(void *arg) {
  CsiDsp *self = static_cast<CsiDsp *>(arg);
  self->dspLoop();
  self->task_ = nullptr;
  vTaskDelete(nullptr);
}

void CsiDsp::dspLoop() {
  CsiPacket pkt;
  while (!stopReq_) {
    int drained = 0;
    while (capture_ && capture_->pop(pkt) && drained < 32) {
      if (!paused_) {
        processPacket(pkt);
      }
      drained++;
    }

    uint32_t now = millis();
    xSemaphoreTake(lock_, portMAX_DELAY);

    // Update calibration progress
    if (calibrating_) {
      uint32_t elapsed = (uint32_t)(now - calibStartMs_);
      if (elapsed >= calibDurMs_) {
        for (int i = 0; i < kNodeCount; i++) {
          NodeDspState &nd = arena_->nodes[i];
          if (nd.calibCount >= 5) {
            double avg = nd.calibSum / (double)nd.calibCount;
            if (avg < 0.0005) avg = 0.0005;
            nd.baselineVar = (float)avg;
          }
        }
        calibrating_ = false;
        calibProgress_ = 100;
        Serial.printf("csi_radar: calib done baselines=[%.4f, %.4f, %.4f]\n",
                      arena_->nodes[0].baselineVar, arena_->nodes[1].baselineVar,
                      arena_->nodes[2].baselineVar);
      } else {
        calibProgress_ = (uint8_t)((elapsed * 100UL) / calibDurMs_);
      }
    }

    // Update per-node PPS & zone status
    for (int i = 0; i < kNodeCount; i++) {
      updateNodeMetrics(i, now);
    }

    // Choose breathing node (manual or best-RSSI active node)
    int bestNode = -1;
    if (breathNodeManual_ < kNodeCount &&
        arena_->nodes[breathNodeManual_].status != ZONE_NO_SIGNAL) {
      bestNode = breathNodeManual_;
    } else {
      int8_t bestRssi = -127;
      for (int i = 0; i < kNodeCount; i++) {
        if (arena_->nodes[i].status != ZONE_NO_SIGNAL && arena_->nodes[i].rssi > bestRssi) {
          bestRssi = arena_->nodes[i].rssi;
          bestNode = i;
        }
      }
    }
    if (bestNode >= 0 && bestNode != activeBreathNode_) {
      activeBreathNode_ = bestNode;
      breathHead_ = 0;
      breathCount_ = 0;
      hp1_.reset(); hp2_.reset(); lp1_.reset(); lp2_.reset();
    }

    // Feed breathing resampler @ 20 Hz (50 ms)
    if (!paused_ && (uint32_t)(now - lastBreathSampleMs_) >= 50) {
      lastBreathSampleMs_ = now;
      if (activeBreathNode_ >= 0 && activeBreathNode_ < kNodeCount) {
        NodeDspState &bn = arena_->nodes[activeBreathNode_];
        feedBreathingSample(activeBreathNode_, bn.lastAmps, now);
      }
    }

    // Record 1 Hz motion timeline + CSV snapshot
    if (!paused_ && (uint32_t)(now - lastHistMs_) >= 1000) {
      lastHistMs_ = now;
      for (int i = 0; i < kNodeCount; i++) {
        arena_->motionHist[i][histIdx_] = arena_->nodes[i].motion;
      }
      histIdx_ = (histIdx_ + 1) % kHistoryLen;
      if (histCount_ < kHistoryLen) histCount_++;
    }
    if (!paused_ && (uint32_t)(now - lastCsvMs_) >= 500) {
      lastCsvMs_ = now;
      for (int i = 0; i < kNodeCount; i++) {
        if (arena_->nodes[i].status != ZONE_NO_SIGNAL) {
          pushCsvRecord(i, now);
        }
      }
    }

    xSemaphoreGive(lock_);

    // Run FFT outside heavy lock if ready (every 1 s)
    if (!paused_ && breathReady_ && breathCount_ >= 128 &&
        (uint32_t)(now - lastBreathFftMs_) >= 1000) {
      lastBreathFftMs_ = now;
      computeBreathingFft(activeBreathNode_);
    }

    vTaskDelay(pdMS_TO_TICKS(drained > 0 ? 2 : 10));
  }
}

void CsiDsp::processPacket(const CsiPacket &pkt) {
  if (!arena_ || pkt.nodeId >= kNodeCount) return;
  const int id = pkt.nodeId;

  float *amps = arena_->tmpAmps;
  float mean = 0.0f;
  const int availSc = pkt.len / 2;

  for (int k = 0; k < kUsefulSubcarriers; k++) {
    int rawIdx = usefulToRawIdx(k);
    if (rawIdx >= availSc) {
      amps[k] = 0.0f;
      continue;
    }
    float im = (float)pkt.raw[rawIdx * 2];
    float re = (float)pkt.raw[rawIdx * 2 + 1];
    float a = sqrtf(re * re + im * im);
    amps[k] = a;
    mean += a;
  }
  mean /= (float)kUsefulSubcarriers;
  if (mean < 0.001f) return;

  // Per-node AGC normalization: divide each subcarrier by instantaneous mean
  float maxNorm = 0.001f;
  for (int k = 0; k < kUsefulSubcarriers; k++) {
    amps[k] /= mean;
    if (amps[k] > maxNorm) maxNorm = amps[k];
  }

  xSemaphoreTake(lock_, portMAX_DELAY);
  NodeDspState &nd = arena_->nodes[id];

  // Track packet timestamps for accurate PPS
  uint32_t now = millis();
  nd.pktTimestamps[nd.pktTsHead] = now;
  nd.pktTsHead = (nd.pktTsHead + 1) & 63;
  if (nd.pktTsCount < 64) nd.pktTsCount++;
  nd.lastRxMs = now;

  // Smooth RSSI
  if (nd.rssiSmooth <= -99.0f) nd.rssiSmooth = (float)pkt.rssi;
  else nd.rssiSmooth = nd.rssiSmooth * 0.85f + (float)pkt.rssi * 0.15f;
  nd.rssi = (int8_t)lroundf(nd.rssiSmooth);

  // Store normalized amplitudes in MVS sliding window
  memcpy(nd.winBuf[nd.winHead], amps, kUsefulSubcarriers * sizeof(float));
  memcpy(nd.lastAmps, amps, kUsefulSubcarriers * sizeof(float));
  nd.winHead = (nd.winHead + 1) % kMaxMvsWin;
  if (nd.winCount < kMaxMvsWin) nd.winCount++;

  // Map normalized amplitudes to 0..100 uint8 for waterfall/UI
  float scale = 100.0f / maxNorm;
  for (int k = 0; k < kUsefulSubcarriers; k++) {
    int v = (int)lroundf(amps[k] * scale);
    nd.normAmps[k] = (uint8_t)constrain(v, 0, 100);
  }

  // Adaptive MVS window based on real PPS (50 @ >=40Hz, down to 10 @ low PPS)
  int effWin = nd.winCount;
  int targetWin = (int)constrain(lroundf(nd.pps > 5.0f ? nd.pps : 12.0f), 10L, (long)kMaxMvsWin);
  if (effWin > targetWin) effWin = targetWin;

  if (effWin >= 6) {
    float *subMean = arena_->tmpMean;
    float *subVar = arena_->tmpVar;
    float *subSnr = arena_->tmpSnr;
    memset(subMean, 0, kUsefulSubcarriers * sizeof(float));
    memset(subVar, 0, kUsefulSubcarriers * sizeof(float));

    // Pass 1: mean across sliding window
    for (int w = 0; w < effWin; w++) {
      int idx = (nd.winHead + kMaxMvsWin - 1 - w) % kMaxMvsWin;
      for (int k = 0; k < kUsefulSubcarriers; k++) {
        subMean[k] += nd.winBuf[idx][k];
      }
    }
    float invW = 1.0f / (float)effWin;
    for (int k = 0; k < kUsefulSubcarriers; k++) subMean[k] *= invW;

    // Pass 2: variance per subcarrier
    for (int w = 0; w < effWin; w++) {
      int idx = (nd.winHead + kMaxMvsWin - 1 - w) % kMaxMvsWin;
      for (int k = 0; k < kUsefulSubcarriers; k++) {
        float d = nd.winBuf[idx][k] - subMean[k];
        subVar[k] += d * d;
      }
    }
    for (int k = 0; k < kUsefulSubcarriers; k++) {
      subVar[k] *= invW;
      // SNR proxy: signal power relative to variance
      subSnr[k] = (subMean[k] * subMean[k]) / (subVar[k] + 0.0001f);
    }

    // Average variance over top-15 highest-SNR subcarriers
    int *topIdx = arena_->tmpTopIdx;
    topKIndices(subSnr, kUsefulSubcarriers, topIdx, kTopSubcarriers);
    float varSum = 0.0f;
    for (int j = 0; j < kTopSubcarriers; j++) varSum += subVar[topIdx[j]];
    float meanVar = varSum / (float)kTopSubcarriers;
    nd.variance = meanVar;

    if (calibrating_) {
      nd.calibSum += (double)meanVar;
      nd.calibCount++;
    }

    // Normalized Motion Score (0..100) relative to independent per-node baseline
    float base = nd.baselineVar > 0.0005f ? nd.baselineVar : 0.0005f;
    float ratio = (meanVar / base) - 1.0f;
    if (ratio < 0.0f) ratio = 0.0f;
    // Scale: ratio=3.0 -> ~45 (with medium sensitivity), capped at 100
    float rawScore = ratio * 18.0f * sensMult_;
    rawScore = constrain(rawScore, 0.0f, 100.0f);
    nd.motion = nd.motion * 0.72f + rawScore * 0.28f;
  }

  xSemaphoreGive(lock_);
}

void CsiDsp::updateNodeMetrics(int id, uint32_t nowMs) {
  NodeDspState &nd = arena_->nodes[id];

  // Count packets received within last 1000 ms window
  uint32_t recent = 0;
  for (uint8_t i = 0; i < nd.pktTsCount; i++) {
    uint32_t ts = nd.pktTimestamps[i];
    if ((uint32_t)(nowMs - ts) <= 1000) recent++;
  }
  nd.pps = nd.pps * 0.65f + (float)recent * 0.35f;

  // Decay motion gently when no packets arrive
  if ((uint32_t)(nowMs - nd.lastRxMs) > 1500 || nd.pps < kNoSignalPps) {
    nd.motion *= 0.90f;
    if (nd.motion < 0.5f) nd.motion = 0.0f;
    nd.status = ZONE_NO_SIGNAL;
    nd.quietSinceMs = 0;
    return;
  }

  float thr = nodeThresholds_[id];
  float presenceThr = thr * 0.40f;
  if (nd.motion >= thr) {
    nd.status = ZONE_MOTION;
    nd.quietSinceMs = 0;
  } else if (nd.motion >= presenceThr) {
    nd.status = ZONE_PRESENCE;
    nd.quietSinceMs = 0;
  } else {
    nd.status = ZONE_QUIET;
    if (nd.quietSinceMs == 0) nd.quietSinceMs = nowMs;
  }
}

void CsiDsp::feedBreathingSample(int nodeId, const float amps[kUsefulSubcarriers], uint32_t nowMs) {
  NodeDspState &nd = arena_->nodes[nodeId];
  bool isQuiet = (nd.status == ZONE_QUIET);
  if (isQuiet && nd.quietSinceMs > 0) {
    breathQuietSec_ = (float)(nowMs - nd.quietSinceMs) * 0.001f;
  } else {
    breathQuietSec_ = 0.0f;
  }
  breathReady_ = (isQuiet && breathQuietSec_ >= 10.0f);

  // Store 52-subcarrier vector in 20 Hz circular buffer
  memcpy(arena_->breathRing[breathHead_], amps, kUsefulSubcarriers * sizeof(float));
  breathHead_ = (breathHead_ + 1) % kBreathFftLen;
  if (breathCount_ < kBreathFftLen) breathCount_++;

  // Filter live composite wave (average of center 6 subcarriers) for oscilloscope display
  float sig = 0.0f;
  for (int k = 22; k < 28; k++) sig += amps[k];
  sig /= 6.0f;
  double f = hp1_.process((double)sig);
  f = hp2_.process(f);
  f = lp1_.process(f);
  f = lp2_.process(f);
  breathWave_ = (float)constrain(f * 12.0, -1.0, 1.0);
  arena_->breathWaveHist[breathWaveIdx_] = breathWave_;
  breathWaveIdx_ = (breathWaveIdx_ + 1) % 96;
}

void CsiDsp::computeBreathingFft(int nodeId) {
  (void)nodeId;
  xSemaphoreTake(lock_, portMAX_DELAY);
  int n = breathCount_;
  if (n < 128) {
    xSemaphoreGive(lock_);
    return;
  }

  // Pick top-3 subcarriers by variance in the breathing buffer
  float scVar[kUsefulSubcarriers] = {0};
  int stride = 4;  // Subsample slightly to keep CPU <2 ms
  int samples = n / stride;
  for (int k = 0; k < kUsefulSubcarriers; k++) {
    float mean = 0.0f;
    for (int i = 0; i < samples; i++) {
      int idx = (breathHead_ + kBreathFftLen - n + i * stride) % kBreathFftLen;
      mean += arena_->breathRing[idx][k];
    }
    mean /= (float)samples;
    float v = 0.0f;
    for (int i = 0; i < samples; i++) {
      int idx = (breathHead_ + kBreathFftLen - n + i * stride) % kBreathFftLen;
      float d = arena_->breathRing[idx][k] - mean;
      v += d * d;
    }
    scVar[k] = v / (float)samples;
  }

  int top3[kBreathTopK];
  topKIndices(scVar, kUsefulSubcarriers, top3, kBreathTopK);

  // Average the top-3 subcarriers and remove DC
  float mean = 0.0f;
  for (int i = 0; i < kBreathFftLen; i++) {
    if (i < n) {
      int idx = (breathHead_ + kBreathFftLen - n + i) % kBreathFftLen;
      float s = 0.0f;
      for (int j = 0; j < kBreathTopK; j++) s += arena_->breathRing[idx][top3[j]];
      s /= (float)kBreathTopK;
      arena_->fftRe[i] = s;
      mean += s;
    } else {
      arena_->fftRe[i] = 0.0f;
    }
    arena_->fftIm[i] = 0.0f;
  }
  mean /= (float)n;
  for (int i = 0; i < n; i++) {
    arena_->fftRe[i] = (arena_->fftRe[i] - mean) * arena_->hannWin[i];
  }
  xSemaphoreGive(lock_);

  // Run 512-point FFT outside lock
  fftRadix2(arena_->fftRe, arena_->fftIm, kBreathFftLen);

  // Frequency resolution: fs / N = 20 / 512 = 0.0390625 Hz per bin
  // ROI: 0.1 - 0.5 Hz => bins 3..13 (6..30 BPM)
  const float df = 20.0f / (float)kBreathFftLen;
  float maxMag = 0.0001f;
  float sumMag = 0.0001f;
  int peakBin = 4;
  float peakMag = 0.0f;
  float specRaw[kBreathSpecBins] = {0};

  for (int b = 0; b < kBreathSpecBins; b++) {
    int bin = b + 2;  // Bins 2..17 (~0.078..0.664 Hz)
    float m = sqrtf(arena_->fftRe[bin] * arena_->fftRe[bin] +
                    arena_->fftIm[bin] * arena_->fftIm[bin]);
    specRaw[b] = m;
    if (m > maxMag) maxMag = m;
    if (bin >= 3 && bin <= 13) {
      sumMag += m;
      if (m > peakMag) {
        peakMag = m;
        peakBin = bin;
      }
    }
  }

  // Quadratic interpolation around peak bin for smoother BPM
  float alpha = sqrtf(arena_->fftRe[peakBin - 1] * arena_->fftRe[peakBin - 1] +
                      arena_->fftIm[peakBin - 1] * arena_->fftIm[peakBin - 1]);
  float beta = peakMag;
  float gamma = sqrtf(arena_->fftRe[peakBin + 1] * arena_->fftRe[peakBin + 1] +
                      arena_->fftIm[peakBin + 1] * arena_->fftIm[peakBin + 1]);
  float denom = (alpha - 2.0f * beta + gamma);
  float shift = (fabsf(denom) > 0.00001f) ? 0.5f * (alpha - gamma) / denom : 0.0f;
  shift = constrain(shift, -0.5f, 0.5f);

  float peakHz = ((float)peakBin + shift) * df;
  float bpm = constrain(peakHz * 60.0f, 6.0f, 30.0f);
  float avgOther = (sumMag - peakMag) / 10.0f;
  float snr = (avgOther > 0.0001f) ? (peakMag / avgOther) : 0.0f;
  uint8_t conf = (uint8_t)constrain(lroundf((snr - 1.0f) * 32.0f), 0L, 100L);

  xSemaphoreTake(lock_, portMAX_DELAY);
  breathBpm_ = breathBpm_ > 0.1f ? (breathBpm_ * 0.65f + bpm * 0.35f) : bpm;
  breathConf_ = conf;
  for (int b = 0; b < kBreathSpecBins; b++) {
    breathSpec_[b] = (uint8_t)constrain(lroundf((specRaw[b] / maxMag) * 100.0f), 0L, 100L);
  }
  xSemaphoreGive(lock_);
}

void CsiDsp::pushCsvRecord(int nodeId, uint32_t nowMs) {
  NodeDspState &nd = arena_->nodes[nodeId];
  CsvRecord &rec = arena_->csv[csvHead_];
  rec.tsMs = nowMs;
  rec.nodeId = (uint8_t)nodeId;
  rec.rssi = nd.rssi;
  rec.pps = nd.pps;
  rec.motion = nd.motion;
  rec.status = (uint8_t)nd.status;
  memcpy(rec.amps, nd.normAmps, kUsefulSubcarriers);
  csvHead_ = (csvHead_ + 1) % kCsvRingCap;
  if (csvCount_ < kCsvRingCap) csvCount_++;
}

void CsiDsp::getSnapshot(RadarSnapshot &out) {
  memset(&out, 0, sizeof(out));
  out.tsMs = (uint64_t)millis();
  out.captureRunning = capture_ ? capture_->running() : false;
  out.totalRxPackets = capture_ ? capture_->rxCount() : 0;
  out.droppedRing = capture_ ? capture_->droppedCount() : 0;
  out.pingSent = capture_ ? capture_->pingCount() : 0;

  if (!arena_ || !lock_) {
    out.state = RADAR_IDLE;
    for (int i = 0; i < kNodeCount; i++) {
      out.nodes[i].id = (uint8_t)i;
      out.nodes[i].rssi = -100;
      out.nodes[i].status = ZONE_NO_SIGNAL;
    }
    return;
  }

  xSemaphoreTake(lock_, portMAX_DELAY);
  out.state = calibrating_ ? RADAR_CALIBRATING : (paused_ ? RADAR_PAUSED : RADAR_ACTIVE);
  out.calibProgress = calibProgress_;

  for (int i = 0; i < kNodeCount; i++) {
    NodeDspState &nd = arena_->nodes[i];
    out.nodes[i].id = (uint8_t)i;
    out.nodes[i].rssi = nd.rssi;
    out.nodes[i].pps = nd.pps;
    out.nodes[i].motion = nd.motion;
    out.nodes[i].variance = nd.variance;
    out.nodes[i].baselineVar = nd.baselineVar;
    out.nodes[i].status = nd.status;
    out.nodes[i].lastRxMs = nd.lastRxMs;
    memcpy(out.nodes[i].amplitudes, nd.normAmps, kUsefulSubcarriers);
  }

  out.breathing.nodeId = (uint8_t)activeBreathNode_;
  out.breathing.bpm = breathBpm_;
  out.breathing.confidence = breathConf_;
  out.breathing.waveSample = breathWave_;
  out.breathing.ready = breathReady_;
  out.breathing.quietSec = breathQuietSec_;
  memcpy(out.breathing.spectrum, breathSpec_, kBreathSpecBins);

  memcpy(out.motionHistory, arena_->motionHist, sizeof(out.motionHistory));
  out.historyIdx = histIdx_;
  out.historyCount = histCount_;
  memcpy(out.breathWaveHist, arena_->breathWaveHist, sizeof(out.breathWaveHist));
  out.breathWaveIdx = breathWaveIdx_;
  xSemaphoreGive(lock_);
}

int CsiDsp::copyCsvHistory(CsvRecord *out, int maxRows) {
  if (!arena_ || !lock_ || !out || maxRows <= 0) return 0;
  xSemaphoreTake(lock_, portMAX_DELAY);
  int count = csvCount_;
  if (count > maxRows) count = maxRows;
  int start = (csvHead_ + kCsvRingCap - count) % kCsvRingCap;
  for (int i = 0; i < count; i++) {
    out[i] = arena_->csv[(start + i) % kCsvRingCap];
  }
  xSemaphoreGive(lock_);
  return count;
}

}  // namespace CsiRadar

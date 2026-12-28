// Shared types, constants, and NVS persistence for Sparky-CSI Radar (Multi-Floor).
#ifndef APPS_CSI_RADAR_CONFIG_H
#define APPS_CSI_RADAR_CONFIG_H

#include <Arduino.h>
#include <stdint.h>

namespace CsiRadar {

constexpr int kNodeCount = 3;
constexpr int kUsefulSubcarriers = 52;  // 64 total - guard(0..5, 59..63) - DC(32)
constexpr int kRawSubcarriers = 64;
constexpr int kHistoryLen = 60;         // 60 seconds @ 1 Hz for motion timeline
constexpr int kWaterfallRows = 40;      // 40 rows for subcarrier heatmap
constexpr int kBreathFftLen = 512;      // 512 samples @ 20 Hz (~25.6 s)
constexpr int kBreathSpecBins = 16;     // Bins covering ~0.08 - 0.66 Hz (0.1 - 0.5 Hz ROI)
constexpr int kCsvRingCap = 180;        // Stored samples in PSRAM for CSV export
constexpr int kMinRssiDbm = -88;        // Discard thermal-noise corrupted frames
constexpr float kNoSignalPps = 2.0f;    // PPS < 2 Hz -> NO_SIGNAL
constexpr uint16_t kWsPort = 81;        // WebSocket server port (coexists with HTTP :80)

// Floor convention matching spec 7.2: 0 = PT (ground), 1 = P1 (first), 2 = SOL (attic)
enum NodeId : uint8_t {
  NODE_SOL = 0,  // Solaio (Center, floor 2)
  NODE_P1 = 1,   // Primo Piano (Left / Lato A, floor 1)
  NODE_PT = 2,   // Piano Terra (Right / Lato B, floor 0)
};

enum ZoneStatus : uint8_t {
  ZONE_NO_SIGNAL = 0,
  ZONE_QUIET = 1,
  ZONE_PRESENCE = 2,
  ZONE_MOTION = 3,
};

enum RadarState : uint8_t {
  RADAR_IDLE = 0,
  RADAR_ACTIVE = 1,
  RADAR_CALIBRATING = 2,
  RADAR_PAUSED = 3,
};

enum Sensitivity : uint8_t {
  SENS_LOW = 0,
  SENS_MEDIUM = 1,
  SENS_HIGH = 2,
};

struct NodeConfig {
  uint8_t id;
  char label[8];      // "SOL", "P1", "PT"
  char name[28];      // "Solaio (Centro)", etc.
  uint8_t floor;      // 0=PT, 1=P1, 2=SOL
  float x;            // Normalized 0.0 (left) .. 1.0 (right)
  float y;            // Normalized 0.0 .. 1.0 (for optional X-Y plan view)
  uint8_t mac[6];     // Deco BSSID
  bool macValid;
  float threshold;    // Motion Score threshold (0..100) for MOTION
  char pingIp[16];    // Optional auxiliary IoT IP connected to this Deco
};

struct SparkyPos {
  uint8_t floor;  // 0=PT, 1=P1, 2=SOL
  float x;        // 0.0 .. 1.0
  float y;        // 0.0 .. 1.0
};

struct RadarConfig {
  NodeConfig nodes[kNodeCount];
  SparkyPos sparkyPos;
  uint8_t sensitivity;       // Sensitivity enum
  bool secondaryPing;        // Enable round-robin ping to auxiliary IPs
  uint8_t breathNodeManual;  // 255 = auto (best RSSI), else 0..2
  uint16_t calibDurationSec; // Default 30
  bool lockGatewayMac;       // Optional: auto-bind gateway BSSID on start
};

struct NodeSnapshot {
  uint8_t id;
  int8_t rssi;
  float pps;
  float motion;              // 0..100
  float variance;
  float baselineVar;
  ZoneStatus status;
  uint32_t lastRxMs;
  uint8_t amplitudes[kUsefulSubcarriers];  // Normalized 0..100
};

struct BreathSnapshot {
  uint8_t nodeId;
  float bpm;
  uint8_t confidence;        // 0..100
  float waveSample;          // Filtered -1..1
  bool ready;                // True after >= 10 s QUIET
  float quietSec;
  uint8_t spectrum[kBreathSpecBins];  // Normalized 0..100
};

struct RadarSnapshot {
  uint64_t tsMs;
  RadarState state;
  uint8_t calibProgress;     // 0..100
  uint8_t activeClients;
  bool captureRunning;
  uint32_t totalRxPackets;
  uint32_t droppedRing;
  uint32_t pingSent;
  NodeSnapshot nodes[kNodeCount];
  BreathSnapshot breathing;
  float motionHistory[kNodeCount][kHistoryLen];
  uint8_t historyIdx;        // Next write index
  uint8_t historyCount;
  float breathWaveHist[96];
  uint8_t breathWaveIdx;
};

const char *statusName(ZoneStatus s);
const char *stateName(RadarState s);
void formatMac(const uint8_t mac[6], char out[18]);
bool parseMac(const char *str, uint8_t out[6]);
float sensitivityMultiplier(uint8_t sens);

void loadConfig(RadarConfig &cfg);
bool saveConfig(const RadarConfig &cfg);
void resetDefaults(RadarConfig &cfg);

}  // namespace CsiRadar

#endif

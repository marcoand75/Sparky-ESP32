#include "csi_radar_config.h"

#include <Preferences.h>
#include <stdio.h>
#include <string.h>

namespace CsiRadar {

namespace {
constexpr const char *kNvsNs = "csi_radar";
constexpr uint32_t kCfgMagic = 0x52414431;  // "RAD1"
}  // namespace

const char *statusName(ZoneStatus s) {
  switch (s) {
    case ZONE_QUIET: return "QUIET";
    case ZONE_PRESENCE: return "PRESENCE";
    case ZONE_MOTION: return "MOTION";
    default: return "NO_SIGNAL";
  }
}

const char *stateName(RadarState s) {
  switch (s) {
    case RADAR_ACTIVE: return "ACTIVE";
    case RADAR_CALIBRATING: return "CALIBRATING";
    case RADAR_PAUSED: return "PAUSED";
    default: return "IDLE";
  }
}

void formatMac(const uint8_t mac[6], char out[18]) {
  snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

bool parseMac(const char *str, uint8_t out[6]) {
  if (!str || strlen(str) < 11) return false;
  unsigned int b[6] = {0};
  if (sscanf(str, "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) {
    if (sscanf(str, "%x-%x-%x-%x-%x-%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) {
      return false;
    }
  }
  bool anyNonZero = false;
  for (int i = 0; i < 6; i++) {
    out[i] = (uint8_t)(b[i] & 0xFF);
    if (out[i]) anyNonZero = true;
  }
  return anyNonZero;
}

float sensitivityMultiplier(uint8_t sens) {
  switch (sens) {
    case SENS_LOW: return 0.65f;
    case SENS_HIGH: return 1.45f;
    default: return 1.0f;
  }
}

void resetDefaults(RadarConfig &cfg) {
  memset(&cfg, 0, sizeof(cfg));

  // Node 0: Solaio (Center, floor 2)
  cfg.nodes[0].id = NODE_SOL;
  strlcpy(cfg.nodes[0].label, "SOL", sizeof(cfg.nodes[0].label));
  strlcpy(cfg.nodes[0].name, "Solaio (Centro)", sizeof(cfg.nodes[0].name));
  cfg.nodes[0].floor = 2;
  cfg.nodes[0].x = 0.50f;
  cfg.nodes[0].y = 0.50f;
  cfg.nodes[0].threshold = 45.0f;
  cfg.nodes[0].macValid = false;

  // Node 1: Primo Piano (Lato A / Left, floor 1)
  cfg.nodes[1].id = NODE_P1;
  strlcpy(cfg.nodes[1].label, "P1", sizeof(cfg.nodes[1].label));
  strlcpy(cfg.nodes[1].name, "Primo Piano (Lato A)", sizeof(cfg.nodes[1].name));
  cfg.nodes[1].floor = 1;
  cfg.nodes[1].x = 0.15f;
  cfg.nodes[1].y = 0.25f;
  cfg.nodes[1].threshold = 45.0f;
  cfg.nodes[1].macValid = false;

  // Node 2: Piano Terra (Lato B / Right, floor 0)
  cfg.nodes[2].id = NODE_PT;
  strlcpy(cfg.nodes[2].label, "PT", sizeof(cfg.nodes[2].label));
  strlcpy(cfg.nodes[2].name, "Piano Terra (Lato B)", sizeof(cfg.nodes[2].name));
  cfg.nodes[2].floor = 0;
  cfg.nodes[2].x = 0.85f;
  cfg.nodes[2].y = 0.75f;
  cfg.nodes[2].threshold = 45.0f;
  cfg.nodes[2].macValid = false;

  cfg.sparkyPos.floor = 1;
  cfg.sparkyPos.x = 0.65f;
  cfg.sparkyPos.y = 0.50f;

  cfg.sensitivity = SENS_MEDIUM;
  cfg.secondaryPing = false;
  cfg.breathNodeManual = 255;  // auto
  cfg.calibDurationSec = 30;
  cfg.lockGatewayMac = true;
}

void loadConfig(RadarConfig &cfg) {
  resetDefaults(cfg);
  Preferences prefs;
  if (!prefs.begin(kNvsNs, true)) return;
  uint32_t magic = prefs.getUInt("magic", 0);
  if (magic == kCfgMagic) {
    size_t len = prefs.getBytesLength("blob");
    if (len == sizeof(RadarConfig)) {
      prefs.getBytes("blob", &cfg, sizeof(RadarConfig));
      // Sanity-clamp loaded values
      for (int i = 0; i < kNodeCount; i++) {
        cfg.nodes[i].id = (uint8_t)i;
        cfg.nodes[i].label[sizeof(cfg.nodes[i].label) - 1] = 0;
        cfg.nodes[i].name[sizeof(cfg.nodes[i].name) - 1] = 0;
        cfg.nodes[i].pingIp[sizeof(cfg.nodes[i].pingIp) - 1] = 0;
        if (cfg.nodes[i].floor > 2) cfg.nodes[i].floor = 0;
        cfg.nodes[i].x = constrain(cfg.nodes[i].x, 0.05f, 0.95f);
        cfg.nodes[i].y = constrain(cfg.nodes[i].y, 0.05f, 0.95f);
        cfg.nodes[i].threshold = constrain(cfg.nodes[i].threshold, 5.0f, 95.0f);
      }
      if (cfg.sparkyPos.floor > 2) cfg.sparkyPos.floor = 1;
      cfg.sparkyPos.x = constrain(cfg.sparkyPos.x, 0.05f, 0.95f);
      cfg.sparkyPos.y = constrain(cfg.sparkyPos.y, 0.05f, 0.95f);
      if (cfg.sensitivity > SENS_HIGH) cfg.sensitivity = SENS_MEDIUM;
      if (cfg.calibDurationSec < 5 || cfg.calibDurationSec > 120) cfg.calibDurationSec = 30;
    }
  }
  prefs.end();
}

bool saveConfig(const RadarConfig &cfg) {
  Preferences prefs;
  if (!prefs.begin(kNvsNs, false)) return false;
  bool ok = (prefs.putUInt("magic", kCfgMagic) == 4) &&
            (prefs.putBytes("blob", &cfg, sizeof(RadarConfig)) == sizeof(RadarConfig));
  prefs.end();
  return ok;
}

}  // namespace CsiRadar

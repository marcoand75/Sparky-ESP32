// The id of an application. One enum for the whole firmware: the launcher's
// registry, the host dispatch and the web API all name the same values, so adding
// an app is one row in kApps (main.cpp) and nothing else.
#ifndef APP_APPID_H
#define APP_APPID_H

#include <stdint.h>

enum AppId : uint8_t {
  APP_FACE = 0,      // the face: not an app, the resting state of the shell
  APP_INFO,          // clock, battery, network
  APP_SETTINGS,      // the settings list
  APP_ASSISTANT,     // assistant: status and configuration
  APP_MUSIC,         // MP3 player
  APP_GALLERY,       // photo gallery
  APP_DIAGNOSTICS,   // global check
  APP_LAUNCHER,      // the list of the apps (a screen like the others)
  APP_WIFI,          // network setup (opened from Settings, not in the launcher)
  APP_NEWS,          // news feed reader (sources in the config)
  APP_STREAM,        // camera streams (urls in the config)
  APP_GBC,           // Game Boy / Game Boy Color emulator (Peanut-GB)
  // ---- Bruce-firmware-inspired network tools (only if BRUCE_APPS_ENABLE) -----
  APP_BRUCE_MENU,    // "Strumenti di rete": contains all Bruce apps
  APP_BLE_SCANNER,   // BLE scan (Bruce: BLE Scan)
  APP_CSI_RADAR,     // Sparky-CSI Radar (multi-floor RF sensing)
  APP_COUNT
};

#endif
// Desktop robot with a rectangular color face on the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2:
// ESP32-S3, 1.8" 368x448 AMOLED (CO5300, QSPI) with CST816S touch (CST820 fallback), ES8311 audio (speaker + mic),
// QMI8658 IMU, AXP2101 PMU, PCF85063A RTC, microSD.
//
//   touch + sensors + battery -> Brain (mood, reactions) -> FaceEngine (emotion graph)
//                                                            -> Canvas -> AMOLED
//   microphone -> Listener (voice, direction, bangs) -> Sensors
//               -> WakeWord ("Hi ESP") -> Talk -> GeminiLive <-> Player -> speaker
//
// The same sketch runs on Windows through emulator/ (see README.md).
#include <Wire.h>
#include <SD_MMC.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <time.h>

#include "../Config.h"
#include "VersionCompat.h"
#include "core/Canvas.h"
#include "core/I18n.h"
#include "core/Notifier.h"
#include "face/FaceEngine.h"
#include "hw/AmoledLcd.h"
#include "hw/Touch.h"
#include "hw/BoardInit.h"
#include "brain/Sensors.h"
#include "brain/Brain.h"
#include "brain/Perf.h"
#include "brain/InfoScreen.h"
#include "brain/Metrics.h"
#include "audio/Codec.h"
#include "audio/AudioIo.h"
#include "audio/Player.h"
#include "audio/Listener.h"
#include "audio/WakeWord.h"
#include "voice/GeminiLive.h"
#include "voice/Talk.h"
#include "ui/WifiSetup.h"
#include "ui/MicIcon.h"
#include "ui/Settings.h"
#include "ui/UiTheme.h"
#include "ui/UiKit.h"
#include "ui/Launcher.h"
#if MUSIC_ENABLE
#include "ui/MusicScreen.h"
#endif
#if GALLERY_ENABLE
#include "ui/GalleryScreen.h"
#endif
#if GAMEBOY_ENABLE
#include "ui/GbcScreen.h"
#endif
#if NEWS_ENABLE
#include "ui/NewsScreen.h"
#endif
#if STREAM_ENABLE
#include "ui/StreamScreen.h"
#endif
#include "ui/NetActivity.h"
#include "ui/NetBadge.h"
#include "ui/StatusBar.h"
#include "ui/AssistantScreen.h"
#include "ui/Diagnostics.h"
#if GAMEBOY_ENABLE
#include "ui/GbcScreen.h"
#endif
#if BRUCE_APPS_ENABLE
#include "ui/BruceAppsScreen.h"
#include "ui/BleScanner.h"
#endif
#if CSI_RADAR_ENABLE
#include "apps/csi_radar/csi_radar_app.h"
#endif
#include "web/WebService.h"
#include "net/Net.h"
#include "net/Mdns.h"
#include "ble/BleManager.h"
#include "ble/VideoStream.h"
#include "app/Registry.h"
#include "app/InputMap.h"

#ifndef EMULATOR
#include <esp_random.h>
#endif

#include "core/LogBuffer.h"

// Tee the Serial output to the log buffer, so the web page can show the log live.
// The real UART is kept in emuRealSerial; the firmware's Serial becomes the tee.
static HWCDC &emuRealSerial = Serial;
class LogSerial : public Print {
 public:
  void begin(unsigned long baud) { emuRealSerial.begin(baud); }
  size_t write(uint8_t c) override { LogBuffer::push(&c, 1); return emuRealSerial.write(c); }
  size_t write(const uint8_t *b, size_t l) override { LogBuffer::push(b, l); return emuRealSerial.write(b, l); }
  int available() { return emuRealSerial.available(); }
  int read() { return emuRealSerial.read(); }
  int peek() { return emuRealSerial.peek(); }
  void flush() { emuRealSerial.flush(); }
  void setTxTimeoutMs(uint32_t ms) { emuRealSerial.setTxTimeoutMs(ms); }
};
#define Serial LogSerial_
static LogSerial LogSerial_;

Canvas canvas;
AmoledLcd lcd;
FaceEngine face;
Sensors sensors;
Brain brain;
Codec codec;
AudioIo audio;
Player player;
Listener listener;
WakeWord wakeWord;
GeminiLive gemini;
Talk talk;
WifiSetup wifiSetup;
Settings settings;
SettingsScreen settingsScreen;
Launcher launcher;
AssistantScreen assistantScreen;
DiagnosticsScreen diagScreen;
#if MUSIC_ENABLE
MusicScreen musicScreen;
#endif
#if GALLERY_ENABLE
GalleryScreen galleryScreen;
#endif
#if GAMEBOY_ENABLE
// GbcScreen gbcScreen is declared extern in GbcScreen.h; defined there.
#endif
#if BRUCE_APPS_ENABLE
BruceAppsScreen bruceAppsScreen;
#endif

static uint32_t gBootMs = 0;       // for the uptime line of the diagnostics screen
static bool gLcdOk = false;        // the display answered at start
static bool gFsOk = false;         // LittleFS mounted
static bool gRebootRequested = false;  // a restart asked by a setting (BLE mode)

// Defined below, used by the serial console.
static void closeAllApps();
static void openApp(AppId id);
static uint32_t nextFrame = 0;

// The push-to-talk on the bottom-right glass button: the phases of the button.
// PTT_REC = recording (the mic icon is lit), PTT_WAIT = the server is working
// (the balloon says "un attimo"), PTT_ANSWER = the answer is playing and the
// balloon writes the text while the voice speaks it.
enum PttPhase : uint8_t { PTT_IDLE, PTT_REC, PTT_WAIT, PTT_ANSWER };
static PttPhase gPttPhase = PTT_IDLE;
// The name of a phase, for the log: the push-to-talk is a state machine and the serial
// must say which step it is in when something goes wrong.
static const char *pttName(PttPhase p) {
  switch (p) {
    case PTT_REC: return "REC";
    case PTT_WAIT: return "WAIT";
    case PTT_ANSWER: return "ANSWER";
    default: return "IDLE";
  }
}
static uint32_t gPttT0 = 0;
static bool gPttWasTouching = false;  // the touch state when the answer started
static uint32_t infoSince = 0;
static bool wasInfo = false;
// (backlight smoothing moved into ScreenManager)

// ---- physical side buttons ---------------------------------------------------------
// BOOT = GPIO0 (active LOW). PWR = TCA9554 EXIO4 (active HIGH), read through the
// expander. Each button reports a short click and a long press (>= LAUNCHER_LONG_MS).
struct SideButton {
  bool stable = false;       // debounced pressed state
  bool raw = false;          // last raw sample
  uint32_t rawChangeMs = 0;  // when the raw level last changed
  uint32_t pressStart = 0;   // when the stable press began
  bool longSent = false;     // generic long press already fired for this hold
  bool gbcHomeSent = false;  // Game Boy HOME threshold already fired for this hold
  bool veryLongSent = false; // 1.5 s press already fired for this hold
  bool active = false;       // stable press in progress
};

static SideButton gBootBtn;
static SideButton gPwrBtn;
// (screen on/off state moved into ScreenManager)
static String gIpStr;            // last known IP for the info screen
static bool gRtcWritten = false; // NTP time copied into the PCF85063A once

// ---- serial console -----------------------------------------------------------------
//   <expression>      go to that face (try: happy, love, furious, asleep ...)
//   act <name>        play an act (try: rainbow, aquarium, pacman, radar ...)
//   say <text>        speech balloon          list    names of faces and acts
//   auto on|off       autonomous behaviour    info    clock and battery screen
//   time HH:MM        set the clock           status  what the robot feels
//   voice <deg>       pretend somebody talks from that side (-90 left .. 90 right)
//   noise             pretend a bang          wake    pretend it heard "Hi ESP"
//   talk / stop       start / end a conversation with Gemini
//   vol <0-100>       speaker volume          mics    level of each microphone slot
//   chirp <n>         play chirp n            wifi    network status
//   wifi setup        choose a network and type its password on the glass
//   settings          open the settings screen
//   scan              list the networks around (name, signal, channel)
//   wifi set <ssid> <password>   save a network from here (connects right away)
//   net               test DNS, TLS and the Gemini handshake, step by step
//   apps              the registry: id, title, api path, icon, hidden
//   keys              the key standard (name -> meaning)
//   key <name>        which key a name resolves to ("next", "vol+", "back" ...)
//   mem               free internal RAM and PSRAM
//   screen [off|on]   the power state (and the two thresholds), or drive the panel
static void consoleScreen(const char *arg);  // defined after ScreenManager
static void runCommand(char *line) {
  while (*line == ' ') line++;
  if (!*line) return;

  if (!strncmp(line, "act ", 4)) {
    int i = Acts::find(line + 4);
    if (i < 0) Serial.println("unknown act");
    else brain.forceAct(i);
  } else if (!strncmp(line, "say ", 4)) {
    brain.say(line + 4);
  } else if (!strcmp(line, "list")) {
    for (int i = 0; i < EX_COUNT; i++) Serial.println(Expressions::name(i));
    for (int i = 0; i < Acts::count(); i++) {
      Serial.print("act ");
      Serial.println(Acts::get(i).name);
    }
  } else if (!strncmp(line, "auto ", 5)) {
    brain.setAutonomous(!strcmp(line + 5, "on"));
  } else if (!strcmp(line, "info")) {
    brain.requestInfo();
  } else if (!strncmp(line, "screen", 6)) {
    consoleScreen(line + 6);
  } else if (!strncmp(line, "wifi", 4)) {
    // `wifi` prints the state, `wifi off|on` drives the radio (the same switch the
    // timeout uses), `wifi join <ssid>` joins a saved network and `wifi timeout <min>`
    // sets the minutes (0 = never): the power saving can be tested without the page.
    const char *a = line + 4;
    while (*a == ' ') a++;
    if (!strncmp(a, "join", 4)) {
      a += 4;
      while (*a == ' ') a++;
      Serial.printf("wifi: join '%s' -> %s\n", a, Net::connectSaved(a) ? "ok" : "not saved");
    } else if (!strncmp(a, "timeout", 7)) {
      a += 7;
      while (*a == ' ') a++;
      int want = atoi(a);
      int idx = 0;
      for (int i = 0; i < Settings::WIFI_OFF_COUNT; i++)
        if (Settings::WIFI_OFF_MIN[i] == want) idx = i;
      settings.wifiOff = (uint8_t)idx;
      settings.save();
      Serial.printf("wifi: off after %u min (index %u)\n",
                    (unsigned)Settings::WIFI_OFF_MIN[idx], (unsigned)idx);
    } else if (!strcmp(a, "off")) {
      Net::radioOff("console");
    } else if (!strcmp(a, "on")) {
      Net::radioOn();
    } else {
      Serial.printf("wifi: %s, radio %s, state %d, ip %s, off after %u min\n", Net::ssid(),
                    Net::radioOff() ? "off" : "on", (int)Net::state(), Net::ip(),
                    (unsigned)Settings::WIFI_OFF_MIN[settings.wifiOff % Settings::WIFI_OFF_COUNT]);
    }
  } else if (!strncmp(line, "voice", 5)) {
    sensors.noteVoice((float)atof(line + 5), 0.7f);
  } else if (!strcmp(line, "noise")) {
    sensors.noteNoise(0.0f, 1.0f);
  } else if (!strcmp(line, "wake")) {
    sensors.noteWakeWord(0.0f);
  } else if (!strcmp(line, "talk")) {
    talk.start("console");
  } else if (!strcmp(line, "stop")) {
    talk.stop();
  } else if (!strncmp(line, "vol ", 4)) {
    settings.volume = (uint8_t)atoi(line + 4);
    settings.save();
    codec.setVolume(settings.volume);
    player.chirp(CH_BLIP);
  } else if (!strncmp(line, "chirp ", 6)) {
    player.chirp((uint8_t)atoi(line + 6));
  } else if (!strcmp(line, "mics")) {
    float l[4];
    listener.slotLevels(l);
    Serial.printf("slots rms: %.4f %.4f %.4f %.4f | level %.4f floor %.4f voice %d dir %.0f\n", l[0], l[1], l[2], l[3],
                  listener.level(), listener.floor(), (int)listener.voice(), listener.direction());
  } else if (!strcmp(line, "net")) {
    // The network state, in full: the badge's four states plus the retry counter.
    const char *st = Net::state() == NetState::CONNECTED   ? "connected"
                     : Net::state() == NetState::CONNECTING ? "connecting"
                     : Net::state() == NetState::SCANNING   ? "searching"
                     : Net::state() == NetState::FAILED     ? "fail"
                                                            : "idle";
    Serial.printf("net: %s ssid '%s' ip %s rssi %d dBm attempt %u/%u%s%s\n", st, Net::ssid(), Net::ip(),
                  (int)Net::rssi(), (unsigned)Net::attempts(), (unsigned)Net::maxAttempts(),
                  Net::reason()[0] ? " reason=" : "", Net::reason());
    Serial.printf("      heap %u largest %u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  } else if (!strcmp(line, "probe")) {
    // The Gemini transport diagnostic: DNS + TLS + the API answer. It allocates a TLS
    // client (~30 KB): it is a separate command on purpose, so a plain "net" does not
    // spend the heap.
    gemini.probe();
  } else if (!strcmp(line, "netretry")) {
    Net::retry();
    Serial.println("net: retry");
  } else if (!strcmp(line, "netforget")) {
    Net::clearCredentials();
    Serial.println("net: credentials cleared");
  } else if (!strcmp(line, "settings")) {
    settingsScreen.open();
  } else if (!strcmp(line, "mstat")) {
    uint32_t pos = 0, dur = 0;
    WebService::musicProgress(pos, dur);
    Serial.printf("mstat: playing=%d paused=%d %u/%u s '%s'\n", (int)WebService::musicIsPlaying(),
                  (int)WebService::musicIsPaused(), (unsigned)pos, (unsigned)dur, WebService::nowPlaying());
  } else if (!strcmp(line, "pmu")) {
    hwPmuDump();
  } else if (!strcmp(line, "ble")) {
    // The BLE state, in full: the four states, the MAC and the heap it cost. The stack
    // takes ~63 KB of internal RAM, so it is off by default.
    Serial.printf("ble: %s mac %s connected %d | heap %u largest %u (before init %u, after %u)\n",
                  Ble::stateName(), Ble::address(), (int)Ble::connected(),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)Ble::heapBeforeInit(), (unsigned)Ble::heapAfterInit());
    // The last scan, in full: in BLE mode the web server is off (the radio and the web
    // do not fit together), so the console is the only door left to read the results.
    Ble::ScanResult found[8];
    const int n = Ble::scanResults(found, 8);
    if (n < 0) {
      Serial.println("ble: scan in corso");
    } else {
      Serial.printf("ble: scan %d dispositivo/i\n", n);
      for (int i = 0; i < n; i++) {
        Serial.printf("  %-18s %s %d dBm%s\n", found[i].name[0] ? found[i].name : "?", found[i].addr,
                      (int)found[i].rssi, found[i].connectable ? " conn" : "");
      }
    }
#if BRUCE_APPS_ENABLE
    // What the glass is showing: the page can be closed while the radio is up (the
    // console is the only door in BLE mode, so the state has to be visible here).
    Serial.printf("page: %s cursor %d devices %d\n", bleScanner.active() ? "open" : "closed",
                  bleScanner.cursor(), bleScanner.deviceCount());
#endif
  } else if (!strcmp(line, "ble on")) {
    // The stack cannot start next to the web server (the heap was down to 1 KB and the
    // device aborted). The flag is saved and the device restarts in BLE mode: the radio
    // starts first, the web stays off.
    if (Ble::started()) {
      Ble::startAdvertising();
      Serial.println("ble: on");
    } else {
      settings.bleEnabled = true;  // it comes back at the next boot
      settings.save();
      Serial.println("ble: on, rebooting into BLE mode");
      gRebootRequested = true;
    }
  } else if (!strcmp(line, "ble off")) {
    // The radio can refuse to stop (a scan is running): then it stays on and the flag
    // says so.
    if (Ble::end()) {
      settings.bleEnabled = false;  // and it does not come back
      settings.save();
      Serial.println("ble: off (the web server comes back)");
    } else {
      settings.bleEnabled = true;
      Serial.println("ble: off refused (a scan is running)");
    }
  } else if (!strcmp(line, "ble scan")) {
    if (!Ble::started()) {
      Serial.println("ble: off");
    } else if (Ble::scanStart(5000)) {
      Serial.println("ble: scanning 5 s");
    } else {
      Serial.println("ble: scan busy");
    }
  } else if (!strcmp(line, "gallery")) {
#if GALLERY_ENABLE
    galleryScreen.open();
#endif
  } else if (!strcmp(line, "music")) {
#if MUSIC_ENABLE
    musicScreen.open();  // the MP3 player
#endif
  } else if (!strcmp(line, "mtoggle")) {
#if MUSIC_ENABLE
    musicScreen.toggle();  // play / pause
#endif
  } else if (!strcmp(line, "mcover")) {
#if MUSIC_ENABLE
    musicScreen.toggleCover();  // the cover full screen with the spectrogram
#endif
  } else if (!strcmp(line, "ptt")) {
    // Push-to-talk simulation: 3 s of record, then the same chain as the button
    // (the loop takes it from here and shows the answer in the balloon).
    WebService::voiceRecordStart();
    delay(3000);
    WebService::voiceRecordStop();
    gPttPhase = PTT_WAIT;
    gPttT0 = millis();
    brain.forceAct(Acts::find("Wait"));  // the ASCII spinner while the answer is prepared
  } else if (!strcmp(line, "wait")) {
    // The waiting balloon on its own (the ASCII spinner), for the checks without a chain.
    brain.forceAct(Acts::find("Wait"));
    Serial.println("wait: spinner");
  } else if (!strcmp(line, "mnext")) {
#if MUSIC_ENABLE
    musicScreen.next();
#endif
  } else if (!strcmp(line, "csv")) {
    Metrics::setEnabled(!Metrics::enabled());
    Serial.printf("csv logging: %s\n", Metrics::enabled() ? "on" : "off");
  } else if (!strncmp(line, "gbc", 3)) {
    // Debug: "gbc" opens the player, "gbc N" opens it and loads ROM row N.
    if (!gbcScreen.active()) gbcScreen.open();
    const char *arg = line + 3;
    while (*arg == ' ') arg++;
    if (*arg) {
      const int n = atoi(arg);
      gbcScreen.navKey(n);
      gbcScreen.activateSelection();
      Serial.printf("gbc: selected row %d\n", n);
    } else {
      Serial.println("gbc: player open");
    }
  } else if (!strcmp(line, "tasks")) {
  } else if (!strcmp(line, "heap")) {
    // The number that decides whether the TLS can open: mbedTLS wants a ~30 KB
    // contiguous block, not just 30 KB free.
    Serial.printf("heap: free %u largest %u min %u (psram %u)\n", (unsigned)ESP.getFreeHeap(),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)ESP.getMinFreeHeap(),
                  (unsigned)ESP.getFreePsram());
    // and the biggest internal consumers, so a regression is visible immediately
    Serial.printf("heap: dram %u largest_dram %u | heap32 %u\\n",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_32BIT));
    UBaseType_t n = uxTaskGetNumberOfTasks();
    TaskStatus_t *st = (TaskStatus_t *)malloc(n * sizeof(TaskStatus_t));
    if (!st) {
      Serial.println("tasks: no memory");
    } else {
      uint32_t total = 0;
      UBaseType_t got = uxTaskGetSystemState(st, n, &total);
      Serial.printf("tasks: %u (run time %u us)\n", (unsigned)got, (unsigned)total);
      for (UBaseType_t i = 0; i < got; i++) {
        char state = st[i].eCurrentState == eRunning   ? 'R'
                     : st[i].eCurrentState == eBlocked  ? 'B'
                                                        : 'S';
        Serial.printf("  %-16s prio %2u %c stack %5u cpu %3u%%\n", st[i].pcTaskName,
                      (unsigned)st[i].uxCurrentPriority, state, (unsigned)st[i].usStackHighWaterMark,
                      total ? (unsigned)((st[i].ulRunTimeCounter * 100) / total) : 0);
      }
      free(st);
    }
  } else if (!strcmp(line, "perf")) {
    char line2[192];
    Perf::report(line2, sizeof(line2));
    Serial.println(line2);
  } else if (!strcmp(line, "launcher")) {
    launcher.open();  // same as a long press on a side button
  } else if (!strcmp(line, "home")) {
    closeAllApps();  // back to the face (same as a long press on a side button)
  } else if (!strcmp(line, "apps")) {
    int n = 0;
    const App *a = AppRegistry::all(n);
    for (int i = 0; i < n; i++)
      Serial.printf("app %u: %s (%s) icon %u%s\n", (unsigned)a[i].id, a[i].title, a[i].apiPath, a[i].icon,
                    a[i].hidden ? " [hidden]" : "");
  } else if (!strcmp(line, "keys")) {
    // The key standard, as the table sees it: every name, its meaning, and (with a
    // second argument) the key it resolves to. The console and the web API read the
    // same table, so this is also the test of the API's spellings.
    for (AppKey k = KEY_LEFT; k < KEY_COUNT; k = (AppKey)((int)k + 1))
      Serial.printf("key %-5s -> %s\n", InputMap::name(k), InputMap::name(InputMap::meaning(k)));
  } else if (!strncmp(line, "key ", 4)) {
    AppKey k = InputMap::fromName(line + 4);
    Serial.printf("key '%s' -> %s (%u)\n", line + 4, InputMap::name(k), (unsigned)k);
  } else if (!strcmp(line, "diag")) {
    diagScreen.open();  // the "Verifica globale" page
  } else if (!strcmp(line, "assistant")) {
    assistantScreen.open();
  } else if (!strcmp(line, "scan")) {
    gemini.requestScan();  // the list goes to the console
  } else if (!strcmp(line, "wifi setup")) {
    wifiSetup.open();
  } else if (!strncmp(line, "wifi set ", 9)) {
    char *ssid = line + 9;
    char *pass = strchr(ssid, ' ');
    if (pass) *pass++ = 0;
    else pass = (char *)"";
    Net::setCredentials(ssid, pass);
    Serial.printf("wifi: saved %s, connecting\n", ssid);
  } else if (!strcmp(line, "wifi")) {
    const char *st = Net::state() == NetState::CONNECTED   ? "connected"
                     : Net::state() == NetState::CONNECTING ? "connecting"
                     : Net::state() == NetState::SCANNING   ? "searching"
                     : Net::state() == NetState::FAILED     ? "fail"
                                                            : "idle";
    Serial.printf("wifi: %s [%s] %s | talk: %s | wake word: %s\n", Net::ssid(), st, Net::ip(),
                  talk.stateName(), wakeWord.running() ? "on" : "off");
  } else if (!strncmp(line, "app ", 4)) {
    // The generic way to open an app: by id ("app 4") or by api path ("app music").
    if (!strcmp(line + 4, "close")) {
      closeAllApps();
      Serial.println("app: closed");
    } else {
      int idx = atoi(line + 4);
      const App *found = nullptr;
      if (idx >= 0 && idx < APP_COUNT) {
        int n = 0;
        const App *apps = AppRegistry::all(n);
        for (int i = 0; i < n; i++)
          if (apps[i].id == (AppId)idx) found = &apps[i];
      }
      if (!found) found = AppRegistry::find(line + 4);
      if (found) {
        openApp(found->id);
        Serial.printf("app: opened %s\n", found->title);
      } else {
        Serial.println("app: not found (try: apps)");
      }
    }
  } else if (!strncmp(line, "time ", 5)) {
    int h = 0, m = 0;
    if (sscanf(line + 5, "%d:%d", &h, &m) == 2) {
      ClockTime t = sensors.state().clock;
      t.hour = (uint8_t)h;
      t.minute = (uint8_t)m;
      t.second = 0;
      sensors.setClock(t);
    }
  } else if (!strcmp(line, "mem")) {
#ifdef EMULATOR
    Serial.println("mem: not on the emulator");
#else
    Serial.printf("mem: internal %u KB free (largest %u KB), psram %u KB free\n",
                  (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                  (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
                  (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
#endif
  } else if (!strcmp(line, "status")) {
    const SensorState &s = sensors.state();
    Serial.print("face=");
    Serial.print(Expressions::name(face.current()));
    Serial.print(" mood=");
    Serial.print(Expressions::moodName(brain.mood()));
    Serial.print(" doing=");
    Serial.print(brain.activityName());
    Serial.print(" (");
    Serial.print(brain.reason());
    Serial.print(") social=");
    Serial.print(brain.social());
    Serial.print(" annoy=");
    Serial.print(brain.annoy());
    Serial.print(" | battery=");
    if (s.battery.valid) {
      Serial.print(s.battery.percent);
      Serial.print("% ");
      Serial.print(s.battery.millivolts);
      Serial.print("mV ");
      Serial.print(s.battery.milliamps);
      Serial.print("mA");
      if (s.battery.charging) Serial.print(" charging");
    } else {
      Serial.print("none");
    }
    Serial.print(" sound_dir=");
    Serial.print(s.soundDirValid ? s.soundDir : 0.0f);
    Serial.print(" talk=");
    Serial.print(talk.stateName());
    Serial.print(" wifi=");
    Serial.print(Net::ip());
    Serial.print(" [");
    Serial.print(Net::state() == NetState::CONNECTED   ? "connected"
                   : Net::state() == NetState::CONNECTING ? "connecting"
                   : Net::state() == NetState::SCANNING   ? "searching"
                   : Net::state() == NetState::FAILED     ? "fail"
                                                            : "idle");
    Serial.print(" ");
    Serial.print(Net::rssi());
    Serial.print("dBm attempt ");
    Serial.print(Net::attempts());
    Serial.print("/");
    Serial.print(Net::maxAttempts());
    if (Net::reason()[0]) {
      Serial.print(" reason=");
      Serial.print(Net::reason());
    }
    Serial.println("]");
    Serial.print(" clock=");
    Serial.print((int)s.clock.hour);
    Serial.print(":");
    Serial.println((int)s.clock.minute);
  } else {
    uint8_t e = Expressions::find(line);
    if (e == EX_NONE) Serial.println("unknown command (try: list)");
    else brain.force(e, 8000);
  }
}

static void readSerial() {
  // Long enough for a whole speech balloon (Acts::SAY_TEXT_MAX = 96 characters).
  static char line[128];
  static uint8_t len = 0;
  while (Serial.available() > 0) {
    char ch = (char)Serial.read();
    if (ch == '\n' || ch == '\r') {
      line[len] = 0;
      runCommand(line);
      len = 0;
    } else if (len < sizeof(line) - 1) {
      line[len++] = ch;
    }
  }
}

// ---- power management ----------------------------------------------------------------
// After `idleDim` minutes without a touch or a button the robot enters LOW POWER: the CPU
// drops to 80 MHz and the glass dims to a fraction of the configured brightness. Every
// service (Wi-Fi, web, audio, assistant) stays exactly as it is — only the clock and the
// light change. The first input restores 240 MHz and the standard brightness. After
// `idleOff` minutes the screen goes off (and only a physical button or the IMU brings it
// back). All of this lives in ONE place, ScreenManager: every entry point (touch, side
// buttons, IMU, the web) calls a method, nothing else touches the backlight or the flags.
//
//   OFF --(button / IMU motion)--> ON (full) --(idle >= idleDim)--> DIM (low power)
//       --(input)--> ON (full) --(idle >= idleOff)--> OFF

// Not static: the web (/api/info) reports the power state.
bool gLowPower = false;
static const uint8_t CPU_FULL_MHZ = 240;
static const uint8_t CPU_LOW_MHZ = 80;

// The single owner of the display: backlight, screen on/off and low power. The loop calls
// update() once per frame; the entry points (noteActivity, wake, sleep, setScreenOn,
// setBrightness) are called by the touch, the buttons, the IMU and the web.
struct ScreenManager {
  bool off = false;          // the glass is dark
  uint32_t offAt = 0;        // when it went off (re-wake guard)
  uint32_t lastInput = 0;    // last real activity (touch, button, PTT, talk)
  float light = 0.0f;        // smoothed backlight level (0..BACKLIGHT_MAX)
  bool dark = false;         // cached from the sensors (night), for setBrightness
  uint32_t lastUpdate = 0;   // for the time-based smoothing

  void begin() { lastInput = millis(); }

  // A real input (touch, side button, PTT, talk): also restores full CPU/brightness.
  void noteActivity(uint32_t now) {
    lastInput = now;
    if (gLowPower) enterLowPower(false, "input");
  }

  // Screen on: from a side button, the IMU or the web. Restores full power and jumps
  // the backlight straight to the target (no ~1 s fade from black).
  void wake(uint32_t now, const char *why) {
    bool wasOff = off;
    off = false;
    offAt = 0;
    lastInput = now;
    if (gLowPower) enterLowPower(false, "wake");
    if (wasOff) {
      // The panel was in display-off + sleep-in: wake it before the first frame.
      lcd.setPanelPower(true);
      light = target();
      applyBacklight(1.0f);
      WebService::setScreenState(true);  // keep /api/info's screenOn in sync
      // The screen is back. If the Wi-Fi radio had been switched off by the timeout it
      // returns now, through the usual scan/retry. If it was on but the link is not up
      // (a network that was missing), this is also the moment to try again: one retry
      // with the usual backoff. If it is connected, nothing is done.
      if (Net::radioOff()) {
        Net::radioOn();
      } else if (!Net::connected()) {
        // The screen is back and the link is not up: restart the join NOW, whatever
        // the state machine was doing (a pending backoff, a scan, a failed cycle).
        // Without this the badge can keep blinking for the whole backoff (up to
        // 300 s) after a screen-off that coincided with a dropped link.
        Net::retry();
      }
      Serial.printf("screen: on (%s)\n", why ? why : "input");
    }
  }

  // Screen off: side button, idle timeout or the web.
  void sleep(uint32_t now, const char *why) {
    if (off) return;
    off = true;
    offAt = now;
    light = 0.0f;
    if (lcd.backlight() != 0) lcd.setBacklight(0);
    // Brightness 0 alone keeps the AMOLED scanning: display-off + sleep-in is what
    // actually stops it. 240 ms of delays inside the driver, once per transition.
    lcd.setPanelPower(false);
    // Nothing is composed while the glass is dark: the CPU can drop with it. The
    // wake path (button, shake, 500 ms touch) restores 240 MHz.
    enterLowPower(true, "sleep");
    WebService::setScreenState(false);  // keep /api/info's screenOn in sync
    Serial.printf("screen: off (%s)\n", why ? why : "");
    Metrics::log("power", "screen off");
  }

  // Web /api/screen: on/off.
  void setScreenOn(bool on) {
    if (on) wake(millis(), "web");
    else sleep(millis(), "web");
  }

  // Web /api/levels or the device: brightness 20..100. Applies immediately, so the
  // slider feels live instead of ramping over a second.
  void setBrightness(uint8_t pct) {
    settings.brightness = (uint8_t)constrain((int)pct, 20, 100);
    if (!off) {
      light = target();
      applyBacklight(1.0f);
    }
  }

  // One call per frame: the idle transitions (low power, then screen off) and the
  // backlight. Idempotent: safe to call from every branch of the loop.
  void update(uint32_t now, const SensorState &s) {
    dark = s.dark;
    uint32_t dt = lastUpdate ? (now - lastUpdate) : 16;
    if (dt > 200) dt = 200;   // clamp after a stall, so the ramp does not jump
    lastUpdate = now;
    // Signed on purpose: a wake can be stamped a few ms *after* this frame's `now`
    // (the web task calls millis() while the frame is still running). With unsigned
    // math that "negative" age wrapped to ~2^32 and the screen went off on the frame
    // after every remote wake ("idle: 4294967 s").
    int32_t idleSigned = (int32_t)(now - lastInput);
    uint32_t idleFor = idleSigned > 0 ? (uint32_t)idleSigned : 0;
    uint32_t dimMs = settings.idleDimMs();
    uint32_t offMs = settings.idleOffMs();
    if (!gLowPower && dimMs && idleFor >= dimMs) enterLowPower(true, "idle");
    if (offMs && idleFor >= offMs) {
      // The seconds of idleness, on the serial: the threshold alone does not say
      // whether the timer restarted (it must, on every wake).
      if (!off) Serial.printf("idle: %lu s idle, threshold %lu s\n", (unsigned long)(idleFor / 1000),
                              (unsigned long)(offMs / 1000));
      sleep(now, "idle");
    }
    applyBacklight(smoothK(dt));
  }

 private:
  // The backlight target for the current state (brightness, night, sleep, low power).
  float target() const {
    float top = BACKLIGHT_MAX * settings.brightness / 100.0f;
    float want = top;
    if (brain.activity() == Brain::SLEEPING) want = fminf(top, BACKLIGHT_ASLEEP);
    else if (brain.night() || dark) want = fminf(top, BACKLIGHT_DARK_ROOM);
    if (gLowPower) want = fmaxf(14.0f, want * 0.45f);
    return want;
  }

  // Time-based smoothing factor: ~90 ms time constant, frame-rate independent.
  static float smoothK(uint32_t dt) { return 1.0f - expf(-(float)dt / 90.0f); }

  void applyBacklight(float k) {
    if (off) {
      light = 0.0f;
      if (lcd.backlight() != 0) lcd.setBacklight(0);
      return;
    }
    light += (target() - light) * k;
    uint8_t level = (uint8_t)(light + 0.5f);
    if (level != lcd.backlight()) lcd.setBacklight(level);
  }

  void enterLowPower(bool on, const char *why) {
    if (on == gLowPower) return;
    gLowPower = on;
    setCpuFrequencyMhz(on ? CPU_LOW_MHZ : CPU_FULL_MHZ);
    Serial.printf("power: %s, cpu %u MHz\n", why, (unsigned)(on ? CPU_LOW_MHZ : CPU_FULL_MHZ));
    Metrics::log("power", on ? "low" : "full");
    settingsScreen.invalidate();
#if MUSIC_ENABLE
    musicScreen.invalidate();
#endif
  }
};

static ScreenManager screenMgr;

// Console: `screen` reports the power state, `screen off|on` drives the panel through
// the same transitions the buttons, the idle timer and the web use. Handy to verify the
// wake paths (and the real display off/on) without waiting for the idle minutes.
static void consoleScreen(const char *arg) {
  while (*arg == ' ') arg++;
  if (!strcmp(arg, "off")) {
    screenMgr.sleep(millis(), "console");
  } else if (!strcmp(arg, "on")) {
    screenMgr.wake(millis(), "console");
  } else {
    Serial.printf("screen: %s panel %s lowpower %d cpu %u MHz bright %u%% idle %lu s dim %u min off %u min\n",
                  screenMgr.off ? "off" : "on", lcd.panelOn() ? "on" : "off", (int)gLowPower,
                  (unsigned)getCpuFrequencyMhz(), (unsigned)settings.brightness,
                  (unsigned long)((millis() - screenMgr.lastInput) / 1000),
                  (unsigned)Settings::IDLE_DIM_MIN[settings.idleDim % Settings::IDLE_DIM_COUNT],
                  (unsigned)Settings::IDLE_OFF_MIN[settings.idleOff % Settings::IDLE_OFF_COUNT]);
  }
}

// Debounce one side button and report the generic shell events plus the two
// Game Boy-specific events: A/B for a press shorter than one second, HOME at
// one second. The generic long threshold remains 500 ms for every other app.
static void pollSideButton(SideButton &b, bool raw, uint32_t now, bool &shortEvt, bool &longEvt,
                           bool &veryLongEvt, bool &gbcShortEvt, bool &gbcHomeEvt) {
  shortEvt = longEvt = veryLongEvt = gbcShortEvt = gbcHomeEvt = false;
  if (raw != b.raw) {
    b.raw = raw;
    b.rawChangeMs = now;
  }
  if ((now - b.rawChangeMs) < PHYS_DEBOUNCE_MS) return;  // still bouncing
  if (raw != b.stable) {
    b.stable = raw;
    if (b.stable) {
      b.pressStart = now;
      b.longSent = false;
      b.gbcHomeSent = false;
      b.veryLongSent = false;
      b.active = true;
    } else {
      const uint32_t heldMs = now - b.pressStart;
      if (b.active && !b.longSent && heldMs < LAUNCHER_LONG_MS) shortEvt = true;
      if (b.active && heldMs < GBC_HOME_LONG_MS) gbcShortEvt = true;
      b.active = false;
    }
  }
  // Generic long press fires once, while still held, at the threshold.
  if (b.stable && b.active && !b.longSent && (now - b.pressStart) >= LAUNCHER_LONG_MS) {
    longEvt = true;
    b.longSent = true;
  }
  // The Game Boy page deliberately waits longer: <1 s is A/B, >=1 s is HOME.
  if (b.stable && b.active && !b.gbcHomeSent && (now - b.pressStart) >= GBC_HOME_LONG_MS) {
    gbcHomeEvt = true;
    b.gbcHomeSent = true;
  }
  if (b.stable && b.active && !b.veryLongSent && (now - b.pressStart) >= 1500) {
    veryLongEvt = true;
    b.veryLongSent = true;
  }
}

// A setting changed on the glass (or at start, for all of them).
static void applySetting(SettingsScreen::Item item) {
  switch (item) {
    case SettingsScreen::VOLUME:
      // The face volume: it must not stomp on the MP3 volume while a song plays.
      if (!WebService::isMusic()) codec.setVolume(settings.volume);
      player.chirp(CH_BLIP);  // to hear the new level
      break;
    case SettingsScreen::VOICE: gemini.setVoice(settings.voiceName()); break;
    case SettingsScreen::WIFI:
      settingsScreen.close();
      wifiSetup.open();
      break;
    case SettingsScreen::WAKE: wakeWord.setEnabled(settings.wakeWord); break;
    case SettingsScreen::SOUNDS: talk.setSounds(settings.sounds); break;
    case SettingsScreen::AUTONOMOUS: brain.setAutonomous(settings.autonomous); break;
    case SettingsScreen::IMU: brain.setImuEnabled(settings.imuEnabled); break;
    case SettingsScreen::AUDIO: brain.setAudioEnabled(settings.audioEnabled); break;
    case SettingsScreen::TALK_END: gemini.setIdleEndMs(settings.talkEndMs()); break;
    case SettingsScreen::CSV:
      Metrics::setEnabled(settings.csvLog);
      Serial.printf("settings: csv %s\n", settings.csvLog ? "on" : "off");
      break;
    case SettingsScreen::BLE:
      // The BLE stack costs ~64 KB of internal RAM and it cannot share the heap with the
      // web server: that pairing left 1 KB free and the device aborted. Turning BLE on
      // therefore means a reboot in BLE mode (the web stays off until BLE is off again).
      if (settings.bleEnabled) {
        if (Ble::started()) {
          Ble::startAdvertising();
        } else {
          settings.save();  // the flag must survive the restart
          Serial.println("settings: ble on, rebooting into BLE mode");
          gRebootRequested = true;
        }
      } else {
        // The radio can refuse to stop (a scan is running): the flag then stays on,
        // because the radio IS on.
        if (!Ble::end()) {
          settings.bleEnabled = true;
          Serial.println("settings: ble off refused (a scan is running)");
        } else {
          settings.save();
        }
      }
      Serial.printf("settings: ble %s\n", Ble::stateName());
      break;
    case SettingsScreen::BRIGHTNESS: screenMgr.setBrightness(settings.brightness); break;
    case SettingsScreen::LANG:
      // Changed from the web: the glass follows on the next frame.
      langSet(settings.lang);
      settingsScreen.invalidate();
      launcher.invalidate();  // the app names are translated too
      break;
    case SettingsScreen::WIFI_SLEEP:
      // The modem sleep preference lives in Net: reloading the settings applies it
      // without a reboot (the same path the web's "apply" uses).
      Net::reloadFromSettings();
      Serial.printf("settings: wifi sleep %s\n", settings.wifiSleep ? "on" : "off");
      break;
    default: break;
  }
}

#if MUSIC_ENABLE
// The player's volume: a short press on a side button, while the player is open.
// It is the MP3 volume, not the face one: they are two different things.
static void musicVolume(int delta) {
  settings.mp3Volume = (uint8_t)constrain((int)settings.mp3Volume + delta, 0, 100);
  WebService::setMusicVolume(settings.mp3Volume);
  player.chirp(CH_BLIP);  // to hear the new level
}
#endif

// Apply settings coming from the web UI (the web works on the live object, so this is
// usually the same object: the copy is skipped).
static void applyWebSettings(const Settings &s) {
  if (&s != &settings) settings = s;
  applySetting(SettingsScreen::VOLUME);
  applySetting(SettingsScreen::VOICE);
  applySetting(SettingsScreen::WAKE);
  applySetting(SettingsScreen::SOUNDS);
  applySetting(SettingsScreen::AUTONOMOUS);
  applySetting(SettingsScreen::IMU);
  applySetting(SettingsScreen::AUDIO);
  applySetting(SettingsScreen::TALK_END);
  applySetting(SettingsScreen::CSV);
  applySetting(SettingsScreen::LANG);  // the glass language, changed from the page
  // The MP3 has its own volume: if a song is playing, that is the one on the codec.
  if (WebService::isMusic()) codec.setVolume(settings.mp3Volume);
  // The lists (Wi-Fi networks, news sources) are settings too: a save from the web's
  // config editor can change them, and the services must pick the new values up now.
  Net::reloadFromSettings();
  // The pages cache their furniture: a change from the web must redraw them (the status
  // bar reads `settings` every frame, a list does not).
  settingsScreen.invalidate();
#if MUSIC_ENABLE
  musicScreen.invalidate();
#endif
#if NEWS_ENABLE
  newsScreen.invalidate();
#endif
#if STREAM_ENABLE
  streamScreen.invalidate();
#endif
  Serial.println("web: settings applied");
}

// Fast path for the levels (the three sliders of the top bar): only the volume,
// the brightness and the MP3 volume. It must be quick, so it does not re-read and
// re-apply the whole settings set.
static void applyLevels(const Settings &s) {
  settings.volume = s.volume;
  settings.mp3Volume = s.mp3Volume;
  screenMgr.setBrightness(s.brightness);  // sets settings.brightness + applies it now
  // The codec follows the source that is playing: the MP3 has its own level.
  if (WebService::isMusic()) codec.setVolume(settings.mp3Volume);
  else codec.setVolume(settings.volume);
  // The two screens cache their furniture: let them redraw the changed value.
  settingsScreen.invalidate();
#if MUSIC_ENABLE
  musicScreen.invalidate();
#endif
}

// The screen switch from the web: the same thing as a short press on BOOT.
static void applyScreen(bool on) { screenMgr.setScreenOn(on); }

// =====================================================================================
// THE APP TABLE
//
// One row per app: identity, shape of the page, lifecycle, input. The shell (below)
// walks this table; adding an app is one row here plus the class.
//
// The table is the only place that knows how the screens are driven: each screen
// keeps its own class and its own idiom (moveCursor vs move, toggle vs zoomBy), the
// adapters below translate that to the one contract in app/App.h.
// =====================================================================================
static bool appActiveInfo() { return brain.showInfo(); }
static InfoScreen::InfoData infoData(uint32_t now);  // defined below, used by the table
static void appOpenInfo() {
  // Asleep the face would refuse the page: wake it first, then show it.
  if (brain.activity() == Brain::SLEEPING) brain.force(EX_NORMAL, 1500);
  brain.requestInfo("launcher", 0);  // no timeout: it stays until the user goes back
}
static void appCloseInfo() { brain.dismissInfo(); }
static void appUpdateInfo(const SensorState &, uint32_t) {}
static void appDrawInfo(Canvas &c, uint32_t now) {
  InfoScreen::InfoData d = infoData(now);
  InfoScreen::draw(c, sensors.state(), (now - infoSince) * 0.001f, d);
}
static bool appKeyInfo(AppKey k) {
  if (k == KEY_OK) { brain.dismissInfo(); return true; }
  return false;
}

static bool appActiveSettings() { return settingsScreen.active(); }
static void appOpenSettings() { settingsScreen.open(); }
static void appCloseSettings() { settingsScreen.close(); }  // saves
static void appUpdateSettings(const SensorState &s, uint32_t now) { settingsScreen.update(s, now); }
static void appDrawSettings(Canvas &c, uint32_t now) { settingsScreen.draw(c, now); }
static bool appKeySettings(AppKey k) {
  if (k == KEY_LEFT) settingsScreen.moveCursor(-1);
  else if (k == KEY_RIGHT) settingsScreen.moveCursor(1);
  else if (k == KEY_UP) settingsScreen.moveCursor(-1);
  else if (k == KEY_DOWN) settingsScreen.moveCursor(1);
  else if (k == KEY_OK) settingsScreen.activateCursor(1);
  else return false;
  return true;
}

static bool appActiveAssistant() { return assistantScreen.active(); }
static void appOpenAssistant() { assistantScreen.open(); }
static void appCloseAssistant() { assistantScreen.close(); }
static void appUpdateAssistant(const SensorState &s, uint32_t now) { assistantScreen.update(s, now); }
static void appDrawAssistant(Canvas &c, uint32_t now) { assistantScreen.draw(c, now); }
static bool appKeyAssistant(AppKey k) {
  if (k == KEY_LEFT || k == KEY_UP) assistantScreen.move(-1);
  else if (k == KEY_RIGHT || k == KEY_DOWN) assistantScreen.move(1);
  else if (k == KEY_OK) assistantScreen.activate();
  else return false;
  return true;
}

#if MUSIC_ENABLE
static bool appActiveMusic() { return musicScreen.active(); }
static void appOpenMusic() { musicScreen.open(); }
static void appCloseMusic() {
  musicScreen.close();  // stops the song
  musicScreen.release();
  WebService::musicRelease();  // the decoder is a resource of the player: 8 KB back
}
static void appUpdateMusic(const SensorState &s, uint32_t now) { musicScreen.update(s, now); }
static void appDrawMusic(Canvas &c, uint32_t now) { musicScreen.draw(c, now); }
static bool appKeyMusic(AppKey k) {
  if (k == KEY_LEFT) musicScreen.prev();
  else if (k == KEY_RIGHT) musicScreen.next();
  else if (k == KEY_OK) musicScreen.toggle();
  else if (k == KEY_UP) musicVolume(-10);
  else if (k == KEY_DOWN) musicVolume(10);
  else return false;
  return true;
}
#endif

#if GALLERY_ENABLE
static bool appActiveGallery() { return galleryScreen.active(); }
static void appOpenGallery() { galleryScreen.open(); }
static void appCloseGallery() {
  galleryScreen.close();
  galleryScreen.release();
}
static void appUpdateGallery(const SensorState &s, uint32_t now) { galleryScreen.update(s, now); }
static void appDrawGallery(Canvas &c, uint32_t now) { galleryScreen.draw(c, now); }
static bool appKeyGallery(AppKey k) {
  if (k == KEY_LEFT) galleryScreen.prev();
  else if (k == KEY_RIGHT) galleryScreen.next();
  else if (k == KEY_OK) galleryScreen.toggle();  // slideshow
  else if (k == KEY_UP) galleryScreen.zoomBy(-1);
  else if (k == KEY_DOWN) galleryScreen.zoomBy(1);
  else return false;
  return true;
}
#endif

#if GAMEBOY_ENABLE
// The GBC page owns the whole glass (its pad sits where the button bar would be)
// and reads the raw touch point in update(). The glass-third keys are consumed
// but mean nothing while a game is running. BOOT/PWR are A/B; a one-second
// hold is handled by the shell as HOME and is not consumed here.
static bool appActiveGbc() { return gbcScreen.active(); }
static void appOpenGbc() { gbcScreen.open(); }
static void appCloseGbc() { gbcScreen.close(); }
static void appUpdateGbc(const SensorState &s, uint32_t now) {
  gbcScreen.update(s, now);
  // A game in progress keeps the glass awake. The idle timer would otherwise stop the
  // emulator (the loop skips a dark screen) and, a few minutes later, the radio would
  // go off too: the robot would disappear in the middle of the game.
  if (gbcScreen.running()) screenMgr.noteActivity(now);
}
static void appDrawGbc(Canvas &c, uint32_t now) { gbcScreen.draw(c, now); }
static bool appKeyGbc(AppKey k) {
  // Long press is the shell's "home"; do NOT consume it here.
  if (k == KEY_BACK) return false;
  // BOOT/PWR are the physical A/B buttons while the Game Boy page is active.
  if (k == KEY_UP) {
    gbcScreen.sideButton(true);
    return true;
  }
  if (k == KEY_DOWN) {
    gbcScreen.sideButton(false);
    return true;
  }
  // The three glass buttons (LEFT/OK/RIGHT) live UNDER the D-pad of this page:
  // a finger on the pad would fire them as well, so they are swallowed and the
  // page reads the touch point itself. The web drives the same page through
  // the API commands (up/down/load), not through these keys.
  return true;
}
#endif

static bool appActiveDiag() { return diagScreen.active(); }
static void appOpenDiag() { diagScreen.open(); }
static void appCloseDiag() { diagScreen.close(); }
static void appUpdateDiag(const SensorState &s, uint32_t now) { diagScreen.update(s, now); }
static void appDrawDiag(Canvas &c, uint32_t now) { diagScreen.draw(c, now); }
static bool appKeyDiag(AppKey k) {
  if (k == KEY_LEFT || k == KEY_UP) diagScreen.move(-1);
  else if (k == KEY_RIGHT || k == KEY_DOWN) diagScreen.move(1);
  // Read-only page: nothing to confirm.
  else return false;
  return true;
}

static bool appActiveWifi() { return wifiSetup.active(); }
static void appOpenWifi() { wifiSetup.open(); }
static void appCloseWifi() { wifiSetup.cancel(); }
static void appUpdateWifi(const SensorState &s, uint32_t now) { wifiSetup.update(s, now); }
static void appDrawWifi(Canvas &c, uint32_t now) { wifiSetup.draw(c, now); }
static bool appKeyWifi(AppKey k) {
  // The keyboard and the list are touch-driven: the glass thirds mean nothing here.
  // It does not take BACK either, so a long press closes the page (the shell's home).
  (void)k;
  return false;
}

#if STREAM_ENABLE
// ---- the camera page ----------------------------------------------------------------
static bool appActiveStream() { return streamScreen.active(); }
static void appOpenStream() { streamScreen.open(); }
static void appCloseStream() { streamScreen.close(); }
static void appUpdateStream(const SensorState &s, uint32_t now) { streamScreen.update(s, now); }
static void appDrawStream(Canvas &c, uint32_t now) { streamScreen.draw(c, now); }
static bool appKeyStream(AppKey k) {
  if (streamScreen.playing()) {
    streamScreen.stopPlay();  // any key stops the picture
    return true;
  }
  if (k == KEY_LEFT || k == KEY_UP) streamScreen.move(-1);
  else if (k == KEY_RIGHT || k == KEY_DOWN) streamScreen.move(1);
  else if (k == KEY_OK) streamScreen.play();
  else return false;
  return true;
}
#endif
static bool appActiveLauncher() { return launcher.active(); }

#if NEWS_ENABLE
// ---- the news page ------------------------------------------------------------------
static bool appActiveNews() { return newsScreen.active(); }
static void appOpenNews() { newsScreen.open(); }
static void appCloseNews() { newsScreen.close(); }
static void appUpdateNews(const SensorState &s, uint32_t now) { newsScreen.update(s, now); }
static void appDrawNews(Canvas &c, uint32_t now) { newsScreen.draw(c, now); }
static bool appKeyNews(AppKey k) {
  if (k == KEY_LEFT || k == KEY_UP) newsScreen.move(-1);
  else if (k == KEY_RIGHT || k == KEY_DOWN) newsScreen.move(1);
  else if (k == KEY_OK) newsScreen.requestRefresh();
  else return false;
  return true;
}
#endif

static void appOpenLauncher() { launcher.open(); }
static void appCloseLauncher() { launcher.close(); }
static void appUpdateLauncher(const SensorState &s, uint32_t now) { launcher.update(s, now); }
static void appDrawLauncher(Canvas &c, uint32_t now) { launcher.draw(c, now); }
static bool appKeyLauncher(AppKey k) {
  if (k == KEY_LEFT || k == KEY_UP) launcher.move(-1);
  else if (k == KEY_RIGHT || k == KEY_DOWN) launcher.move(1);
  else if (k == KEY_OK) launcher.activate();
  else return false;
  return true;
}

#if BRUCE_APPS_ENABLE
// ---- Bruce apps menu -----------------------------------------------------------
static bool appActiveBruceMenu() { return bruceAppsScreen.active(); }
static void appOpenBruceMenu() { bruceAppsScreen.open(); }
static void appCloseBruceMenu() { bruceAppsScreen.back(); }
static void appUpdateBruceMenu(const SensorState &s, uint32_t now) {
  bruceAppsScreen.update(s, now);
}
static void appDrawBruceMenu(Canvas &c, uint32_t now) { bruceAppsScreen.draw(c, now); }
static bool appKeyBruceMenu(AppKey k) {
  if (k == KEY_LEFT || k == KEY_UP) bruceAppsScreen.move(-1);
  else if (k == KEY_RIGHT || k == KEY_DOWN) bruceAppsScreen.move(1);
  else if (k == KEY_OK) bruceAppsScreen.activate();
  else return false;
  return true;
}

// ---- BLE scanner ---------------------------------------------------------------
static bool appActiveBleScanner() { return bleScanner.active(); }
static void appOpenBleScanner() { bleScanner.open(); }
static void appCloseBleScanner() { bleScanner.close(); }
static void appUpdateBleScanner(const SensorState &s, uint32_t now) {
  bleScanner.update(s, now);
}
static void appDrawBleScanner(Canvas &c, uint32_t now) { bleScanner.draw(c, now); }
static bool appKeyBleScanner(AppKey k) {
  if (k == KEY_LEFT || k == KEY_UP) bleScanner.move(-1);
  else if (k == KEY_RIGHT || k == KEY_DOWN) bleScanner.move(1);
  else if (k == KEY_OK) bleScanner.activate();
  else if (k == KEY_BACK) {
    // The services view is a level: BACK leaves it. On the list the shell closes the
    // app (the long press is "home").
    if (!bleScanner.back()) return false;
  } else return false;
  return true;
}
#endif  // BRUCE_APPS_ENABLE

#if CSI_RADAR_ENABLE
// ---- Sparky-CSI Radar ----------------------------------------------------------
static bool appActiveRadar() { return CsiRadar::CsiRadarApp::active(); }
static void appOpenRadar() { CsiRadar::CsiRadarApp::open(); }
static void appCloseRadar() { CsiRadar::CsiRadarApp::close(); }
static void appUpdateRadar(const SensorState &s, uint32_t now) { CsiRadar::CsiRadarApp::update(s, now); }
static void appDrawRadar(Canvas &c, uint32_t now) { CsiRadar::CsiRadarApp::draw(c, now); }
static bool appKeyRadar(AppKey k) { return CsiRadar::CsiRadarApp::onKey(k); }
#endif  // CSI_RADAR_ENABLE

static const App kApps[] = {
    // The launcher is not in its own list: its first row used to be "App" with a green
    // robot icon, and tapping it only re-opened the page you were already on. Hidden,
    // like the Wi-Fi setup (the shell opens it with a long press / the web).
    {APP_LAUNCHER, "App", "launcher", UiKit::ICON_ANDROID, true, false, false, 0, appActiveLauncher,
     appOpenLauncher, appCloseLauncher, appUpdateLauncher, appDrawLauncher, appKeyLauncher},
#if MUSIC_ENABLE
    {APP_MUSIC, "MP3 player", "music", UiKit::ICON_MUSIC, false, false, true, 40,
     appActiveMusic, appOpenMusic, appCloseMusic, appUpdateMusic, appDrawMusic, appKeyMusic},
#endif
#if GALLERY_ENABLE
    {APP_GALLERY, "Foto", "gallery", UiKit::ICON_PHOTO, false, false, false, 33,
     appActiveGallery, appOpenGallery, appCloseGallery, appUpdateGallery, appDrawGallery,
     appKeyGallery},
#endif
#if GAMEBOY_ENABLE
    {APP_GBC, "Game Boy", "gbc", UiKit::ICON_GAME, false, false, false, 0, appActiveGbc,
     appOpenGbc, appCloseGbc, appUpdateGbc, appDrawGbc, appKeyGbc},
#endif
#if NEWS_ENABLE
    {APP_NEWS, "News", "news", UiKit::ICON_NEWS, false, false, false, 0, appActiveNews,
     appOpenNews, appCloseNews, appUpdateNews, appDrawNews, appKeyNews},
#endif
#if STREAM_ENABLE
    {APP_STREAM, "Camera", "stream", UiKit::ICON_CAMERA, false, false, false, 0,
     appActiveStream, appOpenStream, appCloseStream, appUpdateStream, appDrawStream,
     appKeyStream},
#endif
    {APP_INFO, "Informazioni", "info", UiKit::ICON_INFO, false, true, false, 0, appActiveInfo,
     appOpenInfo, appCloseInfo, appUpdateInfo, appDrawInfo, appKeyInfo},
    {APP_SETTINGS, "Impostazioni", "settings", UiKit::ICON_SETTINGS, false, true, false, 0,
     appActiveSettings, appOpenSettings, appCloseSettings, appUpdateSettings, appDrawSettings,
     appKeySettings},
    {APP_ASSISTANT, "Assistente AI", "assistant", UiKit::ICON_ASSISTANT, false, false, false, 0,
     appActiveAssistant, appOpenAssistant, appCloseAssistant, appUpdateAssistant,
     appDrawAssistant, appKeyAssistant},
    {APP_DIAGNOSTICS, "Verifica globale", "diag", UiKit::ICON_CHECK, false, false, false, 0,
     appActiveDiag, appOpenDiag, appCloseDiag, appUpdateDiag, appDrawDiag, appKeyDiag},
#if BRUCE_APPS_ENABLE
    {APP_BRUCE_MENU, "Strumenti di rete", "bruce", UiKit::ICON_NETWORK, false, false, false, 0,
     appActiveBruceMenu, appOpenBruceMenu, appCloseBruceMenu, appUpdateBruceMenu,
     appDrawBruceMenu, appKeyBruceMenu},
    {APP_BLE_SCANNER, "BLE Scanner", "ble", UiKit::ICON_NETWORK, true, false, false, 0,
     appActiveBleScanner, appOpenBleScanner, appCloseBleScanner, appUpdateBleScanner,
     appDrawBleScanner, appKeyBleScanner},
#endif
#if CSI_RADAR_ENABLE
    {APP_CSI_RADAR, "CSI Radar", "radar", UiKit::ICON_RADAR, false, false, false, 55,
     appActiveRadar, appOpenRadar, appCloseRadar, appUpdateRadar, appDrawRadar, appKeyRadar},
#endif
    // Hidden: opened from the settings screen, not from the launcher.
    {APP_WIFI, "Wi-Fi", "wifi", UiKit::ICON_NETWORK, true, true, false, 0, appActiveWifi,
     appOpenWifi, appCloseWifi, appUpdateWifi, appDrawWifi, appKeyWifi},
};
static const int kAppCount = (int)(sizeof(kApps) / sizeof(kApps[0]));

// Only one app at a time: everything else goes back to the face.
static void closeAllApps() {
  for (int i = 0; i < kAppCount; i++)
    if (kApps[i].isActive()) kApps[i].onClose();
  launcher.close();
  brain.dismissInfo();
}

static void openApp(AppId id) {
  // Any request that names an app is input, also when the app is already open: the
  // power timers must not fire in the middle of a remote command (the glass went dark
  // the moment a stream was started from the page).
  screenMgr.noteActivity(millis());  // records the activity and restores low power
  // Re-opening the page already on the glass must not close and reopen it: for the
  // player that meant stop the song and release the decoder (POST /api/app/music on an
  // open player killed the music a few seconds after "play").
  const App *cur = AppRegistry::find(id);
  if (cur && cur->isActive()) return;
  closeAllApps();
  const App *app = AppRegistry::find(id);
  if (app && app->onOpen) app->onOpen();
}

#ifdef EMULATOR
// A hook for the host emulator's script: open a page by its API path ("gbc"),
// so the automated runs reach it without touching the face.
bool emuOpenApp(const char *apiPath) {
  const App *app = AppRegistry::find(apiPath);
  if (!app) return false;
  openApp(app->id);
  return true;
}
#endif

// Every frame goes out through here: the status bar (battery, network, activity, power)
// is on top of whatever page is being drawn.
static void pushFrame(Canvas &c, bool chrome = true, const BatteryState *b = nullptr, bool face = false) {
  uint32_t t = micros();
  // `chrome` is false on the gallery full screen: the photo is meant to be alone on the
  // glass. `face` is true on the home: only there the bar also has the battery (a page
  // has its title in that half).
  if (chrome) {
    static BatteryState none;
    StatusBar::draw(c, b ? *b : none, face, millis());
  }
  lcd.push(c);
  Perf::add(Perf::S_PUSH, micros() - t);
  Perf::tick(millis());
}

// The three touch buttons at the bottom of the glass: previous, confirm, next.
// They are the way to drive every menu without touching the list itself.
// `visible` is false on the home page: there the touch areas stay active but
// nothing is drawn, and the confirm button does not exist at all.
// `mode` selects the glyphs: 0 = menu (arrows + check), 1 = music player (transport),
// 2 = gallery (arrows + play/stop for the slideshow). `playing` is the state the centre
// glyph shows: the song is on (mode 1) or the slideshow is running (mode 2).
static void drawTouchButtons(Canvas &c, TouchButton hot, bool visible, int mode = 0, bool playing = false) {
  if (!visible) return;
  // Modern dock bar at the bottom: three wide pill buttons matching the three touch
  // thirds (Touch::hitButton), so the visual target matches the actual tap zone.
  const float barTop = Canvas::fromPxY((float)(LCD_HEIGHT - BTN_BAR_HEIGHT));
  const float barH = Canvas::fromPxY((float)LCD_HEIGHT) - barTop;
  c.fillRect(0.0f, barTop, UiTheme::W, barH, Paint(UiTheme::SURFACE, 0.96f));
  c.fillRect(0.0f, barTop, UiTheme::W, 0.45f, Paint(UiTheme::LINE, 0.85f));

  const float half = BTN_ICON / (2.0f * FU_PX);
  const float pillW = 35.0f;
  const float pillH = 15.6f;
  const float d = half * 0.52f;      // glyph size
  const float rad = 4.2f;            // pill corner radius

  struct Btn {
    int16_t px;
    TouchButton id;
  };
  const Btn btns[3] = {{BTN_LEFT_X, BTN_LEFT}, {BTN_MID_X, BTN_OK}, {BTN_RIGHT_X, BTN_RIGHT}};

  for (int i = 0; i < 3; i++) {
    float x = Canvas::fromPxX(btns[i].px);
    float y = Canvas::fromPxY(BTN_Y);
    bool on = (hot == btns[i].id);
    Rgb ink = on ? UiTheme::ACCENT : UiTheme::TEXT;

    c.fillRoundRect(x - pillW * 0.5f, y - pillH * 0.5f, pillW, pillH, rad,
                    Paint(on ? UiTheme::ROW_SEL : UiTheme::ROW, 0.95f));
    c.roundRect(x - pillW * 0.5f, y - pillH * 0.5f, pillW, pillH, rad, 0.55f,
                Paint(on ? UiTheme::ACCENT : UiTheme::LINE, on ? 0.95f : 0.65f));

    if (mode == 1) {
      // Transport: |<   play/pause   >|
      if (btns[i].id == BTN_LEFT) {
        c.fillRect(x - d * 0.75f, y - d * 0.70f, half * 0.26f, d * 1.40f, Paint(ink, 0.95f));
        c.fillTriangle(x + d * 0.50f, y - d * 0.70f, x + d * 0.50f, y + d * 0.70f, x - d * 0.35f, y,
                       Paint(ink, 0.95f));
      } else if (btns[i].id == BTN_RIGHT) {
        c.fillTriangle(x - d * 0.50f, y - d * 0.70f, x - d * 0.50f, y + d * 0.70f, x + d * 0.35f, y,
                       Paint(ink, 0.95f));
        c.fillRect(x + d * 0.50f, y - d * 0.70f, half * 0.26f, d * 1.40f, Paint(ink, 0.95f));
      } else if (playing) {
        c.fillRect(x - d * 0.42f, y - d * 0.70f, half * 0.30f, d * 1.40f, Paint(ink, 0.95f));
        c.fillRect(x + d * 0.12f, y - d * 0.70f, half * 0.30f, d * 1.40f, Paint(ink, 0.95f));
      } else {
        c.fillTriangle(x - d * 0.45f, y - d * 0.75f, x - d * 0.45f, y + d * 0.75f, x + d * 0.75f, y,
                       Paint(ink, 0.95f));
      }
      continue;
    }
    if (mode == 2) {
      // Gallery: arrows on the sides, play/stop of the slideshow in the middle.
      if (btns[i].id == BTN_LEFT) {
        c.fillTriangle(x + d, y - d, x + d, y + d, x - d, y, Paint(ink, on ? 1.0f : 0.85f));
      } else if (btns[i].id == BTN_RIGHT) {
        c.fillTriangle(x - d, y - d, x - d, y + d, x + d, y, Paint(ink, on ? 1.0f : 0.85f));
      } else if (playing) {
        c.fillRect(x - d * 0.55f, y - d * 0.55f, half * 0.77f, d * 1.10f, Paint(ink, 0.95f));
      } else {
        c.fillTriangle(x - d * 0.45f, y - d * 0.75f, x - d * 0.45f, y + d * 0.75f, x + d * 0.75f, y,
                       Paint(ink, 0.95f));
      }
      continue;
    }

    if (btns[i].id == BTN_LEFT) {
      c.fillTriangle(x + d, y - d, x + d, y + d, x - d, y, Paint(ink, on ? 1.0f : 0.85f));
    } else if (btns[i].id == BTN_RIGHT) {
      c.fillTriangle(x - d, y - d, x - d, y + d, x + d, y, Paint(ink, on ? 1.0f : 0.85f));
    } else {
      c.thickLine(x - d * 0.80f, y + d * 0.05f, x - d * 0.15f, y + d * 0.70f, half * 0.24f, Paint(ink, 0.95f));
      c.thickLine(x - d * 0.15f, y + d * 0.70f, x + d * 0.85f, y - d * 0.65f, half * 0.24f, Paint(ink, 0.95f));
    }
  }
}

// The error of the chain in a few words: the balloon is small and the device speaks, so a
// technical message ("voice http 400") would be read out loud and understood by nobody.
static const char *shortError(const char *e) {
  if (!e || !e[0]) return "";
  if (!strncmp(e, "voice http 400", 14)) return "non ho sentito nulla";
  if (!strncmp(e, "voice http 401", 14) || !strncmp(e, "voice http 403", 14)) return "server non autorizzato";
  if (!strncmp(e, "voice http 404", 14)) return "server non trovato";
  if (!strncmp(e, "voice http 5", 12)) return "server non disponibile";
  if (!strncmp(e, "voice http", 10)) return "il server non risponde";
  if (!strncmp(e, "registrazione troppo corta", 25)) return "troppo breve";
  if (!strncmp(e, "microfono spento", 16)) return "microfono spento";
  if (!strncmp(e, "nessuna risposta", 16)) return "nessuna risposta";
  if (!strncmp(e, "timeout", 7)) return "tempo scaduto";
  return "errore";
}

// The text of the speech balloon: the act copies at most Acts::SAY_TEXT_MAX
// characters (and lays them out on pages of two or three rows), while the font has no
// line break, so the newlines and the control characters become spaces.
// When the answer has an audio, the letters follow the voice: the speed comes from
// the real length of the audio, so the text is read at the same rhythm.
static void sayBalloon(const char *text) {
  char buf[Acts::SAY_TEXT_MAX + 1];
  size_t n = 0;
  for (const char *p = text; p && *p && n < sizeof(buf) - 1; p++) {
    unsigned char c = (unsigned char)*p;
    if (c < 0x20 || c == 0x7F) c = ' ';
    buf[n++] = (char)c;
  }
  buf[n] = 0;
  Acts::setText(buf);
  uint32_t audioMs = WebService::voiceAudioMs();
  uint32_t startMs = WebService::voiceAudioStartMs();
  Acts::SayLayout L = Acts::sayLayout(nullptr);
  if (audioMs > 300 && L.chars > 0) {
    // The letters are written while the audio plays: a bit faster than the voice.
    float audioSec = (float)audioMs / 1000.0f;
    // The voice has already been playing since the first sample: the letters start
    // where it is, not from the beginning (that was the little delay of the text).
    float sync = 0.0f;
    if (startMs) {
      uint32_t elapsed = millis() - startMs;
      if (elapsed > audioMs) elapsed = audioMs;
      sync = (float)elapsed / 1000.0f;
    }
    float cps = (float)L.chars / fmaxf(0.5f, audioSec - 0.25f);
    if (cps > 40.0f) cps = 40.0f;
    if (cps < 4.0f) cps = 4.0f;
    Acts::setSayTiming(cps, audioSec + 0.2f, 0.05f);
    Acts::setSaySync(sync);
    // The numbers of the sync, on the serial: they say where the voice is inside the
    // audio (speechStart/End are the offsets of the real voice, silence excluded).
    Serial.printf("say: audio=%ums speech=%ums..%ums cps=%.1f sync=%.2fs chars=%u\n", (unsigned)audioMs,
                  (unsigned)WebService::voiceSpeechStartMs(), (unsigned)WebService::voiceSpeechEndMs(),
                  cps, sync, (unsigned)L.chars);
  } else {
    Acts::setSayTiming(0.0f, -1.0f);  // the default speed, the duration from the text
    Acts::setSaySync(0.0f);
  }
  brain.say(buf);
}

// -------------------------------------------------------------------------------------
// What a glass key means when the app under it did not use it. The rule is the one of
// InputMap, written once: on the face the three thirds are the conversation (left stops
// it, the right one records, the centre toggles it); inside an app the right third is
// still the assistant — it is a service, it does not need the face — and the others do
// nothing (the app had its chance and said no).
static void shellDefaultKey(AppKey key, bool onFace) {
  switch (InputMap::meaning(key)) {
    case InputMap::Meaning::PREV:
      if (onFace && talk.active()) talk.stop();
      break;

    case InputMap::Meaning::NEXT:
      if (!onFace) {
        talk.start("right button");
      }
      // On the face the right button is the push-to-talk: it is a hold, not a
      // click, so it is handled by the PTT phase machine in the loop.
      break;

    case InputMap::Meaning::CONFIRM:
      if (!onFace) break;
      if (talk.active()) talk.stop();
      else talk.start("centre button");
      break;

    default:
      break;  // HOME is the long press, not a glass third
  }
}

static void drawVoiceHud(Canvas &c, uint32_t nowMs) {
  // Only the busy dot: the push-to-talk feedback is the microphone icon in the bottom bar
  // (MicIcon), lit while the recording is on. Nothing new is drawn on top of the pages.
  if (WebService::voiceBusy() || WebService::chatBusy()) {
    float a = 0.35f + 0.65f * (0.5f + 0.5f * sinf((float)nowMs * 0.012f));
    const float rx = UiTheme::W - UiTheme::MARGIN - 12.0f;
    c.fillCircle(rx, UiTheme::TOP + 6.0f, 2.0f, Paint(UiTheme::ACCENT, a));
  }
}

// Full-screen "now playing" face: speaker icon, animated sound waves, title.
static void drawPlaybackScreen(Canvas &c, const char *title, uint32_t nowMs) {
  c.clear();
  char t[24];
  snprintf(t, sizeof(t), "%.20s", (title && title[0]) ? title : "playing");
  c.textCentered(64, 3.0f, t, 1, Paint(INK_WHITE));
  float cx = 64, cy = 32;
  c.fillRoundRect(cx - 16, cy - 5, 8, 10, 1.5f, Paint(INK_MINT));  // speaker body
  c.fillTriangle(cx - 8, cy - 5, cx - 8, cy + 5, cx + 2, cy + 12, Paint(INK_MINT));  // cone
  c.fillTriangle(cx - 8, cy - 5, cx - 8, cy + 5, cx + 2, cy - 12, Paint(INK_MINT));
  for (int i = 0; i < 3; i++) {  // animated sound waves
    float phase = fmodf(nowMs * 0.002f + i * 0.33f, 1.0f);
    float r = 6 + phase * 14;
    c.arc(cx + 2, cy, r, -50, 50, 1.5f, Paint(INK_SKY, 1.0f - phase));
  }
  for (int i = 0; i < 5; i++) {  // playing bars
    float h = 3 + 4 * fabsf(sinf(nowMs * 0.006f + i * 1.3f));
    c.fillRoundRect(52 + i * 6, 58 - h, 3.5f, h, 1.0f, Paint(INK_MINT, 0.9f));
  }
}

// Free internal RAM in KB (0 on the emulator, which has no such heap).
static uint32_t freeInternalKb() {
#ifdef EMULATOR
  return 0;
#else
  return (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024);
#endif
}

// Everything the information page shows, read once per frame from the live objects.
// The page never invents a value: what is missing is shown as missing.
static InfoScreen::InfoData infoData(uint32_t now) {
  InfoScreen::InfoData d;
  // The Wi-Fi row is the network's NAME, the IP row its address: they were both filled
  // with Net::ip(), so the page printed the same address twice.
  d.net = Net::ssid();
  d.netOk = Net::connected();
  d.ip = Net::ip();
  d.sdMounted = SD_MMC.cardSize() > 0;
  d.sdMb = (uint32_t)(SD_MMC.cardSize() / (1024ULL * 1024ULL));
  d.fsMounted = gFsOk;
  d.fsFreeKb = gFsOk ? (uint32_t)((LittleFS.totalBytes() - LittleFS.usedBytes()) / 1024) : 0;
  d.freeKb = freeInternalKb();
  d.uptimeS = (now - gBootMs) / 1000;
  d.assistant = talk.active();
  d.build = BUILD_VERSION;
  return d;
}

// The per-app JSON of /api/app/<id>: the host knows the screens, so it is the one
// that fills the app-specific fields. The web service only adds id/title/active.
//
// The one field every app has is "state": a word that says what the page is doing
// ("closed" when it is not on the glass, "playing"/"paused" for the player, and so on).
// The web reads that one field to know whether the glass is where it should be, without
// learning the vocabulary of every screen.
static void appJson(const App &app, JsonObject out) {
#if CSI_RADAR_ENABLE
  if (app.id == APP_CSI_RADAR) {
    CsiRadar::CsiRadarApp::json(out);
    return;
  }
#endif
#if BRUCE_APPS_ENABLE
  if (app.id == APP_BLE_SCANNER) {
    // The radio is a device, not a page: its state is true even when the page is
    // closed (the web reads it to know whether the radio is up, and to collect the
    // result of an inspection it asked for).
    bleScanner.json(out);
    out["page"] = app.isActive() ? "open" : "closed";
    if (!app.isActive()) out["state"] = "closed";
    return;
  }
#endif
  if (!app.isActive()) {
    out["state"] = "closed";  // not on the glass: nothing else is true of it
    return;
  }
  switch (app.id) {
#if MUSIC_ENABLE
    case APP_MUSIC:
      // Paused first: "playing" is true while the decoder holds the song, paused or not.
      out["state"] = WebService::musicIsPaused() ? "paused"
                   : WebService::musicIsPlaying() ? "playing"
                                                  : "stopped";
      out["playing"] = WebService::musicIsPlaying();
      out["paused"] = WebService::musicIsPaused();
      out["index"] = musicScreen.index();
      out["count"] = WebService::musicCount();
      out["track"] = WebService::musicTitle();  // not "title": that is the app's name
      out["volume"] = settings.mp3Volume;
      break;
#endif
#if GALLERY_ENABLE
    case APP_GALLERY:
      out["state"] = galleryScreen.slideshow() ? "slideshow" : "photo";
      out["index"] = galleryScreen.cursor();
      out["count"] = galleryScreen.count();
      out["slideshow"] = galleryScreen.slideshow();
      break;
#endif
#if GAMEBOY_ENABLE
    case APP_GBC:
      // The state is the one word every app answers: the page is either looking
      // for a ROM, reading one, or running it.
      out["state"] = gbcScreen.state();
      // The web tab reads this state a few times a second while its preview runs:
      // that is a live session, so it counts as activity and the glass does not
      // go dark (a dark glass stops the emulator, and a few minutes later the
      // radio goes off too: the robot would disappear in the middle of a game).
      screenMgr.noteActivity(millis());
      // The title of the ROM (not "title": that is the name of the app).
      out["gameTitle"] = gbcScreen.title();
      out["sel"] = gbcScreen.selectedRom();
      out["count"] = gbcScreen.romCount();
      out["error"] = gbcScreen.error();
      out["apu"] = gbcScreen.apuEnabled();
      out["audioFrames"] = gbcScreen.audioFrames();
      out["audioNonZeroFrames"] = gbcScreen.audioNonZeroFrames();
      out["audioPeak"] = gbcScreen.audioPeak();
      // The library: the name and the size of every ROM on the card. The files
      // themselves are not read: a card can hold hundreds of games.
      {
        JsonArray arr = out["roms"].to<JsonArray>();
        for (int i = 0; i < gbcScreen.romCount(); i++) {
          JsonObject r = arr.add<JsonObject>();
          r["name"] = gbcScreen.romNameAt(i);
          r["size"] = (uint32_t)gbcScreen.romSizeAt(i);
        }
      }
      break;
#endif
    case APP_ASSISTANT:
      out["state"] = (WebService::voiceBusy() || WebService::chatBusy()) ? "busy" : "idle";
      out["busy"] = WebService::voiceBusy() || WebService::chatBusy();
      out["hearing"] = WebService::voiceRecording();
      break;
    case APP_SETTINGS:
      out["state"] = "open";
      out["volume"] = settings.volume;
      out["brightness"] = settings.brightness;
      out["mp3Volume"] = settings.mp3Volume;
      out["voice"] = settings.voiceName();
      break;
    case APP_LAUNCHER:
      out["state"] = "launcher";
      break;
    case APP_WIFI:
      out["state"] = "setup";
      break;
#if BRUCE_APPS_ENABLE
    case APP_BRUCE_MENU:
      out["state"] = bruceAppsScreen.active() ? "open" : "closed";
      out["count"] = kBruceAppCount;
      break;
#endif
    default:
      out["state"] = "open";  // the read-only pages: open, or closed (see above)
      break;
  }
}

// The commands that are not keys: the web asks an app to do something the glass can
// do too. Today only the BLE scanner has them ("scan", "on", "off", "toggle",
// "inspect"): they all run in a task, so the web is answered at once and the glass
// keeps drawing while the radio works.
static bool appCommandHook(const char *id, const char *cmd, const String &arg, String &result) {
#if GAMEBOY_ENABLE
  // The Game Boy: the library and the buttons. Everything here is a REQUEST: the
  // loop task does the work (the card is slow, the web must not wait for it).
  if (id && cmd && strcmp(id, "gbc") == 0) {
    // The web is a remote control of the glass: a command wakes it. Without this the
    // command is silently ignored while the glass is dark (the loop task skips a dark
    // screen, so the request would never be consumed) and, some minutes later, the
    // radio would go off and the robot would answer no more.
    screenMgr.wake(millis(), "web gbc");

    // A command for a page that is not on the glass brings it back: the web is a
    // remote control, not a shortcut that leaves the glass somewhere else.
    if (!gbcScreen.active()) openApp(APP_GBC);

    const bool browsing = gbcScreen.browsing();
    // "load" is the spelling of the new API; "left/right + index" is the old one
    // and keeps working (the web of the first version used it).
    const bool oldPick = browsing && arg.length() &&
                         (strcmp(cmd, "left") == 0 || strcmp(cmd, "right") == 0);
    if (strcmp(cmd, "load") == 0 || oldPick) {
      // The index of the ROM: without one, the one that is selected.
      int idx = gbcScreen.selectedRom();
      if (arg.length()) idx = arg.toInt();
      const bool ok = gbcScreen.loadRom(idx);
      result = ok ? (String("{\"ok\":true,\"action\":\"load\",\"index\":") + String(idx) + "}")
                  : String("{\"ok\":false,\"error\":\"no such rom\"}");
      return true;
    }
    if (strcmp(cmd, "library") == 0) {
      // Back to the ROM list: on the glass it is a long press on SELECT, from the web
      // there is no "hold", so the command does the same work. The name is NOT "back":
      // "back" belongs to the shell (it closes the app, like the long press on the
      // side buttons), and the shell answers before the page is asked.
      gbcScreen.requestBack();
      result = "{\"ok\":true,\"action\":\"library\"}";
      return true;
    }
    if (strcmp(cmd, "rescan") == 0 || strcmp(cmd, "refresh") == 0) {
      // The card read again: the games that arrived since the last scan.
      gbcScreen.rescan();
      result = "{\"ok\":true,\"action\":\"rescan\"}";
      return true;
    }
    if (strcmp(cmd, "open") == 0) {
      // The page on the glass: the line above has already opened it. If the game was
      // already running it stays running (the page is not reset).
      result = "{\"ok\":true,\"action\":\"open\"}";
      return true;
    }
    if (strcmp(cmd, "back") == 0) {
      // The emulator and the old web know this name; on the device the shell takes
      // it first (it closes the app), so this branch is the fallback.
      gbcScreen.requestBack();
      result = "{\"ok\":true,\"action\":\"back\"}";
      return true;
    }
    if (strcmp(cmd, "speed") == 0) {
      // The fast-forward: 1, 3 or 6 times. Without an argument, back to normal.
      int mult = 1;
      if (arg.length()) mult = arg.toInt();
      if (mult < 1) mult = 1;
      if (mult > 6) mult = 6;
      gbcScreen.setTurbo(mult, 2000);
      result = (String("{\"ok\":true,\"action\":\"speed\",\"speed\":") + String(mult) + "}");
      return true;
    }
    // The buttons: a pulse, like a click on the glass. The browser sends a
    // click, not a held finger, so the button lasts a moment and is released.
    struct GbcCmd { const char *name; GbcButton btn; };
    static const GbcCmd kGbcButtons[] = {
      {"a", GBC_BTN_A},         {"b", GBC_BTN_B},
      {"start", GBC_BTN_START}, {"select", GBC_BTN_SELECT},
      {"up", GBC_BTN_UP},       {"down", GBC_BTN_DOWN},
      {"left", GBC_BTN_LEFT},   {"right", GBC_BTN_RIGHT},
    };
    for (const GbcCmd &b : kGbcButtons) {
      if (strcmp(cmd, b.name) == 0) {
        // In the library the four arrows move the cursor; in a game they are the
        // buttons of the cart.
        if (browsing && (b.btn == GBC_BTN_UP || b.btn == GBC_BTN_DOWN ||
                         b.btn == GBC_BTN_LEFT || b.btn == GBC_BTN_RIGHT)) {
          gbcScreen.navKey((b.btn == GBC_BTN_UP || b.btn == GBC_BTN_LEFT) ? -1 : 1);
        } else {
          gbcScreen.pulseButton(b.btn);
        }
        result = (String("{\"ok\":true,\"action\":\"") + b.name + "\"}");
        return true;
      }
    }
  }
#endif
#if CSI_RADAR_ENABLE
  if (id && cmd && strcmp(id, "radar") == 0) {
    return CsiRadar::CsiRadarApp::handleCommand(cmd, arg, result);
  }
#endif
#if BRUCE_APPS_ENABLE
  if (id && cmd && strcmp(id, "ble") == 0) {
    if (strcmp(cmd, "scan") == 0) {
      const bool ok = bleScanner.requestScan();
      result = ok ? "{\"ok\":true,\"action\":\"scan\"}" : "{\"ok\":false,\"error\":\"scan busy\"}";
      return true;
    }
    if (strcmp(cmd, "on") == 0 || strcmp(cmd, "off") == 0 || strcmp(cmd, "toggle") == 0) {
      // The switch is asynchronous: the answer says it is under way, the state comes
      // from the next /api/app/ble (or /api/ble).
      const int want = (strcmp(cmd, "on") == 0) ? 1 : (strcmp(cmd, "off") == 0 ? 0 : -1);
      // The web never asks for a restart: the page must stay reachable. The glass
      // does (the radio needs the whole heap: at the boot it starts before WiFi).
      const bool ok = bleScanner.requestToggle(want, false);
      result = ok ? "{\"ok\":true,\"action\":\"toggle\",\"queued\":true}"
                  : "{\"ok\":false,\"error\":\"busy\"}";
      return true;
    }
    if (strcmp(cmd, "inspect") == 0) {
      const bool ok = bleScanner.requestInspect(arg.c_str());
      result = ok ? "{\"ok\":true,\"action\":\"inspect\",\"queued\":true}"
                  : "{\"ok\":false,\"error\":\"busy or ble off\"}";
      return true;
    }
  }
#endif
  (void)arg;
  (void)result;
  return false;
}

#ifdef EMULATOR
// A hook for the host emulator's script: the same commands the web sends
// ("gbc:load:0", "gbc:a"), so the automated runs drive the real paths instead
// of a copy of them. The answer goes to the console, like the web's would.
// The page is named like in the web URL ("/api/app/gbc"): an empty name means
// the page that is on the glass. The lookup is by the api path, NOT by the
// active app: the launcher is the active app most of the time and a command
// meant for the Game Boy would land on it.
bool emuAppCommand(const char *apiPath, const char *cmd, const char *arg) {
  const App *app = nullptr;
  if (apiPath && apiPath[0]) app = AppRegistry::find(apiPath);
  if (!app) app = AppRegistry::active();
  if (!app || !app->apiPath || !cmd) return false;
  String result;
  const bool ok = appCommandHook(app->apiPath, cmd, String(arg ? arg : ""), result);
  if (ok) Serial.printf("emu: %s %s -> %s\n", app->apiPath, cmd, result.c_str());
  return ok;
}
#endif

// The loop task carries the pages, the status bar and the web handlers: the core's 8 KB
// were enough until the status bar joined the chain (the canary fired a second after
// boot). The core's function is weak, so this override is the whole fix.
size_t getArduinoLoopTaskStackSize(void) { return 16384; }

void setup() {
  Serial.begin(SERIAL_BAUD);
  // The serial must never be able to stop the robot. On the USB CDC a write blocks until
  // the host reads: with no monitor attached the buffer fills and every Serial.println
  // waits (measured: the frame went from 55 ms to 1.4-4 s, i.e. the board froze). With a
  // timeout of 0 the write is dropped instead of waited for, so attaching or detaching the
  // monitor only changes what is printed, not how fast the glass runs.
  Serial.setTxTimeoutMs(0);
  
  // Board-level initialization FIRST (I2C, TCA9554, display power-cycle, PMU)
  // This is CRITICAL for CO5300 display to work after warm reboot
  hwBoardInit();
  pinMode(PIN_BUTTON_BOOT, INPUT_PULLUP);  // BOOT side button, active LOW
  
  if (!canvas.begin()) Serial.println("no memory for the frame buffer");
  gLcdOk = lcd.begin();
  if (!gLcdOk) Serial.println("the display did not answer");
  lcd.setBacklight(0);
  gBootMs = millis();

// Initialize SD card (SDMMC 1-bit mode: CLK=2, CMD=1, D0=3)
// Note: SD_CS is controlled by TCA9554 expander (pin 7), set HIGH in hwBoardInit
// Must set pins first for custom pinout
#ifndef EMULATOR
  SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0);
  if (!SD_MMC.begin("/sdcard", true, true, SDMMC_FREQ_DEFAULT, 5)) {
    Serial.println("SD card mount failed (card may be absent)");
  } else {
    Serial.printf("SD card mounted: %llu MB\n", SD_MMC.cardSize() / (1024 * 1024));
  }

  // Internal flash filesystem for uploaded audio clips (Tools page).
  gFsOk = LittleFS.begin(true);
  if (!gFsOk) {
    Serial.println("LittleFS mount failed");
  } else {
    Serial.printf("LittleFS ready: %u bytes free\n", (unsigned)LittleFS.totalBytes());
  }
  Metrics::begin();
#else  // EMULATOR
  // On the desktop the "card" and the "internal flash" are two directories next to the
  // executable (sdcard/ and littlefs/, or the paths of SPARKY_EMU_SD / SPARKY_EMU_LFS).
  // Mounting them here gives the emulator the same filesystem the robot has: the games,
  // the photos and the settings are real files, and they survive a restart of the exe.
  if (!SD_MMC.begin("/sdcard", true, true, SDMMC_FREQ_DEFAULT, 5)) {
    Serial.println("sdcard/ mount failed");
  } else {
    Serial.printf("sdcard/ mounted: %llu MB\n", SD_MMC.cardSize() / (1024 * 1024));
  }
  gFsOk = LittleFS.begin(true);
  if (!gFsOk) {
    Serial.println("littlefs/ mount failed");
  } else {
    Serial.printf("littlefs/ ready: %u bytes free\n", (unsigned)LittleFS.totalBytes());
  }
#endif  // EMULATOR


  // A different personality on every start.
#ifdef EMULATOR
  uint32_t seed = (uint32_t)micros() * 2654435761u;
#else
  uint32_t seed = esp_random();
#endif

  Serial.printf("heap: %u after boot\n", (unsigned)ESP.getFreeHeap());
  sensors.begin();
  Serial.printf("heap: %u after sensors\n", (unsigned)ESP.getFreeHeap());
  face.begin(seed, EX_NORMAL);
  brain.begin(&face, seed ^ 0xB4A1u);

  // sound: codecs, I2S, the speaker queue, the microphones, the wake word, Gemini
  Serial.printf("heap: %u before settings\n", (unsigned)ESP.getFreeHeap());
  settings.load();
  langSet(settings.lang);  // before the first frame: the launcher and the pages read T()
  Serial.printf("heap: %u after settings\n", (unsigned)ESP.getFreeHeap());
  codec.begin();
  codec.setVolume(settings.volume);
  wakeWord.setEnabled(settings.wakeWord);  // before begin: off means ESP-SR is never loaded
  if (!audio.begin()) Serial.println("I2S did not start");
  // The ring of the player is the only way sound comes out: if the allocation fails,
  // NOTHING plays (voice, music, chirps) and it must be visible at boot.
  if (!player.begin(&audio, &codec)) Serial.println("player: ring allocation FAILED (no sound at all)");
  notifier.begin(&player, &brain);  // the one door to the user (queue + balloon + audio)
#if GAMEBOY_ENABLE
  // The Game Boy APU feeds the same Player queue as the voice and the music:
  // one I2S writer, one PA state, no races between two tasks.
  gbcScreen.begin(&player);
#endif
  listener.begin(&audio, &sensors);
  wakeWord.begin(&listener);
  gemini.begin(&player, &listener);
  talk.begin(&brain, &face, &sensors, &player, &listener, &gemini, &wakeWord);
  Serial.printf("heap: %u before net\n", (unsigned)ESP.getFreeHeap());
  Net::begin(&settings);  // the network service: list and last-used come from the settings
#if NEWS_ENABLE
  newsScreen.begin();  // the sources are read from /feeds.json when the page opens
#endif
#if STREAM_ENABLE
  streamScreen.begin();  // the cameras are read from /streams.json when the page opens
#endif
  // The player is wired here; the decoder task is created on the first play, not at boot:
  // it costs 8 KB of internal RAM and the player is not always open (see musicTask).
  Serial.printf("heap: %u after audio\n", (unsigned)ESP.getFreeHeap());
  WebService::attach(&player, &listener);
  // BLE last: NimBLE takes internal RAM for the controller, and it must not compete
  // with the framebuffer or the I2S DMA. It is off unless the user turns it on (a
  // phone connecting is a debug/verification door, not a default).
  // The reset reason and the BLE flag are printed: a restart in BLE mode and a crash
  // look the same from the outside (the device answers again), and only these two
  // lines tell them apart.
  Serial.printf("boot: reset %d, bleEnabled %d\n", (int)esp_reset_reason(), (int)settings.bleEnabled);
  if (settings.bleEnabled) Ble::begin();
  // The stream listens from boot (a client may connect at any time), but every buffer
  // is in PSRAM: the 322 KB frame and the 18 KB decoder cost nothing in internal RAM.
  Serial.printf("heap: %u before stream\n", (unsigned)ESP.getFreeHeap());
  VideoStream::begin();
  Serial.printf("heap: %u after stream\n", (unsigned)ESP.getFreeHeap());
  wifiSetup.begin();
  // Note: WebService::begin() is called later in loop(), once WiFi is connected.
  gemini.setVoice(settings.voiceName());
  // The Live VAD ends the turn, not the robot: the session must stay open long enough
  // for the model to answer (with 1 s it closed before the reply).
  gemini.setIdleEndMs(30000);
  talk.setSounds(settings.sounds);
  brain.setAutonomous(settings.autonomous);
  brain.setImuEnabled(settings.imuEnabled);
  brain.setAudioEnabled(settings.audioEnabled);
  settingsScreen.begin(&settings, applySetting);

  // ---- the on-glass applications -------------------------------------------------
  // The registry is what the launcher draws, what the shell dispatches to and what
  // the web API lists: one table, registered once, at the end of the setup.
  AppRegistry::begin(kApps, kAppCount);
  // The apps can ask for a restart (the BLE radio needs the whole internal heap):
  // the shell does it at the top of its loop, where the frame and the web are alive.
  AppRegistry::setRestartHook([]() { gRebootRequested = true; });
  launcher.begin(&openApp);
#if MUSIC_ENABLE
  musicScreen.begin(&settings);
#endif
#if GALLERY_ENABLE
  galleryScreen.begin();
#endif
#if BRUCE_APPS_ENABLE
  bruceAppsScreen.begin(&openApp);
#endif
#if CSI_RADAR_ENABLE
  CsiRadar::CsiRadarApp::begin();
#endif
  assistantScreen.begin(&gemini, &settings);
  DiagnosticsScreen::Sources dsrc;
  dsrc.sensors = &sensors.state();
  dsrc.codec = &codec;
  dsrc.audio = &audio;
  dsrc.gemini = &gemini;
  dsrc.displayOk = gLcdOk;
  dsrc.sdMounted = SD_MMC.cardSize() > 0;
  dsrc.sdMb = (uint32_t)(SD_MMC.cardSize() / (1024ULL * 1024ULL));
  dsrc.fsMounted = gFsOk;
  dsrc.fsKb = gFsOk ? (uint32_t)((LittleFS.totalBytes() - LittleFS.usedBytes()) / 1024) : 0;
  dsrc.bootMs = gBootMs;
  diagScreen.begin(dsrc);

  // The CSV stays on during the slow boot (the I2C timing is used to it) and then
  // follows the setting: off by default, so a tap does not queue an SD write that
  // stalls the glass. The switch is in Settings (and on the web).
  Metrics::setEnabled(settings.csvLog);
  Serial.printf("metrics: csv %s\n", settings.csvLog ? "on" : "off");
  Perf::begin();
  nextFrame = millis();
  screenMgr.begin();  // the power timers start from the end of the boot
  Serial.printf("heap: %u ready\n", (unsigned)ESP.getFreeHeap());
  Serial.println("robot ready (type 'list')");
}

// Proactive messages: the robot speaks on its own, now and then, to be company. The
// frequency is the user's (Settings → Proattività: 0 off, 1 low, 2 medium, 3 high) and
// so is the tone (persona). It never interrupts: it waits for a free glass, a lit screen
// and nothing playing, so it stays a gentle presence instead of a nuisance.
static void proactiveTick(uint32_t now) {
  uint8_t lvl = settings.proact;
  if (!lvl) return;
  if (notifier.active() || notifier.queued()) return;  // the glass is busy
  if (talk.active() || WebService::isMusic()) return;  // a conversation or music comes first
  if (screenMgr.off) return;                            // nobody is looking at a dark screen
  static const uint32_t kGapMs[4] = {0, 900000, 480000, 240000};  // 15 / 8 / 4 min
  static uint32_t lastMs = 0;
  uint32_t gap = kGapMs[lvl & 3];
  if (gap && (uint32_t)(now - lastMs) < gap) return;

  // A small set of lines per persona (0 Sparky, 1 maggiordomo, 2 semplice): the robot
  // rotates through them so it does not repeat the same sentence every time.
  static const char *kLines[3][3] = {
      {"Sono qui se ti servo!", "Ti va di fare due parole?", "Come sta andando la giornata?"},
      {"Se ha bisogno, sono a disposizione.", "Posso esserle utile in qualcosa?",
       "Mi permetto di chiederle come va."},
      {"Ciao!", "Tutto bene?", "Sono qui."},
  };
  static uint8_t idx = 0;
  const char *msg = kLines[settings.persona % 3][idx % 3];
  idx++;
  NotifierOpts o;
  o.cat = CAT_USER;  // not filtered by the system options: proactivity has its own switch
  o.tts = settings.proactTts;
  notifier.post(msg, o);
  lastMs = now;
  Serial.printf("proactive: '%s' (persona %u, tts %d)\n", msg, (unsigned)settings.persona,
                settings.proactTts ? 1 : 0);
}

void loop() {
  // A setting asked for a restart (BLE mode): do it at the top of the loop, so the
  // reboot happens even when an app is open and the frame returns early.
  if (gRebootRequested) {
    gRebootRequested = false;
    Serial.println("rebooting...");
    delay(100);
    ESP.restart();
  }
  // Feed Listener's per-frame level/floor/direction into Sensors state.
  sensors.injectAudioLevel(listener.level(), listener.floor(), listener.direction(), millis());
  readSerial();
  // The network is the first thing every frame: everything else (the web server, the
  // chat, the assistant) asks it whether the link is up. It never blocks: the join
  // is a state machine, and the radio is off when it gives up.
  Net::poll(millis());
  // The auto discovery of the voice server (mDNS): it browses the network in a task of
  // its own, so here there is only the lifecycle (the responder follows the link).
  Mdns::poll(millis());
  // A link that is not coming back must not leave the badge blinking for the whole
  // backoff (up to 300 s) while the user is looking at the glass: retry every 60 s.
  // The screen-off path returns before this, so it only runs with the glass on.
  static uint32_t lastNetRetryMs = 0;
  const uint32_t retryNowMs = millis();
  if (!Net::connected() && Net::state() == NetState::FAILED &&
      (uint32_t)(retryNowMs - lastNetRetryMs) >= 60000UL) {
    lastNetRetryMs = retryNowMs;
    Net::retry();
  }
  // The radio: the advertising goes back on the air when a client disconnects (the
  // callback only asks for it) and the stack is kept alive whatever started it.
  Ble::poll();
#if BRUCE_APPS_ENABLE
  // The page that shows the radio: the results of the tasks (the switch, the scan,
  // the inspection) are collected even when the page is closed.
  bleScanner.poll();
#endif
  // Start the resident web service once the link is up (one-shot).
  static bool webServiceStarted = false;
  static bool webSkippedLogged = false;
  if (!webServiceStarted && Net::connected()) {
    // The web is skipped only when the radio is really up: the flag alone would leave a
    // device with neither the radio nor the web (a failed Ble::begin() at boot).
    if (settings.bleEnabled && Ble::started()) {
      // BLE mode: the radio and the web server do not fit in the internal heap together
      // (measured: 63 KB for the radio + 46 KB for the Wi-Fi + 21 KB for the web = 131 KB
      // against the 127 KB of internal heap; the free heap is 18 KB with a 9.7 KB block).
      // The web waits: turning BLE off from the glass brings it back on the next frame.
      if (!webSkippedLogged) {
        Serial.println("web: off (BLE mode: the radio and the web server do not fit together)");
        webSkippedLogged = true;
      }
    } else {
      Serial.printf("heap: %u before web\n", (unsigned)ESP.getFreeHeap());
      WebService::begin(&sensors, applyWebSettings, &gemini, &codec, &player, applyLevels, applyScreen,
                        &listener, appJson);
      // The app control: the web can open/close any app, but the shell stays the owner of
      // the lifecycle (it is the one that knows what "close" releases).
      WebService::setAppControl((WebService::AppOpenFn)(openApp), (WebService::AppCloseFn)(closeAllApps));
      // The commands that are not keys (the BLE scanner's scan/inspect): the web asks
      // the app, the app works in a task and the glass keeps drawing.
      WebService::setAppCommand(appCommandHook);
      // The flag said "BLE mode" but the radio did not start: the web is up now, so the
      // flag must not send the next boot back into a mode with no radio and no web.
      if (settings.bleEnabled && !Ble::started()) {
        settings.bleEnabled = false;
        settings.save();
        Serial.println("web: the radio did not start, bleEnabled cleared");
      }
      webServiceStarted = true;
      Serial.printf("heap: %u after web\n", (unsigned)ESP.getFreeHeap());
    }
  }
#if BRUCE_APPS_ENABLE
  // Boot in BLE mode: the radio is up and the web is not, and the flag is saved, so a
  // reboot does not bring the web back. The glass has to show it: the scanner page opens
  // by itself, so the radio state is on screen and the switch that brings the web back is
  // one tap away. Without this the face looks like a device whose web broke, and the user
  // reboots in a loop (the flag survives every reboot).
  static bool bleModeShown = false;
  if (!bleModeShown && settings.bleEnabled && Ble::started()) {
    bleModeShown = true;
    openApp(APP_BLE_SCANNER);
    Serial.println("ble: mode on, the scanner page is on the glass (tap Bluetooth to bring the web back)");
  }
#endif
  // The clip keeps streaming on every loop turn (the ring must stay fed); the web
  // server itself is served once per frame, after the device work, below.
  WebService::pollPlayback(player);
  bool webPlaying = WebService::isPlaying();
  static bool wasWebPlaying = false;
  if (webPlaying != wasWebPlaying) {
    brain.setPlaybackHold(webPlaying);  // headphones act while a clip plays
    wasWebPlaying = webPlaying;
  }
  // The answer of the assistant: the flag lasts until the audio is really over, so
  // the robot does not hear its own voice and the balloon stays on the glass.
  static uint32_t voiceAnswerAt = 0;
  if (WebService::voicePlaying()) {
    if (!voiceAnswerAt) voiceAnswerAt = millis();
    // The player is silent for a while after the last sample: the answer is over.
    if (!player.playing() && (uint32_t)(millis() - voiceAnswerAt) > 800) {
      WebService::voiceAnswerDone();
      voiceAnswerAt = 0;
    }
  } else {
    voiceAnswerAt = 0;
  }
  bool answerPlaying = WebService::voicePlaying() || gPttPhase == PTT_ANSWER;
  brain.setVoiceBusy(answerPlaying);                     // no reaction to its own voice
  listener.setMuted(webPlaying || answerPlaying);        // don't let it hear its own audio
  Metrics::loop(millis());

  // A photo opened from the web (POST /api/photos/show): the gallery takes over.
  static char showPhoto[96];
  if (WebService::pendingPhoto(showPhoto, sizeof(showPhoto))) {
    closeAllApps();
#if GALLERY_ENABLE
    galleryScreen.openAt(showPhoto);
#endif
    Metrics::log("gallery", "web");
  }

  uint32_t now = millis();
  // Poll the web server at WEB_POLL_MS (10 ms) even between display frames (33-66 ms),
  // so browser asset/API bursts do not stall behind the frame rate.
  static uint32_t lastWebMs = 0;
  if ((uint32_t)(now - lastWebMs) >= WEB_POLL_MS) {
    lastWebMs = now;
    uint32_t _pw = micros();
    WebService::poll(&sensors, now);
    Perf::add(Perf::S_WEB, micros() - _pw);
  }
  if ((int32_t)(now - nextFrame) < 0) return;
  static uint32_t lastFrameUs = 0;
  uint32_t frameUs = micros();
  if (lastFrameUs) Perf::frame(frameUs - lastFrameUs);
  lastFrameUs = frameUs;
  // Eco: half the frames (15 fps). The backlight is what really costs, but half the
  // pushes also halve the SPI traffic and the CPU time of the animation.
  nextFrame += settings.eco ? (FRAME_MS * 2) : FRAME_MS;
  if ((int32_t)(now - nextFrame) > 200) nextFrame = now;  // fell behind, resync

  uint32_t _ps = micros();
  sensors.update(now);
  Perf::add(Perf::S_SENSORS, micros() - _ps);
  // A touch or a button injected by the web is applied after the real sensors, so the
  // glass sees it in this frame (the injection is a debug/verification tool, not a
  // second input device: it goes through the same path as the hardware).
  sensors.pollInjected(now);
  SensorState s = sensors.state();

  // ---- physical side buttons ------------------------------------------------------
  // BOOT = GPIO0 (active LOW), PWR = TCA9554 EXIO4 (active HIGH). The generic
  // events keep their 500 ms threshold; the Game Boy page uses its own pair:
  // <1 s = A/B, >=1 s = HOME.
  // Polled here, before the now-playing shortcuts below, because the dark screen
  // must see a press whatever was on it when it went off.
  bool bootShort = false, bootLong = false, bootVery = false;
  bool pwrShort = false, pwrLong = false, pwrVery = false;
  bool bootGbcShort = false, bootGbcHome = false;
  bool pwrGbcShort = false, pwrGbcHome = false;
  pollSideButton(gBootBtn, digitalRead(PIN_BUTTON_BOOT) == LOW, now, bootShort, bootLong, bootVery,
                 bootGbcShort, bootGbcHome);
  pollSideButton(gPwrBtn, hwPwrButtonPressed(), now, pwrShort, pwrLong, pwrVery,
                 pwrGbcShort, pwrGbcHome);
  // The buttons injected by the web join the hardware ones: an injected press is
  // indistinguishable from a real one for everything below.
  {
    bool injLong = false;
    if (sensors.takeInjected(true, injLong)) {
      if (injLong) {
        bootLong = true;
        bootGbcHome = true;
      } else {
        bootShort = true;
        bootGbcShort = true;
      }
    }
    if (sensors.takeInjected(false, injLong)) {
      if (injLong) {
        pwrLong = true;
        pwrGbcHome = true;
      } else {
        pwrShort = true;
        pwrGbcShort = true;
      }
    }
  }

  // ---- the screen is dark: only the wakes, and the waking press is consumed -------
  // Three ways back: a physical button, a real movement (shake / picked up) and a
  // touch held on the glass for at least 500 ms. A tap does nothing: the panel is
  // dark on purpose, the finger cannot see where it lands, and a page must not react.
  // The 600 ms guard keeps the very press that turned it off from turning it back on.
  static uint32_t touchHoldStart = 0;   // when the finger went down on the dark glass
  static bool swallowWakingHold = false;
  if (screenMgr.off) {
    // The IMU wakes the glass when the robot is moved: a real shake or being picked up
    // from the table. The accelerometer is in m/s^2 (see Imu.cpp: 4g full scale), so the
    // magnitude is divided by g first: comparing raw m/s^2 against "1 g" made the check
    // always true and the panel woke itself on the frame after every sleep.
    bool motion = false;
    if (s.imuValid) {
      float ax = s.accelX, ay = s.accelY, az = s.accelZ;
      float g = sqrtf(ax * ax + ay * ay + az * az) / 9.80665f;
      motion = fabsf(g - 1.0f) > 0.6f;  // ~1.6 g or ~0.4 g: a hand, not a desk knock
    }
    if (!s.touching) touchHoldStart = 0;
    else if (touchHoldStart == 0) touchHoldStart = now;
    const bool pastGuard = (uint32_t)(now - screenMgr.offAt) > 600;
    const bool touchWake = pastGuard && touchHoldStart && (uint32_t)(now - touchHoldStart) >= 500;
    const bool buttonWake = bootShort || bootLong || bootVery || pwrShort || pwrLong || pwrVery ||
                            bootGbcShort || bootGbcHome || pwrGbcShort || pwrGbcHome;
    if (pastGuard && (touchWake || buttonWake || motion)) {
      screenMgr.wake(now, touchWake ? "touch 500ms" : motion ? "moved" : "button");
      // The release that ends this hold produces G_HOLD: it must not press anything.
      if (touchWake) swallowWakingHold = true;
    }
    // Wi-Fi radio off: the timeout counts from the screen going dark (Settings → Rete →
    // "WiFi off"), not from the boot. A conversation or music that is still playing
    // keeps the radio: cutting it would break what the user is listening to.
    // ONLY while the glass is still dark: a wake above turned the screen (and, through
    // wake(), the radio) back on and reset offAt to 0. Without this guard the elapsed
    // time read as "dark for hours" and the radio was switched off again on the very
    // frame it had just been switched on — the badge blinked, went grey, and the robot
    // never rejoined until a reboot. Re-checking off here makes the wake stick.
    if (screenMgr.off) {
      const uint32_t wifiOffMs = settings.wifiOffMs();
      if (wifiOffMs && (uint32_t)(now - screenMgr.offAt) >= wifiOffMs) {
        if (!talk.active() && !WebService::isMusic()) Net::radioOff("screen idle");
      } else if (!wifiOffMs && Net::radioOff()) {
        Net::radioOn();  // the option was turned off while the glass is dark
      }
    }
    screenMgr.update(now, s);
    talk.update(now);  // keep a conversation alive behind a dark screen
    return;
  }
  if (swallowWakingHold) {
    bool down = s.touching;
    bool hadGesture = s.gesture != G_NONE;
    s.touching = false;  // no page sees the hold that lit the glass
    s.gesture = G_NONE;
    if (!down) {
      swallowWakingHold = false;
      Serial.println("screen: waking hold released (no page saw it)");
    } else if (hadGesture) {
      Serial.println("screen: waking hold gesture swallowed");
    }
  }

  // A touch on the message on the glass: an interactive one (check / cross) takes the
  // tap as the answer; any other message is cancelled, as before.
  if (notifier.active() && (s.gesture == G_TAP || s.gesture == G_STROKE)) {
    if (notifier.currentInteractive()) {
      notifier.tap(s.gestureX, s.gestureY);  // the check / cross answer (the tap is consumed)
    } else {
      notifier.cancel();
    }
    s.gesture = G_NONE;
    s.touching = false;
  }
  // The notifier retires the finished messages and puts the next one on the glass.
  notifier.poll(now);
  // Proactive messages: the robot says something on its own, now and then, with a
  // frequency and a tone chosen by the user (Settings → Proattività).
  proactiveTick(now);
  // System messages through the same door: the Wi-Fi link, the radio, the battery and
  // the boot errors. Categories and the voice are the user's settings (notifySys,
  // notifyMask, notifyTts); the notifier drops what is disabled and rate-limits.
  {
    static NetState lastNet = NetState::IDLE;
    static bool lastLow = false, lastCharge = false, lastRadio = false, bootChecked = false;
    NetState ns = Net::state();
    if (ns != lastNet) {
      NotifierOpts o;
      o.cat = CAT_NET;
      o.tts = true;
      if (ns == NetState::CONNECTED) {
        String m = String("Wi-Fi: ") + Net::ssid();
        notifier.post(m.c_str(), o);
      } else if (ns == NetState::FAILED) {
        o.cat = CAT_ERROR;
        notifier.post("Wi-Fi perso", o);
      }
      lastNet = ns;
    }
    bool radio = Net::radioOff();
    if (radio != lastRadio) {
      NotifierOpts o;
      o.cat = CAT_NET;
      o.tts = true;
      notifier.post(radio ? "Wi-Fi spento per risparmio" : "Wi-Fi acceso", o);
      lastRadio = radio;
    }
    if (s.battery.valid) {
      NotifierOpts o;
      o.tts = true;
      if (s.battery.low && !lastLow) {
        o.cat = CAT_ERROR;
        notifier.post("Batteria scarica", o);
      }
      if (s.battery.charging && !lastCharge) {
        o.cat = CAT_POWER;
        notifier.post("In carica", o);
      }
      if (!s.battery.charging && lastCharge && s.battery.percent >= 99) {
        o.cat = CAT_POWER;
        notifier.post("Carica completa", o);
      }
      lastLow = s.battery.low;
      lastCharge = s.battery.charging;
    }
    if (!bootChecked && now > 5000) {
      bootChecked = true;
      NotifierOpts o;
      o.cat = CAT_ERROR;
      o.tts = true;
      if (!SD_MMC.cardSize()) notifier.post("SD non trovata", o);
      else if (!s.battery.valid) notifier.post("PMU non trovato", o);
    }
  }

  // Power history: one sample every 10 s, plus one immediately when the USB or the
  // charging state changes (that is the event worth keeping). The PMU is already
  // read at 1 Hz by the sensors, so this is free.
  {
    static uint32_t lastPowerMs = 0;
    static int8_t lastUsb = -1, lastChg = -1;
    int8_t usb = s.battery.usbPresent ? 1 : 0;
    int8_t chg = s.battery.charging ? 1 : 0;
    bool changed = (usb != lastUsb) || (chg != lastChg);
    if (changed || lastPowerMs == 0 || (uint32_t)(now - lastPowerMs) >= POWER_LOG_MS) {
      lastPowerMs = now;
      lastUsb = usb;
      lastChg = chg;
      Metrics::logPower((uint32_t)(millis() / 1000), s.battery.percent, s.battery.milliamps,
                        s.battery.usbPresent, s.battery.charging, s.battery.millivolts);
    }
  }
  // The web page started an MP3: the on-glass player takes over. It opens once per
  // start, so closing it does not bring it back while the song goes on.
  static bool wasMusic = false;
  bool isMusic = WebService::isMusic();
#if MUSIC_ENABLE
  if (isMusic && !wasMusic && !musicScreen.active()) musicScreen.open();
#endif
  wasMusic = isMusic;

  // Uploaded clips (Tools page) keep the simple now-playing face; a touch stops it.
  static String lastCover;
  if (WebService::isPlaying() && !isMusic) {
    if (s.touching) {
      WebService::stopAll();
      Metrics::log("play", "stopped by touch");
    } else {
      const char *cov = WebService::coverPath();
      bool drewCover = false;
      if (cov && cov[0] && lastCover != cov) {
        File cf = SD_MMC.open(cov);
        uint8_t *buf = cf ? (uint8_t *)malloc(cf.size()) : nullptr;
        if (cf && buf) {
          size_t n = cf.read(buf, cf.size());
          lcd.drawJpg(buf, n);  // full-screen album art
          free(buf);
          drewCover = true;
          lastCover = cov;
        }
        if (cf) cf.close();
      } else if (cov && cov[0]) {
        drewCover = true;  // cover already on screen
      }
      if (!drewCover) {
        drawPlaybackScreen(canvas, WebService::nowPlaying(), now);
        pushFrame(canvas, true, &s.battery, false);
      }
      screenMgr.update(now, s);
      return;
    }
  } else {
    if (lastCover != "") {
      lastCover = "";  // face resumes; force a full refresh to erase the cover
      lcd.invalidate();
    }
  }

  // ---- the answer of the assistant: a touch or any button stops it ---------------
  // It is checked here, before the buttons are used by the page below: the press
  // that stops the answer is consumed here, so it does not open anything else.
  // It covers the PTT answer (the phase) and the one started from the web page
  // (voicePlaying): in both cases the audio, the queue and the balloon go away.
  bool answerCancelled = false;
  if (gPttPhase == PTT_ANSWER || WebService::voicePlaying()) {
    bool touchNow = s.touching;
    bool touchEvent = (touchNow && !gPttWasTouching) || s.gesture == G_TAP || s.gesture == G_STROKE ||
                      s.gesture == G_SWIPE_UP || s.gesture == G_SWIPE_DOWN;
    gPttWasTouching = touchNow;
    bool buttonEvent = bootShort || bootLong || bootVery || pwrShort || pwrLong || pwrVery ||
                       bootGbcShort || bootGbcHome || pwrGbcShort || pwrGbcHome;
    if (touchEvent || buttonEvent) {
      gPttPhase = PTT_IDLE;
      // The order matters: the stream stops first (no more audio arrives), then the
      // queue is emptied (what is already there goes away), then the balloon goes.
      WebService::voiceAbort();
      player.clear();
      brain.cancelSay();        // the balloon goes and the face rests
      answerCancelled = true;   // this press must not also start a new recording
      Serial.println("voice: the answer was cancelled");
      bootShort = bootLong = bootVery = pwrShort = pwrLong = pwrVery = false;
      bootGbcShort = bootGbcHome = pwrGbcShort = pwrGbcHome = false;
    } else if (gPttPhase == PTT_ANSWER && !player.playing() && !WebService::voiceBusy() && (uint32_t)(now - gPttT0) > 400) {
      // The answer has been read AND the voice task is done: the balloon ends by itself
      // (its own duration). Waiting for !voiceBusy() avoids starting a new recording while
      // the previous request is still streaming (which would be dropped: busy=false would
      // overwrite the new busy=true).
      gPttPhase = PTT_IDLE;
    }
  }
  if (s.gesture == G_TAP) Metrics::log("touch", "tap", Canvas::toPxX(s.gestureX));
  else if (s.gesture == G_STROKE) Metrics::log("touch", "stroke");
  else if (s.gesture == G_SWIPE_UP) Metrics::log("touch", "swipe up");
  else if (s.gesture == G_SWIPE_DOWN) Metrics::log("touch", "swipe down");

  // The loop task's stack: the canary said 8 KB was not enough after the status bar.
  {
    static uint32_t lastStackLog = 0;
    if ((uint32_t)(now - lastStackLog) > 5000) {
      lastStackLog = now;
      Serial.printf("loop stack free: %u\n", (unsigned)uxTaskGetStackHighWaterMark(nullptr));
    }
  }

  // ---- power management: idle -> low power -> screen off ---------------------------
  // "Activity" is a real input (a touch, a side button) or a conversation in progress: a
  // page left open is not activity, or the glass would never dim while browsing.
  if (s.touching || bootShort || bootLong || pwrShort || pwrLong || pwrVery ||
      bootGbcShort || bootGbcHome || pwrGbcShort || pwrGbcHome)
    screenMgr.noteActivity(now);
  if (talk.active()) screenMgr.noteActivity(now);
  screenMgr.update(now, s);  // idle transitions (low power, screen off) + backlight

  // ---- which screen is active ------------------------------------------------------
  // The launcher is a screen like the others (it is in kApps with a row of its own):
  // when it is open, nothing else is. The shell asks the registry, so there is no
  // second list to keep in sync.
  const App *app = launcher.active() ? AppRegistry::find(APP_LAUNCHER) : AppRegistry::active();
  // The registry decides which app is in front: the Wi-Fi setup wins over everything
  // else, exactly as before (it is opened from the settings screen and covers it).
  if (wifiSetup.active()) {
    const App *w = AppRegistry::find(APP_WIFI);
    if (w) app = w;
  }

  // One model for every screen: a long press (either button) is "home": it opens the
  // launcher from the face and closes whatever is open. The Game Boy is the one
  // deliberate exception: BOOT/PWR are A/B below one second and HOME at one second.
  const bool gbcAppActive = app && app->id == APP_GBC;
  static uint32_t gbcPwrHomePressStart = 0;
  if (gbcAppActive && pwrGbcHome && gPwrBtn.active)
    gbcPwrHomePressStart = gPwrBtn.pressStart;
  if (!gPwrBtn.active) gbcPwrHomePressStart = 0;

  const bool touchHoldHome = (!gbcAppActive && app && s.gesture == G_HOLD);
  bool backHome = gbcAppActive ? (bootGbcHome || pwrGbcHome) : (bootLong || pwrLong || touchHoldHome);
  if (backHome) {
    if (touchHoldHome) s.gesture = G_NONE;  // consumed uniformly by the shell
    // The app sees BACK first: a page with a sub-state of its own may want to consume
    // it. The standard applies to the apps that let it through.
    bool consumed = app && app->onKey && app->onKey(KEY_BACK);
    if (consumed) {
      Metrics::log("button", "long press: the app keeps it");
    } else if (launcher.active()) {
      launcher.close();
      Metrics::log("button", "long press: close launcher");
    } else if (app) {
      app->onClose();  // releases the resources: one app at a time, nothing left behind
      Metrics::log("button", "long press: close app");
      app = nullptr;  // it is closed: nothing else in this frame may touch it
    } else {
      launcher.open();
      Metrics::log("button", "long press: launcher");
    }
  }
  // PWR held >= 1.5 s = software power off (display off), on any screen.
  // In the Game Boy, however, the one-second PWR press already means HOME: the same
  // hold must not also switch the display off half a second later.
  const bool pwrVeryWasGbcHome = gbcPwrHomePressStart != 0 &&
                                 gbcPwrHomePressStart == gPwrBtn.pressStart;
  if (pwrVery && !pwrVeryWasGbcHome) {
    screenMgr.sleep(now, "PWR 1.5s");
    Metrics::log("button", "pwr very long: screen off");
  }

  // A short press on a side button is "one step of the primary axis" on every screen:
  // volume in the player, zoom in the gallery, cursor everywhere else. The app decides
  // what the step means (AppKey::KEY_UP / KEY_DOWN), the shell only routes it.
  if (app) {
    if (gbcAppActive) {
      if (bootGbcShort) app->onKey(KEY_UP);       // BOOT = A
      else if (pwrGbcShort) app->onKey(KEY_DOWN); // PWR  = B
    } else {
      if (bootShort) app->onKey(KEY_UP);
      else if (pwrShort) app->onKey(KEY_DOWN);
    }
  } else if (bootShort || pwrShort) {
    // The face: either side button turns the glass off (it is the "power" of the
    // panel). On a page the short presses keep their KEY_UP/KEY_DOWN meaning; the
    // 1.5 s PWR hold still turns it off anywhere.
    screenMgr.sleep(now, "button");
    Metrics::log("button", bootShort ? "boot short: screen off" : "pwr short: screen off");
  }

  // ---- clock: SNTP once the link is up -----------------------------------------------
  // The comment below always said "the NTP-synced system clock", but nothing ever called
  // configTime(): the system clock stayed at 1970, the RTC (factory 2000-01-01) was never
  // written, and the info page showed "--:--" forever.
  static bool sntpTried = false;
  static uint32_t sntpAt = 0;
  if (!sntpTried && Net::connected()) {
    sntpTried = true;
    sntpAt = millis();
    // Italy: CET/CEST with the EU DST rules. With TZ set, localtime_r() returns local
    // time while SNTP keeps UTC in the system clock.
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    configTime(0, 0, "pool.ntp.org", "time.cloudflare.com", "it.pool.ntp.org");
    Serial.println("sntp: started");
  }
  // If the first sync did not land (DNS slow, server unreachable) try again every 30 s
  // until the clock is real.
  if (sntpTried && !gRtcWritten && (uint32_t)(millis() - sntpAt) >= 30000UL) {
    sntpAt = millis();
    time_t probe = time(nullptr);
    struct tm pm;
    localtime_r(&probe, &pm);
    if (pm.tm_year + 1900 < 2024) {
      configTime(0, 0, "pool.ntp.org", "time.cloudflare.com", "it.pool.ntp.org");
      Serial.println("sntp: retry");
    }
  }

  // Copy the NTP-synced system clock into the PCF85063A once, so the time
  // survives a reboot and the info clock is always plausible.
  if (!gRtcWritten && Net::connected()) {
    time_t t = time(nullptr);
    struct tm tm;
    localtime_r(&t, &tm);
    if (tm.tm_year + 1900 >= 2024) {
      ClockTime ct = {true, (uint8_t)tm.tm_hour, (uint8_t)tm.tm_min, (uint8_t)tm.tm_sec,
                      (uint8_t)tm.tm_mday, (uint8_t)(tm.tm_mon + 1), (uint16_t)(tm.tm_year + 1900)};
      sensors.setClock(ct);
      gRtcWritten = true;
      Serial.printf("rtc: set from NTP %02d:%02d:%02d\n", ct.hour, ct.minute, ct.second);
    }
  }
  if (Net::connected()) gIpStr = WiFi.localIP().toString();

  // Check on-screen buttons. The action runs once per finger-down: the latch is cleared
  // only when the glass is released, so a finger that drifts for a frame off the button
  // (or between buttons) cannot fire the same key twice — that was the "it moves up and
  // then back down" on the left button.
  TouchButton btn = BTN_NONE;
  static bool btnLatch = false;
  // Il Game Boy disegna il proprio D-pad nella fascia inferiore, dove il guscio
  // normalmente riconosce i tre pulsanti di vetro. Lasciare entrambi i
  // percorsi farebbe conflitti: il DOWN centrale aprirebbe anche la ROM (A).
  if (s.touching && !gbcAppActive)
    btn = Touch::hitButton((int16_t)Canvas::toPxX(s.touchX), (int16_t)Canvas::toPxY(s.touchY));
  if (!s.touching) btnLatch = false;
  bool pressed = (btn != BTN_NONE && !btnLatch);
  if (pressed) {
    btnLatch = true;
    Serial.printf("button: %s (touch %d,%d px)\n", btn == BTN_LEFT ? "LEFT" : btn == BTN_RIGHT ? "RIGHT" : "OK",
                  (int)Canvas::toPxX(s.touchX), (int)Canvas::toPxY(s.touchY));
    // The three glass buttons mean the same thing on every screen: previous, confirm,
    // next. An app that does not use a key lets it fall through to the shell's default
    // (the voice loop on the face, the conversation elsewhere).
    AppKey key = (btn == BTN_LEFT) ? KEY_LEFT : (btn == BTN_RIGHT) ? KEY_RIGHT : KEY_OK;
    bool used = app && app->onKey ? app->onKey(key) : false;
    if (!used) shellDefaultKey(key, !app);
  }

  // The push-to-talk on the bottom-right glass button (the face): hold to record,
  // release to send. ONE call: /v1/voice/chat does the transcription, the answer
  // and the voice, and it gives back the two texts and the audio. The phases:
  // recording (the microphone icon is lit) -> "un attimo..." while the server
  // works -> the answer in the balloon, with the audio already playing.
  {
    // The push-to-talk on the bottom-right glass button (the face): hold to record,
    // release to send. ONE call: /v1/voice/chat does the transcription, the answer
    // and the voice, and it gives back the two texts and the audio. The phases:
    // recording (the microphone icon is lit) -> "un attimo..." while the server
    // works -> the answer in the balloon, with the audio already playing.
    // Skipped when the press just cancelled an answer: otherwise the same touch that
    // stops the voice would start a new recording (and clear the interruption).
    bool rightHeld = (!app && btn == BTN_RIGHT && !answerCancelled);
    // The phases, on the serial: they are the only way to see why a release does not
    // stop the recording (the touch can stay "down" on the last point).
    static PttPhase lastLogged = PTT_IDLE;
    if (gPttPhase != lastLogged) {
      Serial.printf("ptt: %s -> %s (btn=%s held=%d)\n", pttName(lastLogged), pttName(gPttPhase),
                    btn == BTN_RIGHT ? "RIGHT" : btn == BTN_LEFT ? "LEFT" : btn == BTN_OK ? "OK" : "NONE",
                    (int)rightHeld);
      lastLogged = gPttPhase;
    }
    if (gPttPhase == PTT_IDLE) {
      if (rightHeld) {
        gPttPhase = PTT_REC;
        gPttT0 = now;
        brain.forceAct(Acts::find("Listen"));  // the level meter while it records
        WebService::voiceRecordStart();
      }
    } else if (gPttPhase == PTT_REC) {
      if (!rightHeld) {
        gPttPhase = PTT_WAIT;
        gPttT0 = now;
    brain.forceAct(Acts::find("Wait"));  // the ASCII spinner while the answer is prepared
        WebService::voiceRecordStop();
      } else if ((uint32_t)(now - gPttT0) > settings.pttMaxMs()) {
        // The PTT max recording time: stop and send what was said.
        gPttPhase = PTT_WAIT;
        gPttT0 = now;
        WebService::voiceRecordStop();
      }
    } else if (gPttPhase == PTT_WAIT) {  // the server is working
      if (WebService::voicePlaying()) {
        // The audio of the answer has just started: the text goes on the glass now,
        // in sync with the voice, and it is written while the answer is spoken.
        gPttPhase = PTT_ANSWER;
        gPttT0 = now;
        gPttWasTouching = s.touching;
        const char *err = WebService::voiceError();
        const char *reply = WebService::chatReply();
        if (err[0]) {
          char msg[110];
          snprintf(msg, sizeof(msg), "%s", shortError(err));
          sayBalloon(msg);
        } else if (reply[0]) {
          sayBalloon(reply);
        } else {
          brain.say("nessuna risposta");
        }
      } else if (!WebService::voiceBusy()) {
        // The job is over and there was no audio: an error or a reply without a voice.
        gPttPhase = PTT_IDLE;
        const char *err = WebService::voiceError();
        const char *reply = WebService::chatReply();
        if (err[0]) {
          char msg[110];
          snprintf(msg, sizeof(msg), "%s", shortError(err));
          sayBalloon(msg);
        } else if (reply[0]) {
          sayBalloon(reply);
        } else {
          brain.say("nessuna risposta");
        }
      } else if ((uint32_t)(now - gPttT0) > 120000UL) {
        gPttPhase = PTT_IDLE;
        brain.say("tempo scaduto");
      }
    } else {  // PTT_ANSWER: the answer is playing and the balloon writes it
      // The touch and the buttons are handled above (before the page uses them).
      if (!player.playing() && (uint32_t)(now - gPttT0) > 400) {
        // The answer has been read: the balloon ends by itself (its own duration).
        gPttPhase = PTT_IDLE;
      }
    }
  }

  // The stream comes before the screen: while a client is pushing video, the glass is
  // the video (the pump decodes one frame and pushes it; the shell draws nothing).
  // The audio is drained on the same turn (16 kHz PCM, no decoder).
  VideoStream::audioPump();
  if (VideoStream::pump(now)) return;

  // ---- one app at a time ------------------------------------------------------------
  // The shell asks the registry which app is active and drives it through the one
  // contract: update, draw, push. Everything below (the face, the push-to-talk) is
  // the resting state, reached when no app is open.
  if (app) {
    if (app->id == APP_SETTINGS) settingsScreen.setWifiState(Net::connected());
    app->onUpdate(s, now);
    // The app may have closed itself (a tap on "close") and opened another one (the
    // settings open the Wi-Fi setup). Re-read the registry: without this the shell would
    // fall through to the face with the setup half-drawn.
    const App *cur = launcher.active() ? AppRegistry::find(APP_LAUNCHER) : AppRegistry::active();
    if (wifiSetup.active()) {
      const App *w = AppRegistry::find(APP_WIFI);
      if (w) cur = w;
    }
    if (cur) app = cur;
    if (app->isActive()) {
      // The info page and the Wi-Fi setup keep the face alive underneath: it is their
      // backdrop. The others own the whole glass.
      if (app->overFace) face.update(now);
      uint32_t _pd = micros();
      app->onDraw(canvas, now);
      Perf::add(Perf::S_DRAW, micros() - _pd);
      // The gallery full screen (a double tap) takes the whole glass: the bar goes too, or
      // the photo would have three buttons on top of it.
      // The full screen pages (the gallery photo, a running camera) take the whole glass:
      // no bar, no badge, no title.
      bool fullScreen = false;
#if GALLERY_ENABLE
      fullScreen = fullScreen || ((app->id == APP_GALLERY) && galleryScreen.fullScreen());
#endif
#if STREAM_ENABLE
      fullScreen = fullScreen || ((app->id == APP_STREAM) && streamScreen.playing());
#endif
#if GAMEBOY_ENABLE
      fullScreen = fullScreen || ((app->id == APP_GBC) && gbcScreen.fullBleed());
#endif
      bool bar = !fullScreen;
      int barMode = app->playerBar ? 1 : (app->id == APP_GALLERY ? 2 : 0);
      bool barOn = app->playerBar ? WebService::musicIsPlaying() : false;
#if GALLERY_ENABLE
      if (!app->playerBar) barOn = galleryScreen.slideshow();
#endif
      drawTouchButtons(canvas, btn, bar, barMode, barOn);
      pushFrame(canvas, bar, &s.battery, false);  // a page: no battery, the title is there
      if (app->frameMs) nextFrame = now + app->frameMs;  // the budget of the page (player 25 fps, gallery 30 fps)
      screenMgr.update(now, s);
      talk.update(now);  // a conversation keeps running behind any screen
      return;
    }
    // It closed itself: fall through to the face (the rest of the loop draws it).
  }

  // a tap on the microphone icon starts or ends the conversation; the Brain does not see it
  if (s.gesture == G_TAP && !brain.showInfo() && MicIcon::hit(s.gestureX, s.gestureY)) {
    if (talk.active()) talk.stop();
    else talk.start("the microphone icon");
    SensorState quiet = s;
    quiet.gesture = G_NONE;
    brain.update(quiet, now);
  } else {
    uint32_t _pb = micros();
    brain.update(s, now);
    Perf::add(Perf::S_BRAIN, micros() - _pb);
  }
  face.update(now);
  static int lastLoggedExpr = -1;
  int curExpr = face.current();
  if (curExpr != lastLoggedExpr && curExpr >= 0) {
    Metrics::log("face", Expressions::name(curExpr));
    lastLoggedExpr = curExpr;
  }

  bool info = brain.showInfo();
  if (info && !wasInfo) {
    infoSince = now;
    Metrics::log("info", "shown");
  }
  wasInfo = info;
  if (info) {
    InfoScreen::InfoData d = infoData(now);
    InfoScreen::draw(canvas, s, (now - infoSince) * 0.001f, d);
  } else {
    uint32_t _pf = micros();
    face.render(canvas);
    drawVoiceHud(canvas, now);
    Perf::add(Perf::S_FACE, micros() - _pf);
    MicIcon::draw(canvas, talk.state(), now, settings.micAlways, WebService::voiceRecording());
  }
  drawTouchButtons(canvas, btn, false);  // home: invisible, but the touch areas stay active
  pushFrame(canvas, true, &s.battery, true);  // home: the full status bar, battery included
  screenMgr.update(now, s);

  talk.update(now);  // conversation, wake word, pads; plays the chirps of the face
}


# vocat-eyes-amoled

Firmware for **Waveshare ESP32-S3-Touch-AMOLED-1.8 V2** - A cute robotic face with expressive eyes, voice conversation via Gemini Live, and autonomous behavior.

![Hardware](https://www.waveshare.com/img/devkit/ESP32-S3-Touch-AMOLED-1.8-V2/ESP32-S3-Touch-AMOLED-1.8-V2-hero.webp)

## Hardware

| Component | Model | Interface |
|-----------|-------|-----------|
| **MCU** | ESP32-S3 (Xtensa LX7 dual-core, 240 MHz) | - |
| **Display** | 1.8" 368×448 AMOLED (CO5300) | QSPI (40 MHz) |
| **Touch** | CST820 capacitive | I²C (0x15) |
| **Audio Codec** | ES8311 (DAC + ADC) | I²S + I²C (0x18) |
| **Microphones** | 2× ES7210 (TDM) | I²S (4 slots) |
| **IMU** | QMI8658 (6-axis) | I²C (0x6B) |
| **PMU** | AXP2101 | I²C (0x34) |
| **RTC** | PCF85063A | I²C (0x51) |
| **SD Card** | microSD | SDMMC 1-bit |

### Pin Mapping

```c
// Display (CO5300 QSPI)
LCD_CS=12, LCD_SCLK=11, LCD_SDIO0=4, LCD_SDIO1=5, LCD_SDIO2=6, LCD_SDIO3=7

// Touch (CST820 I2C)
I2C_SDA=15, I2C_SCL=14, TOUCH_INT=21

// Audio (ES8311 I2S)
I2S_MCLK=16, I2S_BCLK=9, I2S_WS=45, I2S_DOUT=8, I2S_DIN=10, PA_EN=46

// IMU (QMI8658) - shares I2C
// PMU (AXP2101) - shares I2C
// RTC (PCF85063A) - shares I2C

// SD Card (SDMMC)
SD_CLK=2, SD_CMD=1, SD_D0=3

// Boot button
BOOT=0
```

## Features

### 🎭 Expressive Face System
- **82 expressions** organized in 6 moods (Normal, Happy, Sad, Angry, Sleepy, Love)
- **73 acts/animations** across 4 categories:
  - **Props** (18): Bell, moon, bubbles, hearts, rain, stars, fireworks, etc.
  - **Motion** (15): Nod, shake, eye roll, peek, dash, glitch, matrix, etc.
  - **Life** (20): Book, headphones, butterfly, coffee, sunglasses, rocket, etc.
  - **Games** (8): Pacman, Pong, Rainbow, Radar, Aquarium, Spin
- Anti-aliased polygon rasterizer with face-unit coordinate system
- 30 FPS rendering on 368×448 AMOLED

### 🎤 Voice Conversation (Gemini Live)
- WebSocket connection to Gemini 2.5 Flash Native Audio
- 16 kHz mono microphone → 24 kHz stereo speaker
- Wake word: **"Hi ESP"** (ESP-SR WakeNet 9)
- Half-duplex: mic muted while speaking
- Automatic Wi-Fi management: the credentials are part of the configuration (see
  [Configuration storage](#configuration-storage)), not of a private NVS key
- On-screen Wi-Fi setup with virtual keyboard

### 🤖 Autonomous Behavior
- Mood system influenced by interactions
- Idle activities: looks around, plays acts, sleeps
- Touch interaction: pets, pokes, long press for clock
- Voice direction detection (TDM microphone array)
- Battery-aware: sleeps when low, shows charging status
- Day/night cycle with configurable sleep hours

### 📱 On-Screen UI
- **Clock/Battery** info screen (long press on face)
- **Settings**: Volume, brightness, voice, wake word, sounds, autonomy, talk timeout
- **Wi-Fi Setup**: Scan, list, keyboard (3 layers), password entry
- **Mic Icon**: Tap to start/stop conversation

## Prerequisites

### Hardware
- Waveshare ESP32-S3-Touch-AMOLED-1.8 V2
- USB-C cable (data + power)
- Wi-Fi network (for Gemini Live)

### Software
- **Arduino CLI** ≥ 0.35: https://arduino.github.io/arduino-cli/
- **ESP32 Arduino Core** ≥ 3.0.0 (install via CLI)
- **Python 3** (for ESP-SR partition flashing, optional)

### Required Libraries (auto-installed by Arduino CLI)
```
ArduinoJson          ^7.0.0
ArduinoWebsockets    ^1.0.0
ESP32-audioI2S       (for I2S helpers)
esp32-hal-sr         (for wake word, in ESP32 core)
```

## Quick Start

### 1. Clone & Configure
```bash
git clone <this-repo>
cd vocat-eyes-amoled
```

### 2. Create secrets.h
Copy `secrets.example.h` to `secrets.h` and fill in:
```cpp
#define WIFI_SSID        "your-wifi-ssid"
#define WIFI_PASS        "your-wifi-password"
#define GEMINI_API_KEY   "your-gemini-api-key"
```

Get API key from: https://aistudio.google.com/apikey

### 3. Build & Upload (all-in-one)
```powershell
.\build.ps1 -Action all
```

### 4. Or step by step
```powershell
# Build only
.\build.ps1 -Action build

# Upload (auto-detects port)
.\build.ps1 -Action upload

# Monitor serial (115200 baud)
.\build.ps1 -Action monitor
```

## Build Script Reference

```powershell
.\build.ps1 [-Action <build|upload|monitor|all|clean|menuconfig>]
            [-Port <COMx>]          # Serial port (auto-detect if omitted)
            [-Baud <rate>]          # Serial baud rate (default 115200)
            [-Board <fqbn>]         # Board FQBN (default waveshare:esp32-s3:esp32s3_touch_amoled_18_v2)
            [-Verbose]              # Verbose output
```

### Examples
```powershell
# Full cycle with verbose output
.\build.ps1 -Action all -Verbose

# Upload to specific port
.\build.ps1 -Action upload -Port COM7

# Just monitor existing device
.\build.ps1 -Action monitor -Baud 115200

# Clean build artifacts
.\build.ps1 -Action clean

# Open ESP32 menuconfig (partition scheme, etc.)
.\build.ps1 -Action menuconfig
```

## Partition Scheme

The firmware uses a custom partition table (`partitions.csv`, 16 MB flash):
```
nvs,      data, nvs,     0x9000,   0x5000,
otadata,  data, ota,     0xE000,   0x2000,
app0,     app,  ota_0,   0x10000,  0x600000,
spiffs,   data, spiffs,  0x610000, 0x600000,   # LittleFS: internal flash filesystem
model,    data, spiffs,  0xC10000, 0x3E0000,   # ESP-SR models (wake word)
coredump, data, coredump,0xFF0000, 0x10000,
```

**Important**: The `model` partition (4 MB) holds the WakeNet 9 model for "Hi ESP" detection.
The `spiffs` partition is mounted as LittleFS and hosts the audio clips and the metrics fallback.

### Configuration storage

The configuration is split in four small JSON files on the SD card, so a change writes
only the group it belongs to (a few hundred bytes) and the groups that are not in use are
not in RAM at all:

| File | Content | In RAM |
|------|---------|--------|
| `/system.json` | volume, brightness, voice, talk timeout, idle timers, switches (BLE, eco, status bar) | always, ~40 bytes: the loop reads them on every frame |
| `/wifi.json` | the saved networks with their passwords and the last one that worked | while the network service runs: it needs the credentials to join |
| `/feeds.json` | the news sources | while the News page is open |
| `/streams.json` | the cameras (url, user, password) | while the Camera page is open |

A group nobody is using is not in memory: the pages allocate their store in PSRAM when
they open and free it when they close, and the web handlers load a group only for the time
of the request. This keeps the internal heap free and unfragmented - the TLS handshake of
the news needs a ~40 KB contiguous block. A page that is never opened costs nothing.

* **Atomic writes**: every group is written as `<name>.tmp` and renamed, so a power loss
  between the two steps leaves the previous file in place.
* **Migrations (read once)**: the single `/config.json` and the single binary `/config.bin`
  of the older firmware are split into the four files at the first boot and renamed to
  `*.old` (never deleted).
* The web UI writes only typed actions (`/api/settings`, `/api/wifi/*`, `/api/streams/*`,
  `/api/news/sources`): the whole-document `POST /api/config` is disabled on purpose, so a
  stale browser tab cannot overwrite newer changes.

### Memory policy

The robot has 512 KB of SRAM and 5 MB of PSRAM. The rule is simple: **the internal RAM is
for the stacks, the DMA and the TLS; everything big lives in the PSRAM and is allocated
only while it is used.**

| Group | Where | When it is in RAM |
|-------|-------|-------------------|
| scalars and switches (`Settings`) | internal, static (~40 B) | always: the loop reads them every frame |
| Wi-Fi networks | internal, owned by Net | always: needed to join |
| news sources, camera list | PSRAM, `Config::allocStore` | while the page (or the request) needs them |
| news items (24), HTTP/TLS bodies | PSRAM, freed after the fetch | during a fetch |
| framebuffer (368x448), Canvas edges/order | PSRAM | always (the glass) |
| gallery tables, thumbnail (56x56) | PSRAM | while the page is open / the cover is shown |
| MP3 decoder (context + minimp3 scratch) | PSRAM | while the music task exists |
| decoder task stack | internal, heap | 8 KB (2.9 KB used), freed at the stop |
| convert MP3->sparky (whole file, scratch) | PSRAM | during the conversion |
| BLE buffers | internal, static | always (5 KB) |

Measured on the device: static RAM 95.152 B (29.0%, was 127.640 B / 39.0%), boot heap
218.540 B, heap after the web 128 KB with a largest block of 86 KB (was 95 KB / 53 KB),
and after a song 65 KB (was 31 KB): the news TLS needs ~36 KB, so it works even after
listening to music. The per-song 8 KB ID3 buffer is in the PSRAM and the decoder stack is
freed when the music stops.

What is deliberately **not** in the PSRAM: the FreeRTOS task stacks, the I2S/TXD DMA
buffers, the Wi-Fi driver buffers and the mbedtls handshake (the TLS needs a ~36 KB
contiguous block of internal RAM). If a new buffer is needed, put it in the PSRAM with
`heap_caps_malloc(..., MALLOC_CAP_SPIRAM)` and keep the internal one only if it is touched
per sample.

### Flashing ESP-SR Partition (first time only)
```bash
# Using esptool.py
esptool.py --chip esp32s3 --port COMx write_flash 0xC10000 wake_net9.bin

# Or use Arduino CLI with custom partition CSV
arduino-cli upload --fqbn waveshare:esp32-s3:esp32s3_touch_amoled_18_v2 \
                   --port COMx --input-dir build
```

## Emulator (Windows)

Run the firmware on Windows for development/testing without hardware.

### Prerequisites
- **Raylib** 5.x: https://www.raylib.com/
- **MinGW-w64** (g++): https://www.mingw-w64.org/

### Build & Run
```bash
cd emulator
make
./robot_emu.exe
```

### Emulator Controls
| Input | Action |
|-------|--------|
| Click screen | Tap |
| Drag screen | Stroke/pet |
| Hold click | Long press (clock) |
| Click ring around screen | Simulate voice from that direction |
| **V** | Talk (voice burst) |
| **S** | Bang/loud noise |
| **W** | Wake word "Hi ESP" |
| **1-9** | Force expressions |
| **0** | Play selected act |
| **[** **]** | Prev/next act |
| **Y** / **U** | Yes/No acts |
| **H** | Say "HOLA!" |
| **A** | Toggle autonomous |
| **I** | Request info screen |
| **C** | Toggle charging |
| **P** | Screenshot |
| **R** | Record GIF |
| **F** | Speed up (1x→2x→4x→8x→1x) |
| **ENTER** | Pause/resume |
| **←/→** | Move voice direction |
| **Q** | Toggle state graph |

### Automated Scripts
```bash
# Run scripted sequence
./robot_emu.exe --script "2:expr=Happy; 4:shot=captures/happy.png; 5:tap=184,224; 8:quit"
```

Commands: `expr=NAME`, `act=NAME`, `say=TEXT`, `tap=x,y`, `stroke`, `hold=x,y`, `noise`, `voice=DEG`, `wake`, `hour=H`, `battery=PCT`, `charging=0/1`, `auto=0/1`, `states=0/1`, `shot=PATH`, `record`, `quit`

## Serial Console Commands

Open serial monitor (115200 baud) and type:

| Command | Description |
|---------|-------------|
| `help` | Show all commands |
| `expr <name>` | Force expression (e.g. `expr Happy`) |
| `act <name>` | Play act (e.g. `act Butterfly`) |
| `say <text>` | Make robot speak |
| `wifi <ssid> <pass>` | Set Wi-Fi credentials |
| `wifi scan` | Scan networks |
| `volume <0-100>` | Set speaker volume |
| `bright <20-100>` | Set display brightness |
| `voice <name>` | Set Gemini voice |
| `wake <on/off>` | Toggle wake word |
| `sounds <on/off>` | Toggle face chirps |
| `auto <on/off>` | Toggle autonomous behavior |
| `talkend <10/20/30/60>` | Set conversation timeout |
| `info` | Show clock/battery screen |
| `reboot` | Restart device |
| `heap` | Show free heap memory |
| `probe` | Test DNS/TLS/WebSocket to Gemini |

## Configuration (Config.h)

Key tunable parameters:
```cpp
// Display
#define LCD_QSPI_HZ      40000000  // QSPI clock (max 80MHz)
#define FRAME_MS         33        // 30 FPS

// Touch
#define TAP_MAX_MS       280       // Tap timeout
#define HOLD_MS          900       // Long press threshold
#define MOVE_PX          25        // Stroke detection

// On-screen buttons
#define BTN_BAR_HEIGHT   48        // Bottom button bar height
#define BTN_LEFT_X       40        // Left button X
#define BTN_RIGHT_X      328       // Right button X (LCD_WIDTH - 40)
#define BTN_Y            424       // Button Y (bottom)
#define BTN_RADIUS       20        // Touch radius

// Behavior
#define T_DARK_TO_SLEEP_MS 8000    // Dim → sleep
#define T_BORED_MS       120000    // Idle → bored
#define T_LONELY_MS      600000    // Alone → lonely
#define T_SLEEP_MS       2700000   // Sleep duration
#define ACT_CHANCE       0.35      // Random act probability
#define NIGHT_FROM_HOUR  23        // Night mode start
#define NIGHT_TO_HOUR    7         // Night mode end
#define BATTERY_LOW_PCT  15        // Low battery threshold

// Audio
#define SPEAKER_VOLUME   60        // Initial volume 0-100
#define MIC_GAIN_DB      30        // Microphone gain
#define VOICE_LEVEL_MIN  0.004     // Voice detection threshold
#define WAKE_WORD        1         // Enable "Hi ESP"

// Gemini Live
#define GEMINI_MODEL     "gemini-2.5-flash-native-audio-latest"
#define GEMINI_VOICE     "Puck"
#define TALK_IDLE_END_MS 20000     // Silence timeout
#define TALK_MAX_MS      480000    // Max conversation (8 min)
#define TZ_INFO          "CET-1CEST,M3.5.0,M10.5.0/3"
```

## Directory Structure

```
vocat-eyes-amoled/
├── vocat-eyes-amoled.ino      # Main sketch
├── Config.h                   # Hardware pins & tuning
├── secrets.example.h          # Template for secrets
├── partitions.csv             # Flash partition table
├── build.ps1                  # Build/upload/monitor script
├── src/
│   ├── hw/                    # Hardware drivers
│   │   ├── AmoledLcd.*        # CO5300 QSPI driver
│   │   ├── Touch.*            # CST820 touch
│   │   ├── Imu.*              # QMI8658 IMU
│   │   ├── Battery.*          # AXP2101 PMU
│   │   └── Rtc.*              # PCF85063A RTC
│   ├── audio/                 # Audio pipeline
│   │   ├── Codec.*            # ES8311 codec
│   │   ├── AudioIo.*          # I2S stereo out / mono in
│   │   ├── Player.*           # Playback queue + chirps
│   │   ├── Listener.*         # TDM mic processing
│   │   └── WakeWord.*         # ESP-SR WakeNet
│   ├── core/                  # Rendering engine
│   │   ├── Canvas.*           # Anti-aliased rasterizer
│   │   ├── Color.h            # Color definitions
│   │   ├── Font5x7.h          # 5×7 font
│   │   └── MathUtil.h         # Math helpers
│   ├── face/                  # Face system
│   │   ├── FaceTypes.h        # Core types
│   │   ├── FaceRenderer.*     # Eye/mouth/ear drawing
│   │   ├── FaceEngine.*       # Expression/act engine
│   │   ├── FaceMath.h         # Face math
│   │   ├── Expressions.*      # 82 expressions
│   │   ├── ExpressionGraph.*  # Mood transition graph
│   │   ├── Acts.*             # Act registry
│   │   ├── ActList.h          # Act definitions
│   │   ├── ActKit.h           # Act utilities
│   │   ├── Decor.*            # Decorations (halo, etc.)
│   │   ├── ActsProps.cpp      # Prop acts
│   │   ├── ActsMotion.cpp     # Motion acts
│   │   ├── ActsLife.cpp       # Life acts
│   │   └── ActsGames.cpp      # Game acts
│   ├── brain/                 # Behavior
│   │   ├── Sensors.*          # Sensor fusion
│   │   ├── Brain.*            # Mood/state machine
│   │   └── InfoScreen.*       # Clock/battery UI
│   ├── voice/                 # Voice conversation
│   │   ├── Talk.*             # Talk state machine
│   │   ├── GeminiLive.*       # WebSocket client
│   │   └── google_roots.h     # TLS certificates
│   └── ui/                    # On-screen UI
│       ├── WifiSetup.*        # Wi-Fi configuration
│       ├── Settings.*         # Settings screen
│       └── MicIcon.*          # Microphone indicator
└── emulator/                  # Windows emulator
    ├── main.cpp               # Raylib window
    ├── Arduino.h/.cpp         # Arduino API mock
    ├── EmuHw.h                # Emulated hardware
    └── Makefile               # Build with MinGW
```

## Troubleshooting

### Build Errors
| Error | Solution |
|-------|----------|
| `ArduinoJson not found` | `arduino-cli lib install ArduinoJson` |
| `Websockets not found` | `arduino-cli lib install ArduinoWebsockets` |
| `esp32-hal-sr.h not found` | Update ESP32 core: `arduino-cli core update-index && arduino-cli core upgrade esp32:esp32` |
| `PSRAM allocation failed` | Check partition scheme has `esp_sr` partition; enable PSRAM in menuconfig |

### Upload Issues
| Issue | Solution |
|-------|----------|
| Port busy | Close serial monitor, try again |
| `esptool.py` sync failed | Hold BOOT button, press EN on upload start |
| Wrong partition table | Flash `partitions.csv` via menuconfig or `esptool.py` |

### Runtime Issues
| Symptom | Check |
|---------|-------|
| No display | QSPI wiring, `LCD_QSPI_HZ` too high (try 20MHz) |
| Touch not working | I²C address (0x15), INT pin (21), CST820 firmware |
| No audio | ES8311 I²C (0x18), I2S pins, PA_EN (46) high |
| Wake word not working | ESP-SR partition flashed, `WAKE_WORD=1`, mic gain |
| Gemini connection fails | API key valid, Wi-Fi connected, NTP time synced |
| Random reboots | Power supply (USB-C PD 5V/2A min), brownout detector |

### Serial Monitor Tips
- Use `Ctrl+]` to exit `arduino-cli monitor`
- Enable timestamps: `arduino-cli monitor --port COMx --config "timestamp=true"`
- Log to file: `arduino-cli monitor --port COMx > log.txt`

## License

MIT License - See [LICENSE](LICENSE) for details.

## Credits

- **Waveshare** for the excellent ESP32-S3-Touch-AMOLED-1.8 V2 hardware
- **Espressif** for ESP32-S3, ESP-SR, and Arduino core
- **Google** for Gemini Live API
- **Raylib** for the Windows emulator
- Original **vocat-eyes** project for the face/act system design

## Support

- **Issues**: GitHub Issues
- **Discussions**: GitHub Discussions
- **Wiki**: Hardware docs, API reference, act/expression catalog

---

**Made with ❤️ for the ESP32-S3-Touch-AMOLED community**

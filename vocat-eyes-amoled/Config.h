// Hardware map and behaviour tuning for the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2
// ESP32-S3, 1.8" 368x448 AMOLED (CO5300, QSPI) with CST816S capacitive touch
// (CST820 fallback), ES8311 audio codec (speaker + mono microphone), QMI8658 IMU,
// AXP2101 PMU, PCF85063A RTC
#ifndef ROBOT_CONFIG_H
#define ROBOT_CONFIG_H

// ---- Display (CO5300 over QSPI) --------------------------------------------------
#define PIN_LCD_CS       12
#define PIN_LCD_SCLK     11
#define PIN_LCD_SDIO0     4
#define PIN_LCD_SDIO1     5
#define PIN_LCD_SDIO2     6
#define PIN_LCD_SDIO3     7
// No separate RST pin (handled by PMU or not needed for CO5300)
#define LCD_QSPI_HZ    80000000
#define LCD_WIDTH         368
#define LCD_HEIGHT        448
#define LCD_ROTATION       0   // 0..3 - the panel is used in its native orientation
// The panel shows GRAM columns 16..383 (the Waveshare BSP applies an x_gap of
// 0x10). Writing columns 0..367 shifts the picture and cuts 16 px on the right.
#define LCD_X_GAP        16

// ---- Touch (CST816S, with CST820 fallback, on I2C) -------------------------------
#define PIN_I2C_SDA       15
#define PIN_I2C_SCL       14
#define I2C_HZ           400000
#define TOUCH_ADDR       0x15   // CST816S/CST820 default address
#define PIN_TOUCH_INT     21
// Calibration of the raw touch coordinates (0 = no correction)
#define TOUCH_X_OFFSET     0
#define TOUCH_Y_OFFSET     0

// ---- Audio (ES8311 codec, I2S) ---------------------------------------------------
#define PIN_I2S_MCLK      16
#define PIN_I2S_BCLK       9
#define PIN_I2S_WS        45
#define PIN_I2S_DOUT       8   // to ES8311 (speaker)
#define PIN_I2S_DIN       10   // from ES8311 (microphone)
#define PIN_PA_EN         46   // amplifier enable
#define ES8311_ADDR       0x18
#define AUDIO_RATE        16000
#define MIC_GAIN_DB       30

// ---- Microphone geometry -----------------------------------------------------------
// This board has one ES8311 ADC input, not an ES7210 TDM array. AudioIo duplicates the
// mono sample in the two legacy slots; there is therefore no physical direction estimate.
#define MIC_SLOT_LEFT      0   // compatibility slot for the mono source
#define MIC_SLOT_RIGHT     1   // compatibility slot containing the same mono source
#define MIC_SLOT_COUNT     4   // legacy I2S slot count
#define MIC_SPACING_MM     60  // legacy spacing; no second microphone is present

// ---- IMU (QMI8658 on I2C) --------------------------------------------------------
#define IMU_ADDR          0x6B  // QMI8658 default address (0x6A or 0x6B)
#define IMU_SDA           PIN_I2C_SDA
#define IMU_SCL           PIN_I2C_SCL

// ---- Power Management (AXP2101 PMU on I2C) ---------------------------------------
#define PMU_ADDR          0x34  // AXP2101 default address
#define PMU_SDA           PIN_I2C_SDA
#define PMU_SCL           PIN_I2C_SCL
// The PMU is read at 1 Hz: the ADC settles in ~100 ms and the bus is shared with
// the touch, so reading it on every frame is what made it "always none".
#define PWR_PERIOD_MS     1000
#define PWR_BTN_PERIOD_MS  100   // the side button is a human event, 10 Hz is plenty
#define POWER_LOG_MS     10000  // a power sample in the CSV every 10 s
#define MOTION_PERIOD_MS   5000  // the IMU magnitude in the tracker, every 5 s

// ---- RTC (PCF85063A on I2C) ------------------------------------------------------
#define RTC_ADDR          0x51  // PCF85063A default address
#define RTC_SDA           PIN_I2C_SDA
#define RTC_SCL           PIN_I2C_SCL

// ---- SD Card (SDMMC) -------------------------------------------------------------
#define PIN_SD_CLK         2
#define PIN_SD_CMD         1
#define PIN_SD_D0          3

// ---- Other hardware --------------------------------------------------------------
#define PIN_BOOT           0

// ---- Touch pads (for Talk.cpp) ---------------------------------------------------
// The ESP32 internal capacitive touch channels. This board has no such pads:
// GPIO1/GPIO2 are the SD card CMD/CLK lines, so the peripheral must stay off.
#define USE_INTERNAL_TOUCH_PADS 0
#define PIN_TOUCH_PAD1     1   // GPIO1
#define PIN_TOUCH_PAD2     2   // GPIO2
#define PAD_TOUCH_RATIO    1.25f  // touch detection threshold multiplier

// ---- Screen ----------------------------------------------------------------------
#define FRAME_MS          33                // 30 frames per second
#define BACKLIGHT_MAX    255
#define BACKLIGHT_ASLEEP  18                // dim while sleeping
#define BACKLIGHT_DARK_ROOM 90              // used at night (no light sensor)

// ---- Touch -----------------------------------------------------------------------
#define TAP_MAX_MS       280                // shorter than this, and still: a tap
#define HOLD_MS          900                // longer than this, and still: a long press
#define MOVE_PX          25                 // more than this is a stroke (448 px height)
#define POKES_TO_ANNOY   3                  // taps on the eyes in a short time

// ---- On-screen buttons (at bottom of screen) -------------------------------------
// Three on-glass buttons: previous / confirm / next. Each one is a third of the
// width; the bar is half as tall as it is wide. The visible icon is a square
// centred in the button, but the whole third of the width is touchable.
#define BTN_W             (LCD_WIDTH / 3)                     // 122 px
#define BTN_BAR_HEIGHT    (BTN_W / 2)                         // 61 px
#define BTN_ICON          (BTN_BAR_HEIGHT - 12)               // 49 px square icon
#define BTN_LEFT_X        (LCD_WIDTH / 6)                     // 61
#define BTN_MID_X         (LCD_WIDTH / 2)                     // 184
#define BTN_RIGHT_X       (LCD_WIDTH - LCD_WIDTH / 6)         // 307
#define BTN_Y             (LCD_HEIGHT - BTN_BAR_HEIGHT / 2)   // 417
#define BTN_RADIUS        (BTN_ICON / 2)                      // kept for the drawing

// ---- Physical side buttons (Waveshare ESP32-S3-Touch-AMOLED-1.8 V2) --------------
// BOOT button  -> GPIO0, active LOW, external pull-up (also the download strap).
// PWR button   -> not a direct GPIO. It is on the AXP2101 PWRON path; its
//                 conditioned state "SYS_OUT" is readable on the TCA9554 IO
//                 expander pin P4 / EXIO4, active HIGH (high = pressed).
//                 GPIO1 is the microSD CMD line and must NOT be read as a button.
#define PIN_BUTTON_BOOT     0
#define PIN_BUTTON_PWR_EXIO 4             // TCA9554 P4 (EXIO4), active HIGH
// Press shorter than this = short click; longer = long press (both measured on
// release). The PWR hardware powers the board off after ~6 s, so stay below that.
// One long-press threshold for both side buttons. The launcher opens after it
// (from the assistant face), and the same press is "back/home" on every other
// screen. A shorter press never opens the launcher. Still below the ~6 s hardware
// power-off, so a long press can never be mistaken for a power cut.
#define LAUNCHER_LONG_MS    500
// The Game Boy page has its own timing: BOOT/PWR are A/B until one second,
// then the same press is HOME. A separate threshold avoids changing every app.
#define GBC_HOME_LONG_MS    1000
#define PHYS_DEBOUNCE_MS    30            // ignore contact bounce on press
#define BUTTON_DEBOUNCE_MS  400           // (kept for compatibility) min interval between events

// ---- IMU reaction thresholds ----------------------------------------------------
// Delta pitch angle (degrees) that triggers a reaction (changed from static position).
// Raised so a slow lean or a bump does not fire: it takes a deliberate tilt.
#define TILT_DELTA_DEG     15.0f
// Minimum sustained tilt from upright that also triggers a slow-cooldown reaction.
#define TILT_REACT_DEG     40.0f
// Cooldown between IMU reactions in ms.
#define TILT_REACT_COOLDOWN_MS 3500
// Gyro magnitude threshold (dps) for detecting a shake/movement. Raised so desk
// vibration and typing do not fire: a real shake is well above this.
#define GYRO_SHAKE_THR     40.0f
// Linear-acceleration delta used as secondary shake validator (g-force units).
#define SHAKE_DELTA_G      0.25f
// Audio-reactive level thresholds (RMS 0..1). Floor typically ~0.005 in quiet room.
#define AUDIO_BANG_LVL     0.10f         // loud bang → EX_DIZZY
#define AUDIO_VOICE_RATIO  3.0f          // voice = > floor × this ratio
#define AUDIO_WHISPER_RATIO 2.0f         // ambient presence = > floor × this ratio
// Cooldowns so the robot does not spam reactions.
#define AUDIO_BANG_COOL_MS      6000
#define AUDIO_VOICE_COOL_MS    10000
#define AUDIO_WHISPER_COOL_MS  12000

// ---- Behaviour -------------------------------------------------------------------
#define T_DARK_TO_SLEEP_MS  8000UL
#define T_BORED_MS       (2UL * 60 * 1000)
#define T_LONELY_MS      (10UL * 60 * 1000)
#define T_SLEEP_MS       (45UL * 60 * 1000)
#define IDLE_MIN_MS      5000UL
#define IDLE_MAX_MS      13000UL
#define ACT_CHANCE       0.35f
#define HOT_ABOVE_C      31.0f
#define COLD_BELOW_C     12.0f
#define INFO_SCREEN_MS   7000UL
#define NIGHT_FROM_HOUR  23
#define NIGHT_TO_HOUR    7
#define T_NIGHT_SLEEP_MS (3UL * 60 * 1000)
#define BATTERY_LOW_PCT  15
// The pack of this board is a single Li-ion cell (~3.7 V nominal). The PMU gives volts,
// amps and state of charge; the *capacity* is what turns a discharge current into "how
// long is left", and no gauge in the chip knows it: this number is the estimate the info
// page uses (a 1000 mAh cell draws ~120 mA in normal use -> ~8 h).
#define BATTERY_CAPACITY_MAH 1000
// When the PMU does not report a battery current (its ADC answers 0 on this board), the
// remaining time starts from this average draw until the device has measured its own
// discharge rate (Battery.cpp samples the percent slope and stores it). Measured on the
// bench: 84 % -> 10 % in ~2.5 h with the screen on and Wi-Fi up ≈ 30 %/h ≈ 300 mA, so
// the old 140 mA was optimistic by more than an hour.
#define BATTERY_AVG_MA 260

// ---- Sound -----------------------------------------------------------------------
#define SPEAKER_VOLUME   60                 // 0..100 at power up
#define VOICE_LEVEL_MIN  0.004f
#define NOISE_LEVEL_MIN  0.09f
#define WAKE_WORD        1                  // 1 = listens for "Hi ESP" (ESP-SR)
// The WakeNet9 model must be flashed in the "model" partition (0xC10000, 0x3E0000)
// before the wake word can be started: set this to 1 when it is there.
#define WAKE_WORD_MODEL  0

// ---- Talking (Gemini Live) -------------------------------------------------------
#define ROBOT_NAME       "Sparky"
#define GEMINI_MODEL     "gemini-2.0-flash-exp"   // the Live model (both models give 403: the key/API is the blocker)
#define GEMINI_VOICE     "Puck"
#define TALK_IDLE_END_MS 20000UL
#define TALK_MAX_MS      (8UL * 60 * 1000)
#define TZ_INFO          "CET-1CEST,M3.5.0,M10.5.0/3"

#define SERIAL_BAUD      115200

// ---- Web server -----------------------------------------------------------------
// How often the HTTP server is polled, at most. It runs in the loop task, so a
// poll per loop turn (the loop can spin much faster than a frame) would starve
// the glass and the audio decoder. 10 ms is plenty for a browser.
#define WEB_POLL_MS      10

#endif
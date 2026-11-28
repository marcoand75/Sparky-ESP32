# Desktop emulator of the ESP32-S3 firmware: it compiles the real src/ tree (the
# face, the brain, the screens, the audio pipeline) against a mock of the Arduino /
# ESP32 API (Arduino.h -> EmuMocks.h), and drives the firmware's own setup()/loop()
# frame by frame, drawing into the raylib window.
#
# The parts that cannot run on a PC (net, web, ble, video, metrics, the two
# network-backed screens, board init) are implemented as empty stubs in EmuStubs.cpp.
#
# Build:  make            (needs g++ in PATH, see CXX below)
# Run:    robot_emu.exe
# Test:   robot_emu.exe --script "2:quit"

CXX      ?= g++
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -D_USE_MATH_DEFINES -I../src -I. -DEMULATOR -DEMU_LCD_W=368 -DEMU_LCD_H=448
CXXFLAGS += -DGAMEBOY_ENABLE=1 -DMUSIC_ENABLE=1 -DGALLERY_ENABLE=1 -DNEWS_ENABLE=1 -DSTREAM_ENABLE=1
CXXFLAGS += -DBRUCE_APPS_ENABLE=0
# The .d files: a change in a header rebuilds every object that includes it (the mock
# Arduino.h changes often, and a stale object silently links against the old class).
CXXFLAGS += -MMD -MP
LDFLAGS  := -static -static-libgcc -static-libstdc++

# raylib (the window, the input and the audio playback)
RAYLIB   ?= C:/Users/marco/AppData/Local/Temp/kilo/emu-tools/raylib/raylib-6.2_win64_mingw-w64
CXXFLAGS += -I"$(RAYLIB)/include"
LDLIBS   := -L"$(RAYLIB)/lib" -lraylib -lopengl32 -lgdi32 -lwinmm

# ---- the emulator itself ------------------------------------------------------------
SRCS := main.cpp Arduino.cpp EmuStubs.cpp EmuNotifier.cpp EmuConfig.cpp

# ---- the firmware (the visual / logic parts) ----------------------------------------
FW   := ../src
SRCS += \
  $(FW)/main.cpp \
  $(FW)/hw/AmoledLcd.cpp $(FW)/hw/Touch.cpp $(FW)/hw/Imu.cpp $(FW)/hw/Battery.cpp $(FW)/hw/Rtc.cpp \
  $(FW)/audio/Codec.cpp $(FW)/audio/AudioIo.cpp $(FW)/audio/Player.cpp $(FW)/audio/Listener.cpp \
  $(FW)/audio/WakeWord.cpp $(FW)/audio/Spectrum.cpp \
  $(FW)/core/Canvas.cpp $(FW)/core/LogBuffer.cpp \
  $(FW)/core/I18n.cpp $(FW)/core/lang/en.cpp $(FW)/core/lang/it.cpp \
  $(FW)/face/FaceRenderer.cpp $(FW)/face/FaceEngine.cpp $(FW)/face/Expressions.cpp \
  $(FW)/face/ExpressionGraph.cpp $(FW)/face/Decor.cpp $(FW)/face/Acts.cpp $(FW)/face/ActsProps.cpp \
  $(FW)/face/ActsMotion.cpp $(FW)/face/ActsLife.cpp $(FW)/face/ActsGames.cpp \
  $(FW)/brain/Sensors.cpp $(FW)/brain/Brain.cpp $(FW)/brain/InfoScreen.cpp $(FW)/brain/Perf.cpp \
  $(FW)/voice/Talk.cpp $(FW)/voice/GeminiLive.cpp \
  $(FW)/ui/Settings.cpp $(FW)/ui/MicIcon.cpp $(FW)/ui/UiKit.cpp $(FW)/ui/StatusBar.cpp \
  $(FW)/ui/NetActivity.cpp $(FW)/ui/NetBadge.cpp $(FW)/ui/Launcher.cpp $(FW)/ui/MusicScreen.cpp \
  $(FW)/ui/GalleryScreen.cpp $(FW)/ui/AssistantScreen.cpp $(FW)/ui/Diagnostics.cpp \
  $(FW)/ui/GbcScreen.cpp \
  $(FW)/emulator/minigb_apu.cpp \
  $(FW)/ui/WifiSetup.cpp \
  $(FW)/app/Registry.cpp $(FW)/app/InputMap.cpp

OBJS := $(SRCS:.cpp=.o)
DEPS := $(OBJS:.o=.d)
TARGET := robot_emu.exe

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) $(OBJS) $(LDLIBS) $(LDFLAGS) -o $@

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

-include $(DEPS)

clean:
	@powershell -NoProfile -Command "Remove-Item -Path '*.o','*.d' -Force -ErrorAction SilentlyContinue; Remove-Item -Path '..\src\*.o','..\src\*.d' -Recurse -Force -ErrorAction SilentlyContinue; Remove-Item -LiteralPath 'robot_emu.exe' -Force -ErrorAction SilentlyContinue"

.PHONY: all clean

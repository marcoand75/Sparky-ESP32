# Windows emulator for vocat-eyes-amoled using raylib
# Requires: raylib, mingw-w64

CC = g++
CFLAGS = -std=c++17 -O2 -Wall -Wextra -I../src -I. -DEMULATOR -DEMU_LCD_W=368 -DEMU_LCD_H=448
LDFLAGS = -lraylib -lopengl32 -lgdi32 -lwinmm

# Source files
SRC = main.cpp \
      Arduino.cpp \
      ../src/hw/AmoledLcd.cpp \
      ../src/hw/Touch.cpp \
      ../src/hw/Imu.cpp \
      ../src/hw/Battery.cpp \
      ../src/hw/Rtc.cpp \
      ../src/audio/Codec.cpp \
      ../src/audio/AudioIo.cpp \
      ../src/audio/Player.cpp \
      ../src/audio/Listener.cpp \
      ../src/audio/WakeWord.cpp \
      ../src/core/Canvas.cpp \
      ../src/face/FaceRenderer.cpp \
      ../src/face/FaceEngine.cpp \
      ../src/face/Expressions.cpp \
      ../src/face/ExpressionGraph.cpp \
      ../src/face/Decor.cpp \
      ../src/face/Acts.cpp \
      ../src/face/ActsProps.cpp \
      ../src/face/ActsMotion.cpp \
      ../src/face/ActsLife.cpp \
      ../src/face/ActsGames.cpp \
      ../src/brain/Sensors.cpp \
      ../src/brain/Brain.cpp \
      ../src/brain/InfoScreen.cpp \
      ../src/voice/Talk.cpp \
      ../src/voice/GeminiLive.cpp \
      ../src/ui/WifiSetup.cpp \
      ../src/ui/Settings.cpp \
      ../src/ui/MicIcon.cpp

OBJ = $(SRC:.cpp=.o)

TARGET = robot_emu.exe

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) -o $@ $^ $(LDFLAGS)

%.o: %.cpp
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	del $(OBJ) $(TARGET) 2>nul || rm -f $(OBJ) $(TARGET)

.PHONY: all clean
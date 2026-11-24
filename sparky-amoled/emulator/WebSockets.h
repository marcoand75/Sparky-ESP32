#pragma once
// Desktop emulator shim: the WebSocket transport is device-only; the host build
// only needs the WStype_t type name that GeminiLive.h mentions.
#include "Arduino.h"
typedef int WStype_t;

#ifndef SPARKY_VERSION_COMPAT_H
#define SPARKY_VERSION_COMPAT_H

// Include PlatformIO-generated BuildVersion.h when present; standalone builds
// (such as the desktop emulator) fall back safely without requiring pre-gen.
#if defined(__has_include)
#if __has_include("BuildVersion.h")
#include "BuildVersion.h"
#endif
#endif

#ifndef BUILD_VERSION
#define BUILD_VERSION "1.2.0"
#endif

#ifndef FW_VERSION
#define FW_VERSION "1.2.0"
#endif

#endif

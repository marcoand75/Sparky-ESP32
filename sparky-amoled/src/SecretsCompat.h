#ifndef SPARKY_SECRETS_COMPAT_H
#define SPARKY_SECRETS_COMPAT_H

// Include developer-local credentials when present; CI and clean checkouts
// build cleanly with empty defaults (credentials can be set on-device / Web UI).
#if !defined(SPARKY_PUBLIC_BUILD) && defined(__has_include)
#if __has_include("../secrets.h")
#include "../secrets.h"
#endif
#endif

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif

#ifndef WIFI_PASS
#define WIFI_PASS ""
#endif

#ifndef GEMINI_API_KEY
#define GEMINI_API_KEY ""
#endif

#endif

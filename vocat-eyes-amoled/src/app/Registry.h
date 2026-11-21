// The registry of the applications, as the host builds it.
//
// The table lives in main.cpp (kApps) because that is where the screen objects
// live; this header only declares the type and the accessor. Keeping the type in
// one place is what lets the launcher, the host and the web API agree on what an
// app is.
#ifndef APP_REGISTRY_H
#define APP_REGISTRY_H

#include "App.h"

namespace AppRegistry {

// Registers the table (the host calls this once, at the end of the setup).
void begin(const App *apps, int count);
// Every registered app, in registry order. `count` receives how many.
const App *all(int &count);
// The app with this id, or null.
const App *find(AppId id);
// The app with this API path ("music"), or null.
const App *find(const char *apiPath);
// The apps shown in the launcher (skips the hidden ones).
const App *visible(int &count);
// The app the user is looking at, or null (the face).
const App *active();

// The restart hook: the host owns the restart (the shell does it at the top of its
// loop, where the frame and the web are still alive). An app that needs the whole
// internal heap back (the BLE radio, which cannot start next to the web server)
// asks for a restart; the host decides if and when it happens.
void setRestartHook(void (*hook)());
void requestRestart();

}  // namespace AppRegistry

#endif
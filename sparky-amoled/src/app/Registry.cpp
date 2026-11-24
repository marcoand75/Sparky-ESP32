#include "Registry.h"

#include <string.h>

namespace {
const App *gApps = nullptr;
int gCount = 0;
void (*gRestartHook)() = nullptr;
}  // namespace

namespace AppRegistry {

void begin(const App *apps, int count) {
  gApps = apps;
  gCount = count;
}

const App *all(int &count) {
  count = gCount;
  return gApps;
}

const App *find(AppId id) {
  for (int i = 0; i < gCount; i++)
    if (gApps[i].id == id) return &gApps[i];
  return nullptr;
}

const App *find(const char *apiPath) {
  if (!apiPath || !apiPath[0]) return nullptr;
  for (int i = 0; i < gCount; i++)
    if (gApps[i].apiPath && !strcmp(gApps[i].apiPath, apiPath)) return &gApps[i];
  return nullptr;
}

const App *visible(int &count) {
  int n = 0;
  for (int i = 0; i < gCount; i++) n += gApps[i].hidden ? 0 : 1;
  count = n;
  // The table is static: return the first visible row and let the caller walk it
  // with the same skip rule. (The launcher counts before drawing.)
  return gApps;
}

const App *active() {
  for (int i = 0; i < gCount; i++)
    if (gApps[i].isActive && gApps[i].isActive()) return &gApps[i];
  return nullptr;
}

void setRestartHook(void (*hook)()) { gRestartHook = hook; }

void requestRestart() {
  if (gRestartHook) gRestartHook();
}

}  // namespace AppRegistry
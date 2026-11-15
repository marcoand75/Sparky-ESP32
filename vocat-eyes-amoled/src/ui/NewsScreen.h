// The news page: the headlines of the configured feeds ("feeds" in /config.json).
//
// WHY THIS EXISTS
// The robot is a small always-on screen: a few headlines, refreshed when you open the
// page and every quarter of an hour, are useful without a browser. The sources are
// settings like everything else, so the user adds one by editing the same single file
// (no rebuild): "feeds": [{"name":"Hacker News","url":"https://hnrss.org/frontpage"}].
//
// The fetch runs in its own short-lived task: a TLS handshake on the loop task (8 KB)
// would be too close to the stack limit, and the page must not freeze the glass for the
// seconds an HTTPS GET takes.
#ifndef UI_NEWSSCREEN_H
#define UI_NEWSSCREEN_H

#include <stdint.h>

#include "../brain/Sensors.h"
#include "../core/Canvas.h"
#include "../ui/Settings.h"

class NewsScreen {
 public:
  static const int MAX_ITEMS = 24;
  struct Item {
    char title[86];
    char src[12];
  };

  void begin(const Settings *cfg) { cfg_ = cfg; }
  void open();
  void invalidate() { drawn_ = false; }
  void close();
  bool active() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  // The keys (the shell routes them): one step, and "refresh".
  void move(int d);
  void requestRefresh();

  // The web (/api/news) and the serial console.
  int itemCount() const { return count_; }
  const char *itemTitle(int i) const { return (i >= 0 && i < count_) ? items_[i].title : ""; }
  const char *itemSource(int i) const { return (i >= 0 && i < count_) ? items_[i].src : ""; }
  bool loading() const { return loading_; }
  const char *error() const { return err_; }

 private:
  static void fetchTask(void *arg);
  void fetchAll();
  int pageRows() const { return 5; }
  int rowAt(float y) const;

  const Settings *cfg_ = nullptr;
  Item items_[MAX_ITEMS];
  int count_ = 0;
  int cursor_ = 0;
  int scroll_ = 0;
  bool open_ = false;
  bool drawn_ = false;
  bool loading_ = false;
  char err_[40] = {0};
  uint32_t lastFetchMs_ = 0;
  uint32_t fetchedAt_ = 0;
  int dCount_ = -1;
  int dCursor_ = -1;
  bool dLoading_ = false;
  char dErr_[40] = {0};
};

extern NewsScreen newsScreen;

#endif

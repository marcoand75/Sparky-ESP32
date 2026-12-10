// The news page: the headlines of the configured feeds.
//
// WHY THIS EXISTS
// The robot is a small always-on screen: a few headlines, refreshed when you open the
// page and every quarter of an hour, are useful without a browser. The sources are
// settings like everything else, so the user adds one from the web page (the "News"
// tab) or with the API: no rebuild and no file to edit by hand.
//
// The fetch runs in its own short-lived task: a TLS handshake on the loop task (16 KB)
// would be too close to the stack limit, and the page must not freeze the glass for the
// seconds an HTTPS GET takes. The response body and the item list live in PSRAM: the
// internal DRAM is the scarce resource on this board (the TLS handshake needs a ~40 KB
// contiguous block) and an Arduino String of 24 KB would land right in the middle of it.
#ifndef UI_NEWSSCREEN_H
#define UI_NEWSSCREEN_H

#include <stdint.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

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

  void begin();
  void open();
  void invalidate() { drawn_ = false; }
  void close();
  bool active() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  // The keys (the shell routes them): one step, and "refresh".
  void move(int d);
  void requestRefresh();

  // The web (/api/news) and the serial console. The fetch task writes the list from
  // another core: the readers must hold the lock while they read it (without it the
  // page could see "loading: false" together with an empty error).
  void lockState() const;
  void unlockState() const;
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

  // The sources (/feeds.json), loaded in PSRAM when the page opens and freed when it
  // closes: while the page is closed the fetch reads the file into its own temporary
  // store, so nothing stays in RAM for a page nobody is looking at.
  FeedStore *feeds_ = nullptr;
  Item *items_ = nullptr;  // PSRAM
  mutable SemaphoreHandle_t mtx_ = nullptr;
  int count_ = 0;
  int cursor_ = 0;
  int scroll_ = 0;
  bool open_ = false;
  bool drawn_ = false;
  bool loading_ = false;
  char err_[40] = {0};
  uint32_t lastFetchMs_ = 0;
  uint32_t fetchedAt_ = 0;
  uint32_t lastSwipeMs_ = 0;
  int dCount_ = -1;
  int dCursor_ = -1;
  bool dLoading_ = false;
  char dErr_[40] = {0};
};

extern NewsScreen newsScreen;

#endif

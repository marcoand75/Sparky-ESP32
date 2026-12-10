#include "NewsScreen.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../net/Net.h"
#include "NetActivity.h"
#include "../app/Config.h"
#include "UiKit.h"
#include "UiTheme.h"

NewsScreen newsScreen;

namespace {

const uint32_t REFRESH_MS = 15UL * 60UL * 1000UL;  // a quarter of an hour
const uint32_t FETCH_TIMEOUT_MS = 12000;
const size_t MAX_BODY = 24 * 1024;        // the body of one feed
const size_t MAX_HTTP = MAX_BODY + 2048;  // the body plus the headers
// The TLS handshake allocates the input and the output buffers (8 KB + 4 KB with this
  // sdkconfig) plus the context: ~24 KB of contiguous internal heap. The fetch task then
  // takes its 12 KB of stack from the same heap, so the check (made before the task
  // exists) must cover both: 24 + 12 = 36 KB. It was 44000 when the buffers were 16 KB
  // each; with 30 KB of free space the handshake still failed with "memoria bassa".
  const uint32_t TLS_MIN_LARGEST = 36000;

// ---- text helpers -------------------------------------------------------------------
void decodeEntities(char *s) {
  struct Ent {
    const char *in;
    char out;
  };
  static const Ent kEnt[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&#39;", '\''}, {"&apos;", '\''}};
  for (const Ent &e : kEnt) {
    char *p;
    size_t len = strlen(e.in);
    while ((p = strstr(s, e.in))) {
      *p = e.out;
      memmove(p + 1, p + len, strlen(p + len) + 1);
    }
  }
}

// The text of <tag>…</tag> inside a bounded buffer: the searches below never build a
// copy of the feed, they only look at it in place.
int findBytes(const char *hay, size_t len, const char *needle, size_t from = 0) {
  size_t n = strlen(needle);
  if (!n || len < n) return -1;
  for (size_t i = from; i + n <= len; i++) {
    if (hay[i] == needle[0] && memcmp(hay + i, needle, n) == 0) return (int)i;
  }
  return -1;
}

int findChar(const char *hay, size_t len, char c, size_t from = 0) {
  for (size_t i = from; i < len; i++) {
    if (hay[i] == c) return (int)i;
  }
  return -1;
}
// The glass has a 5x7 ASCII font: any byte outside 0x20..0x7E is drawn as '?'. Feeds
// are full of typographic characters (curly quotes, en/em dashes, the ellipsis, the
// non-breaking space): map the common ones to their ASCII twin and drop the rest.
void toAscii(char *s) {
  unsigned char *w = (unsigned char *)s;
  for (unsigned char *p = (unsigned char *)s; *p;) {
    unsigned char c = *p;
    if (c < 0x80) {
      *w++ = c;
      p++;
      continue;
    }
    int len = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
    uint32_t cp = 0;
    if (len == 2 && p[1]) cp = ((uint32_t)(c & 0x1F) << 6) | (p[1] & 0x3F);
    else if (len == 3 && p[1] && p[2]) cp = ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    else if (len == 4 && p[1] && p[2] && p[3])
      cp = ((uint32_t)(c & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) | ((uint32_t)(p[2] & 0x3F) << 6) | (p[3] & 0x3F);
    char rep = 0;
    switch (cp) {
      case 0x2018:
      case 0x2019:
      case 0x02BC: rep = '\''; break;
      case 0x201C:
      case 0x201D: rep = '"'; break;
      case 0x2013:
      case 0x2014:
      case 0x2212: rep = '-'; break;
      case 0x2026: rep = '.'; break;
      case 0x00A0: rep = ' '; break;
      case 0x00B7: rep = '-'; break;
      case 0x2192: rep = '>'; break;
      case 0x00C0: case 0x00C1: case 0x00C2: case 0x00C3: case 0x00C4: rep = 'A'; break;
      case 0x00E0: case 0x00E1: case 0x00E2: case 0x00E3: case 0x00E4: rep = 'a'; break;
      case 0x00C8: case 0x00C9: case 0x00CA: case 0x00CB: rep = 'E'; break;
      case 0x00E8: case 0x00E9: case 0x00EA: case 0x00EB: rep = 'e'; break;
      case 0x00CC: case 0x00CD: case 0x00CE: case 0x00CF: rep = 'I'; break;
      case 0x00EC: case 0x00ED: case 0x00EE: case 0x00EF: rep = 'i'; break;
      case 0x00D2: case 0x00D3: case 0x00D4: case 0x00D5: case 0x00D6: rep = 'O'; break;
      case 0x00F2: case 0x00F3: case 0x00F4: case 0x00F5: case 0x00F6: rep = 'o'; break;
      case 0x00D9: case 0x00DA: case 0x00DB: case 0x00DC: rep = 'U'; break;
      case 0x00F9: case 0x00FA: case 0x00FB: case 0x00FC: rep = 'u'; break;
      case 0x00C7: rep = 'C'; break;
      case 0x00E7: rep = 'c'; break;
      case 0x00D1: rep = 'N'; break;
      case 0x00F1: rep = 'n'; break;
      default: rep = 0; break;  // emoji and the rest: dropped
    }
    if (rep) *w++ = (unsigned char)rep;
    p += len;
  }
  *w = 0;
}


// "Hacker News" -> "HN": the source tag of a row must be tiny.
void shortName(const char *name, char *out, int n) {
  int k = 0;
  bool wordStart = true;
  for (const char *p = name; *p && k < n - 1; p++) {
    if (*p == ' ') {
      wordStart = true;
      continue;
    }
    if (wordStart && isalpha((unsigned char)*p)) {
      out[k++] = (char)toupper((unsigned char)*p);
      wordStart = false;
    }
  }
  if (k == 0) {
    snprintf(out, n, "%.*s", n - 1, name);
    return;
  }
  out[k] = 0;
}

// One line of a headline: cut at a space when possible, ".." when not.
void lineOf(const char *text, int from, float maxW, char *out, int n, int &nextFrom) {
  int len = (int)strlen(text);
  int i = from;
  while (i < len && text[i] == ' ') i++;
  if (i >= len) {
    out[0] = 0;
    nextFrom = len;
    return;
  }
  snprintf(out, n, "%s", text + i);
  if (Canvas::textWidth(out, UiTheme::TEXT_MD) <= maxW) {
    nextFrom = len;
    return;
  }
  // Too long: cut where it fits, preferring the last space.
  int cut = (int)strlen(out);
  while (cut > 1) {
    char t[96];
    snprintf(t, sizeof(t), "%.*s", cut, out);
    if (Canvas::textWidth(t, UiTheme::TEXT_MD) <= maxW) break;
    cut--;
  }
  int space = -1;
  for (int k = cut; k > 1; k--)
    if (text[i + k - 1] == ' ') {
      space = k - 1;
      break;
    }
  int use = (space > 4) ? space : cut;
  bool more = (i + use) < len;
  snprintf(out, n, "%.*s%s", use, text + i, more ? ".." : "");
  nextFrom = i + use;
}

// A chunked body (hnrss and friends) is not valid markup: undo the framing, in place.
// The payload is moved towards the start of the buffer: the destination is always
// before the source, so no second buffer is needed.
size_t dechunkInPlace(char *data, size_t len) {
  size_t i = 0, out = 0;
  while (i < len) {
    size_t e = i;
    while (e + 1 < len && !(data[e] == '\r' && data[e + 1] == '\n')) e++;
    if (e + 1 >= len) break;
    char sizeLine[32];
    size_t n = e - i;
    if (n >= sizeof(sizeLine)) n = sizeof(sizeLine) - 1;
    memcpy(sizeLine, data + i, n);
    sizeLine[n] = 0;
    char *semi = strchr(sizeLine, ';');  // the chunk extensions
    if (semi) *semi = 0;
    long sz = strtol(sizeLine, nullptr, 16);
    if (sz <= 0) break;  // the last chunk is "0"
    i = e + 2;
    if (i + (size_t)sz > len) sz = (long)(len - i);
    memmove(data + out, data + i, (size_t)sz);
    out += (size_t)sz;
    i += (size_t)sz;
    if (i + 1 < len && data[i] == '\r' && data[i + 1] == '\n') i += 2;
  }
  return out;
}

// The answer of one GET: the whole buffer (to free) and the body inside it.
struct HttpResult {
  char *base = nullptr;  // the allocation: free it when the body is done
  char *body = nullptr;  // the body, inside the allocation
  size_t len = 0;
  int code = 0;
};

// A GET with the same shape as the assistant's (plain http or TLS with setInsecure).
// The response is read into a PSRAM buffer: an Arduino String of 24 KB would land in
// the internal heap, exactly where the TLS handshake needs its contiguous block.
bool httpGet(const char *url, HttpResult &out) {
  out.base = nullptr;
  out.body = nullptr;
  out.len = 0;
  out.code = 0;
  if (!url || !url[0]) return false;
  bool https = !strncmp(url, "https://", 8);
  const char *p = https ? url + 8 : (!strncmp(url, "http://", 7) ? url + 7 : url);
  const char *slash = strchr(p, '/');
  String host = slash ? String(p).substring(0, (int)(slash - p)) : String(p);
  String path = slash ? String(slash) : String("/");
  int port = https ? 443 : 80;
  int colon = host.indexOf(':');
  if (colon > 0) {
    port = host.substring(colon + 1).toInt();
    host = host.substring(0, colon);
  }
  if (!host.length()) return false;

  char *raw = (char *)heap_caps_malloc(MAX_HTTP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!raw) raw = (char *)malloc(MAX_HTTP);
  if (!raw) return false;

  WiFiClient plain;
  WiFiClientSecure *secure = nullptr;  // only for https: the plain client costs nothing
  Client *c = nullptr;
  if (https) {
    secure = new WiFiClientSecure();
    secure->setInsecure();  // these are public feeds: no pinning, no certificate store
    c = secure;
  } else {
    c = &plain;
  }
  c->setTimeout(FETCH_TIMEOUT_MS);
  NetActivity::wifi();
  bool connected = c->connect(host.c_str(), port);
  size_t len = 0;
  if (connected) {
    c->printf(
        "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: sparky\r\nAccept: application/rss+xml,"
        "application/atom+xml,text/xml,*/*\r\nConnection: close\r\n\r\n",
        path.c_str(), host.c_str());
    uint32_t t0 = millis();
    while (!c->available() && millis() - t0 < FETCH_TIMEOUT_MS) delay(5);
    uint8_t buf[512];
    while (millis() - t0 < FETCH_TIMEOUT_MS + 8000 && len + 1 < MAX_HTTP) {
      int n = c->readBytes(buf, sizeof(buf));
      if (n > 0) {
        size_t room = MAX_HTTP - 1 - len;
        if ((size_t)n > room) n = (int)room;
        memcpy(raw + len, buf, (size_t)n);
        len += (size_t)n;
        continue;
      }
      if (!c->connected()) break;
      delay(2);
    }
  }
  c->stop();
  delete secure;  // the TLS context goes back to the heap before the next feed
  if (!connected || len == 0) {
    free(raw);
    return false;
  }
  raw[len] = 0;
  int sp = findBytes(raw, len, " ");
  out.code = sp >= 0 ? atoi(raw + sp + 1) : 0;
  int hdr = findBytes(raw, len, "\r\n\r\n");
  size_t bodyStart = hdr >= 0 ? (size_t)hdr + 4 : 0;
  size_t bodyLen = len - bodyStart;
  if (hdr >= 0 && findBytes(raw, (size_t)hdr, "chunked") >= 0) {
    bodyLen = dechunkInPlace(raw + bodyStart, bodyLen);
  }
  out.base = raw;
  out.body = raw + bodyStart;
  out.len = bodyLen;
  return out.code > 0;
}

// Every <item> (RSS) or <entry> (Atom) of one feed becomes a row. The feed is read in
// place: no copy of the body and no copy of the item blocks.
int parseFeed(const char *b, size_t len, const char *src, NewsScreen::Item *out, int from, int max) {
  char tag[12];
  shortName(src, tag, sizeof(tag));
  int n = from;
  size_t pos = 0;
  bool atom = findBytes(b, len, "<item") < 0;
  const char *openTag = atom ? "<entry" : "<item";
  const char *closeTag = atom ? "</entry>" : "</item>";
  while (n < from + max) {
    int s = findBytes(b, len, openTag, pos);
    if (s < 0) break;
    int e = findBytes(b, len, closeTag, (size_t)s);
    if (e < 0) break;
    // The title inside the item block [s, e).
    int ts = findBytes(b, len, "<title", (size_t)s);
    if (ts >= 0 && ts < e) {
      int gt = findChar(b, len, '>', (size_t)ts);
      int te = gt >= 0 ? findBytes(b, len, "</title>", (size_t)gt) : -1;
      if (gt >= 0 && gt < e && te > gt && te < e) {
        char clean[96];
        size_t clen = (size_t)(te - gt - 1);
        if (clen >= sizeof(clean)) clen = sizeof(clean) - 1;
        memcpy(clean, b + gt + 1, clen);
        clean[clen] = 0;
        // CDATA: the text is between the markers.
        char *start = clean;
        if (!strncmp(clean, "<![CDATA[", 9)) {
          start = clean + 9;
          char *end = strstr(start, "]]>");
          if (end) *end = 0;
          else start[0] = 0;
          memmove(clean, start, strlen(start) + 1);
        }
        // The spaces around the text.
        char *t = clean;
        while (*t == ' ' || *t == '\t' || *t == '\r' || *t == '\n') t++;
        size_t tl = strlen(t);
        while (tl && (t[tl - 1] == ' ' || t[tl - 1] == '\t' || t[tl - 1] == '\r' || t[tl - 1] == '\n'))
          t[--tl] = 0;
        if (tl) {
          decodeEntities(t);
          toAscii(t);
          snprintf(out[n].title, sizeof(out[n].title), "%.85s", t);
          snprintf(out[n].src, sizeof(out[n].src), "%.11s", tag);
          n++;
        }
      }
    }
    pos = (size_t)e + 1;
  }
  return n;
}

}  // namespace

// ---- lifecycle ----------------------------------------------------------------------
void NewsScreen::begin() {
  if (!mtx_) mtx_ = xSemaphoreCreateMutex();
  // The list lives in PSRAM: 2.4 KB of internal DRAM is too much for a list that is
  // read a few times a day, and the internal heap is what the TLS handshake needs.
  if (!items_) {
    items_ = (Item *)heap_caps_malloc(sizeof(Item) * MAX_ITEMS, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!items_) items_ = (Item *)malloc(sizeof(Item) * MAX_ITEMS);
  }
}

void NewsScreen::lockState() const {
  if (mtx_) xSemaphoreTake(mtx_, pdMS_TO_TICKS(50));
}

void NewsScreen::unlockState() const {
  if (mtx_) xSemaphoreGive(mtx_);
}

void NewsScreen::open() {
  open_ = true;
  drawn_ = false;
  cursor_ = 0;
  scroll_ = 0;
  // The sources are needed now: one small read, kept in PSRAM while the page is open.
  if (!feeds_) {
    feeds_ = (FeedStore *)Config::allocStore(sizeof(FeedStore));
    if (feeds_) Config::loadFeeds(*feeds_);
    else Serial.println("news: out of memory for the sources");
  }
  // Fresh on open when the list is old (or empty): the page is written when it is read.
  lockState();
  bool stale = count_ == 0 || (uint32_t)(millis() - fetchedAt_) > REFRESH_MS;
  unlockState();
  if (stale) requestRefresh();
}

void NewsScreen::close() {
  open_ = false;
  drawn_ = false;
  // The page is closed: the sources are not needed until the next open.
  if (feeds_) {
    free(feeds_);
    feeds_ = nullptr;
  }
}

void NewsScreen::requestRefresh() {
  lockState();
  if (loading_) {
    unlockState();
    return;
  }
  unlockState();
  if (!Net::connected()) {
    lockState();
    snprintf(err_, sizeof(err_), "senza rete");
    drawn_ = false;
    unlockState();
    return;
  }
  // The TLS handshake needs one contiguous block of ~40 KB in the internal heap (the two
  // 16 KB I/O buffers plus the context). The task stack (12 KB) is taken from the same
  // heap, so the check is done before the task exists and it is deliberately strict.
  uint32_t largest = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (largest < TLS_MIN_LARGEST) {
    lockState();
    snprintf(err_, sizeof(err_), "memoria bassa");
    drawn_ = false;
    unlockState();
    Serial.printf("news: refused, largest %u (need %u)\n", (unsigned)largest, (unsigned)TLS_MIN_LARGEST);
    return;
  }
  lockState();
  err_[0] = 0;
  loading_ = true;
  drawn_ = false;
  unlockState();
  BaseType_t ok = xTaskCreatePinnedToCore(fetchTask, "news", 12288, this, 1, nullptr, 1);
  if (ok != pdPASS) {
    lockState();
    loading_ = false;
    snprintf(err_, sizeof(err_), "task fallita");
    drawn_ = false;
    unlockState();
    Serial.println("news: the fetch task could not be created");
  }
}

void NewsScreen::fetchTask(void *arg) {
  NewsScreen *self = (NewsScreen *)arg;
  self->fetchAll();
  vTaskDelete(nullptr);
}

void NewsScreen::fetchAll() {
  int n = 0;
  bool any = false;
  char err[40] = {0};
// The sources: the page keeps them in PSRAM while it is open, but the fetch runs in its
  // own task and the page can be closed while it is running. The task therefore works on
  // its own copy, read from the small file: close() can free the page's store without any
  // risk of the fetch reading freed memory.
  FeedStore local;
  Config::loadFeeds(local);
  const int feedCount = local.feedCount;
  if (feedCount == 0) snprintf(err, sizeof(err), "nessuna sorgente");
  // The scratch list is in PSRAM too: the static one would be 2.4 KB of internal DRAM.
  Item *tmp = (Item *)heap_caps_malloc(sizeof(Item) * MAX_ITEMS, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!tmp) tmp = (Item *)malloc(sizeof(Item) * MAX_ITEMS);
  if (!tmp) {
    lockState();
    loading_ = false;
    snprintf(err_, sizeof(err_), "memoria bassa");
    drawn_ = false;
    unlockState();
    return;
  }
  for (int f = 0; f < feedCount && n < MAX_ITEMS; f++) {
    HttpResult r;
    bool ok = httpGet(local.feeds[f].url, r) && r.code >= 200 && r.code < 300 && r.len > 32;
    Serial.printf("news: %s -> code %d, %u bytes\n", local.feeds[f].name, r.code, (unsigned)r.len);
    if (!ok) {
      if (!err[0]) snprintf(err, sizeof(err), "errore %s", local.feeds[f].name);
      if (r.base) free(r.base);
      continue;
    }
    any = true;
    n = parseFeed(r.body, r.len, local.feeds[f].name, tmp, n, MAX_ITEMS - n);
    free(r.base);
  }
  // The publish: the readers (the glass and the web) see the old list or the new one,
  // never half of it.
  lockState();
  if (any && items_) {
    memcpy(items_, tmp, sizeof(Item) * (size_t)n);
    count_ = n;
    fetchedAt_ = millis();
    err_[0] = 0;  // at least one feed answered: not an error page
  } else if (err[0]) {
    snprintf(err_, sizeof(err_), "%s", err);
  }
  lastFetchMs_ = millis();
  loading_ = false;
  drawn_ = false;
  int published = count_;
  char publishedErr[40];
  snprintf(publishedErr, sizeof(publishedErr), "%s", err_);
  unlockState();
  free(tmp);
  Serial.printf("news: %d items (%s) at %p\n", published, publishedErr[0] ? publishedErr : "ok", (void *)this);
}

// ---- input --------------------------------------------------------------------------
void NewsScreen::move(int d) {
  if (!open_) return;
  lockState();
  if (count_ == 0) {
    unlockState();
    return;
  }
  int i = cursor_ + (d > 0 ? 1 : -1);
  if (i < 0) i = 0;
  if (i >= count_) i = count_ - 1;
  if (i != cursor_) {
    cursor_ = i;
    drawn_ = false;
  }
  unlockState();
}

int NewsScreen::rowAt(float y) const {
  // Same geometry as draw(): five two-line rows.
  const float top = -12.0f, pitch = 17.2f;
  for (int k = 0; k < pageRows(); k++) {
    float y0 = top + k * pitch;
    if (y0 + 15.0f > UiTheme::LIST_BOTTOM) break;
    if (y >= y0 && y < y0 + 15.0f) return scroll_ + k;
  }
  return -1;
}

void NewsScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;
  // A tap selects the row under the finger; a tap elsewhere asks for fresh news.
  if (s.gesture == G_TAP) {
    int r = rowAt(s.gestureY);
    lockState();
    bool valid = r >= 0 && r < count_;
    if (valid) {
      cursor_ = r;
      drawn_ = false;
    }
    unlockState();
    if (!valid && s.gestureY > -26.0f) requestRefresh();
  } else if (s.gesture == G_SWIPE_UP || s.gesture == G_SWIPE_DOWN) {
    if ((uint32_t)(nowMs - lastSwipeMs_) >= UiTheme::SWIPE_COOLDOWN_MS) {
      lastSwipeMs_ = nowMs;
      move(s.gesture == G_SWIPE_UP ? 1 : -1);
    }
  }
  // The timer: refresh while the page is open, if the network is there.
  lockState();
  bool due = !loading_ && fetchedAt_ && (uint32_t)(nowMs - fetchedAt_) > REFRESH_MS;
  unlockState();
  if (due && Net::connected()) requestRefresh();
}

// ---- drawing ------------------------------------------------------------------------
void NewsScreen::draw(Canvas &c, uint32_t nowMs) {
  if (!open_) return;
  // A snapshot of the state: the fetch task writes the list from the other core.
  char titles[5][86];
  char tags[5][12];
  int count = 0, cursor = 0, scroll = 0;
  bool loading = false;
  char err[40] = {0};
  uint32_t fetched = 0;
  lockState();
  count = count_;
  cursor = cursor_;
  scroll = scroll_;
  loading = loading_;
  fetched = fetchedAt_;
  snprintf(err, sizeof(err), "%s", err_);
  for (int k = 0; k < pageRows(); k++) {
    titles[k][0] = 0;
    tags[k][0] = 0;
    int i = scroll + k;
    if (i >= 0 && i < count_ && items_) {
      snprintf(titles[k], sizeof(titles[k]), "%s", items_[i].title);
      snprintf(tags[k], sizeof(tags[k]), "%s", items_[i].src);
    }
  }
  unlockState();

  bool changed = !drawn_ || dCount_ != count || dCursor_ != cursor || dLoading_ != loading ||
                 strcmp(dErr_, err);
  if (!changed) return;
  drawn_ = true;
  dCount_ = count;
  dCursor_ = cursor;
  dLoading_ = loading;
  snprintf(dErr_, sizeof(dErr_), "%s", err);

  UiKit::beginPage(c);
  char right[12];
  snprintf(right, sizeof(right), "%d", count);
  UiKit::header(c, "NEWS", right);

  // The status line: loading, error, or the source and the age of the list.
  char st[72];
  if (loading) {
    snprintf(st, sizeof(st), "carico...");
  } else if (err[0]) {
    snprintf(st, sizeof(st), "%s", err);
  } else {
    int age = fetched ? (int)((nowMs - fetched) / 60000UL) : 0;
    int feeds = feeds_ ? (int)feeds_->feedCount : 0;
    // Plain ASCII: the middle dot and the other typographic characters are not in the
    // 5x7 font (they used to print as "??").
    snprintf(st, sizeof(st), "%d %s - %dm", feeds, feeds == 1 ? "sorgente" : "sorgenti", age);
  }
  c.text(UiTheme::MARGIN, -22.0f, st, UiTheme::TEXT_MD,
         Paint(loading ? UiTheme::WARN : (err[0] ? UiTheme::ERR : UiTheme::MUTED)));

  if (count == 0) {
    c.textCentered(UiTheme::W * 0.5f, 20.0f, loading ? "..." : "nessuna notizia", UiTheme::TEXT_MD,
                   Paint(UiTheme::MUTED));
  } else {
    // Five rows of two lines each: a headline that gives up after 19 characters says
    // nothing, and ".." only at the end of the second line keeps it readable.
    const float top = -12.0f, pitch = 17.2f;
    int rows = pageRows();
    if (cursor < scroll) scroll = cursor;
    if (cursor >= scroll + rows) scroll = cursor - rows + 1;
    for (int k = 0; k < rows; k++) {
      int i = scroll + k;
      if (i >= count) break;
      const char *t = titles[k];
      if (!t[0]) continue;
      float y = top + k * pitch;
      bool sel = (i == cursor);
      // A thin marker on the selected row instead of a full card: the texts are dense.
      if (sel) c.fillRect(UiTheme::MARGIN, y - 0.4f, 1.2f, 15.4f, Paint(UiTheme::ACCENT));
      const float tx = UiTheme::MARGIN + (sel ? 4.0f : 2.0f);
      const float maxW = UiTheme::W - UiTheme::MARGIN - tx;
      char l1[96] = {0}, l2[96] = {0};
      const char *tag = tags[k];
      float tagW = Canvas::textWidth(tag, UiTheme::TEXT_MD);
      int next = 0;
      lineOf(t, 0, maxW, l1, sizeof(l1), next);
      // The second line shares its row with the source tag: wrap inside the space that
      // is left, or the headline runs under "HN".
      lineOf(t, next, maxW - tagW - 2.0f, l2, sizeof(l2), next);
      c.text(tx, y, l1, UiTheme::TEXT_MD, Paint(sel ? UiTheme::TEXT : UiTheme::TEXT, sel ? 1.0f : 0.86f));
      if (l2[0]) c.text(tx, y + 7.6f, l2, UiTheme::TEXT_MD, Paint(sel ? UiTheme::TEXT : UiTheme::MUTED, sel ? 1.0f : 0.86f));
      c.text(UiTheme::W - UiTheme::MARGIN - tagW, y + 7.6f, tag, UiTheme::TEXT_MD, Paint(UiTheme::ACCENT, 0.55f));
    }
  }
  UiKit::footer(c, "ok: aggiorna");
}

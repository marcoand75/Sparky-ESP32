#include "NewsScreen.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <stdio.h>
#include <string.h>

#include "../net/Net.h"
#include "NetActivity.h"
#include "UiKit.h"
#include "UiTheme.h"

NewsScreen newsScreen;

namespace {

const uint32_t REFRESH_MS = 15UL * 60UL * 1000UL;  // a quarter of an hour
const uint32_t FETCH_TIMEOUT_MS = 12000;
const int MAX_BODY = 48 * 1024;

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

// The text of <tag>…</tag> inside `blk`, CDATA unwrapped.
bool tagText(const String &blk, const char *tag, String &out) {
  String open = String("<") + tag;
  int s = blk.indexOf(open);
  if (s < 0) return false;
  int gt = blk.indexOf('>', s);
  if (gt < 0) return false;
  int e = blk.indexOf(String("</") + tag + ">", gt);
  if (e < 0) return false;
  String t = blk.substring(gt + 1, e);
  if (t.startsWith("<![CDATA[")) {
    int a = t.indexOf("[CDATA[") + 7;
    int b = t.indexOf("]]>");
    t = (b > a) ? t.substring(a, b) : t.substring(a);
  }
  t.trim();
  out = t;
  return out.length() > 0;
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
void lineOf(const String &text, int from, float maxW, char *out, int n, int &nextFrom) {
  int len = (int)text.length();
  int i = from;
  while (i < len && text[i] == ' ') i++;
  if (i >= len) {
    out[0] = 0;
    nextFrom = len;
    return;
  }
  String rest = text.substring(i);
  snprintf(out, n, "%s", rest.c_str());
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
    if (rest[k - 1] == ' ') {
      space = k - 1;
      break;
    }
  int use = (space > 4) ? space : cut;
  bool more = (i + use) < len;
  snprintf(out, n, "%s%s", rest.substring(0, use).c_str(), more ? ".." : "");
  nextFrom = i + use;
}

// A chunked body (hnrss and friends) is not valid markup: undo the framing.
String dechunk(const String &raw) {
  String out;
  out.reserve(raw.length() / 2);
  int i = 0;
  while (i < (int)raw.length()) {
    int e = raw.indexOf("\r\n", i);
    if (e < 0) break;
    long sz = strtol(raw.substring(i, e).c_str(), nullptr, 16);
    if (sz <= 0) break;
    int start = e + 2;
    out.concat(raw.substring(start, start + (int)sz));
    i = start + (int)sz + 2;
  }
  return out;
}

// A GET with the same shape as the assistant's (plain http or TLS with setInsecure).
bool httpGet(const char *url, String &body, int &code) {
  code = 0;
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

  WiFiClient plain;
  WiFiClientSecure secure;
  Client *c = nullptr;
  if (https) {
    secure.setInsecure();  // these are public feeds: no pinning, no certificate store
    c = &secure;
  } else {
    c = &plain;
  }
  c->setTimeout(FETCH_TIMEOUT_MS);
  NetActivity::wifi();
  if (!c->connect(host.c_str(), port)) return false;
  c->printf("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: voki\r\nAccept: application/rss+xml,application/atom+xml,text/xml,*/*\r\nConnection: close\r\n\r\n",
            path.c_str(), host.c_str());
  uint32_t t0 = millis();
  while (!c->available() && millis() - t0 < FETCH_TIMEOUT_MS) delay(5);
  String resp;
  resp.reserve(8192);
  uint8_t buf[512];
  while (millis() - t0 < FETCH_TIMEOUT_MS + 8000 && (int)resp.length() < MAX_BODY) {
    int n = c->readBytes(buf, sizeof(buf));
    if (n > 0) {
      resp.concat((const char *)buf, n);
      continue;
    }
    if (!c->connected()) break;
    delay(2);
  }
  c->stop();
  int sp = resp.indexOf(' ');
  code = sp >= 0 ? resp.substring(sp + 1).toInt() : 0;
  int hdr = resp.indexOf("\r\n\r\n");
  body = hdr >= 0 ? resp.substring(hdr + 4) : resp;
  if (hdr >= 0 && resp.substring(0, hdr).indexOf("chunked") >= 0) body = dechunk(body);
  return code > 0;
}

// Every <item> (RSS) or <entry> (Atom) of one feed becomes a row.
int parseFeed(const String &b, const char *src, NewsScreen::Item *out, int from, int max) {
  char tag[12];
  shortName(src, tag, sizeof(tag));
  int n = from;
  int pos = 0;
  bool atom = false;
  if (b.indexOf("<item") < 0) atom = true;
  const char *close = atom ? "</entry>" : "</item>";
  while (n < from + max) {
    int s = b.indexOf(atom ? "<entry" : "<item", pos);
    if (s < 0) break;
    int e = b.indexOf(close, s);
    if (e < 0) break;
    String blk = b.substring(s, e);
    String t;
    if (tagText(blk, "title", t)) {
      char clean[96];
      snprintf(clean, sizeof(clean), "%s", t.c_str());
      decodeEntities(clean);
      toAscii(clean);
      snprintf(out[n].title, sizeof(out[n].title), "%.85s", clean);
      snprintf(out[n].src, sizeof(out[n].src), "%.11s", tag);
      n++;
    }
    pos = e + 1;
  }
  return n;
}

}  // namespace

// ---- lifecycle ----------------------------------------------------------------------
void NewsScreen::open() {
  open_ = true;
  drawn_ = false;
  cursor_ = 0;
  scroll_ = 0;
  // Fresh on open when the list is old (or empty): the page is written when it is read.
  if (count_ == 0 || (uint32_t)(millis() - fetchedAt_) > REFRESH_MS) requestRefresh();
}

void NewsScreen::close() {
  open_ = false;
  drawn_ = false;
}

void NewsScreen::requestRefresh() {
  if (loading_) return;
  if (!Net::connected()) {
    snprintf(err_, sizeof(err_), "senza rete");
    drawn_ = false;
    return;
  }
  // TLS needs a contiguous block. 30 KB is the size the first fetch has always used on
  // this board (largest free is ~35 KB at rest); below that a handshake fails or takes
  // the last usable block with it.
  if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < 30000) {
    snprintf(err_, sizeof(err_), "memoria bassa");
    drawn_ = false;
    Serial.printf("news: refused, largest %u\n",
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    return;
  }
  err_[0] = 0;
  loading_ = true;
  drawn_ = false;
  xTaskCreatePinnedToCore(fetchTask, "news", 12288, this, 1, nullptr, 1);
}

void NewsScreen::fetchTask(void *arg) {
  NewsScreen *self = (NewsScreen *)arg;
  self->fetchAll();
  vTaskDelete(nullptr);
}

void NewsScreen::fetchAll() {
  static Item tmp[MAX_ITEMS];
  int n = 0;
  bool any = false;
  err_[0] = 0;
  int feeds = cfg_ ? (int)cfg_->feedCount : 0;
  if (feeds == 0) snprintf(err_, sizeof(err_), "nessuna sorgente");
  for (int f = 0; f < feeds && n < MAX_ITEMS; f++) {
    String body;
    int code = 0;
    bool ok = httpGet(cfg_->feeds[f].url, body, code) && code >= 200 && code < 300 && body.length() > 32;
    Serial.printf("news: %s -> code %d, %u bytes\n", cfg_->feeds[f].name, code, (unsigned)body.length());
    if (!ok) {
      if (!err_[0]) snprintf(err_, sizeof(err_), "errore %s", cfg_->feeds[f].name);
      continue;
    }
    any = true;
    n = parseFeed(body, cfg_->feeds[f].name, tmp, n, MAX_ITEMS - n);
  }
  if (any) {
    count_ = n;
    for (int i = 0; i < n; i++) items_[i] = tmp[i];
    fetchedAt_ = millis();
    if (err_[0]) err_[0] = 0;  // at least one feed answered: not an error page
  }
  lastFetchMs_ = millis();
  loading_ = false;
  drawn_ = false;
  // The task wrote items_ while the UI was showing "carico…": no half list is ever drawn.
  Serial.printf("news: %d items (%s)\n", count_, err_[0] ? err_ : "ok");
}

// ---- input --------------------------------------------------------------------------
void NewsScreen::move(int d) {
  if (!open_ || count_ == 0) return;
  int i = cursor_ + (d > 0 ? 1 : -1);
  if (i < 0) i = 0;
  if (i >= count_) i = count_ - 1;
  if (i == cursor_) return;
  cursor_ = i;
  drawn_ = false;
}

int NewsScreen::rowAt(float y) const {
  // Same geometry as draw(): five two-line rows.
  const float top = -12.0f, pitch = 17.2f;
  for (int k = 0; k < pageRows(); k++) {
    float y0 = top + k * pitch;
    if (y >= y0 && y < y0 + 15.0f) return scroll_ + k;
  }
  return -1;
}

void NewsScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;
  // A tap selects the row under the finger; a tap elsewhere asks for fresh news.
  if (s.gesture == G_TAP) {
    int r = rowAt(s.gestureY);
    if (r >= 0 && r < count_) {
      cursor_ = r;
      drawn_ = false;
    } else if (s.gestureY > -26.0f) {
      requestRefresh();
    }
  } else if (s.gesture == G_SWIPE_UP) {
    move(1);
  } else if (s.gesture == G_SWIPE_DOWN) {
    move(-1);
  }
  // The timer: refresh while the page is open, if the network is there.
  if (!loading_ && fetchedAt_ && (uint32_t)(nowMs - fetchedAt_) > REFRESH_MS && Net::connected()) requestRefresh();
}

// ---- drawing ------------------------------------------------------------------------
void NewsScreen::draw(Canvas &c, uint32_t nowMs) {
  if (!open_) return;
  bool changed = !drawn_ || dCount_ != count_ || dCursor_ != cursor_ || dLoading_ != loading_ || strcmp(dErr_, err_);
  if (!changed) return;
  drawn_ = true;
  dCount_ = count_;
  dCursor_ = cursor_;
  dLoading_ = loading_;
  snprintf(dErr_, sizeof(dErr_), "%s", err_);

  UiKit::beginPage(c);
  char right[12];
  snprintf(right, sizeof(right), "%d", count_);
  UiKit::header(c, "NEWS", right);

  // The status line: loading, error, or the source and the age of the list.
  char st[72];
  if (loading_) {
    snprintf(st, sizeof(st), "carico...");
  } else if (err_[0]) {
    snprintf(st, sizeof(st), "%s", err_);
  } else {
    int age = fetchedAt_ ? (int)((nowMs - fetchedAt_) / 60000UL) : 0;
    int feeds = cfg_ ? (int)cfg_->feedCount : 0;
    // Plain ASCII: the middle dot and the other typographic characters are not in the
    // 5x7 font (they used to print as "??").
    snprintf(st, sizeof(st), "%d %s - %dm", feeds, feeds == 1 ? "sorgente" : "sorgenti", age);
  }
  c.text(UiTheme::MARGIN, -22.0f, st, UiTheme::TEXT_MD,
         Paint(loading_ ? UiTheme::WARN : (err_[0] ? UiTheme::ERR : UiTheme::MUTED)));

  if (count_ == 0) {
    c.textCentered(UiTheme::W * 0.5f, 20.0f, loading_ ? "..." : "nessuna notizia", UiTheme::TEXT_MD,
                   Paint(UiTheme::MUTED));
  } else {
    // Five rows of two lines each: a headline that gives up after 19 characters says
    // nothing, and ".." only at the end of the second line keeps it readable.
    const float top = -12.0f, pitch = 17.2f;
    int rows = pageRows();
    if (cursor_ < scroll_) scroll_ = cursor_;
    if (cursor_ >= scroll_ + rows) scroll_ = cursor_ - rows + 1;
    for (int k = 0; k < rows; k++) {
      int i = scroll_ + k;
      if (i >= count_) break;
      float y = top + k * pitch;
      bool sel = (i == cursor_);
      // A thin marker on the selected row instead of a full card: the texts are dense.
      if (sel) c.fillRect(UiTheme::MARGIN, y - 0.4f, 1.2f, 15.4f, Paint(UiTheme::ACCENT));
      const float tx = UiTheme::MARGIN + (sel ? 4.0f : 2.0f);
      const float maxW = UiTheme::W - UiTheme::MARGIN - tx;
      String t = items_[i].title;
      char l1[96] = {0}, l2[96] = {0};
      char tag[12];
      snprintf(tag, sizeof(tag), "%s", items_[i].src);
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

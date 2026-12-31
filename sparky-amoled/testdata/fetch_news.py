"""Fetch the news of the device and save it as a demo snapshot.

The device keeps its own list (GET /api/news). On a board with a tight internal heap the
fetch is refused ("memoria bassa": the TLS handshake wants 36 KB of contiguous DRAM and
the largest free block is smaller), so this script can fall back to the same feed URLs,
parsed exactly like the firmware does (src/ui/NewsScreen.cpp: parseFeed).

usage:
  py fetch_news.py --out device/news.json
  py fetch_news.py --device http://192.168.1.100 --out device/news.json --force-feeds
"""
import argparse
import json
import os
import re
import ssl
import sys
import urllib.error
import urllib.request

# The same sources the device is configured with (GET /api/news/sources).
DEFAULT_FEEDS = [
    ("Hacker News", "https://hnrss.org/frontpage"),
    ("BBC World", "https://feeds.bbci.co.uk/news/world/rss.xml"),
]

MAX_ITEMS = 24            # NewsScreen::MAX_ITEMS
TITLE_MAX = 85            # title[86]
SRC_MAX = 11              # src[12]
MAX_BODY = 24 * 1024      # the body of one feed, as on the device

# The firmware draws only ASCII: the typographic characters become their ASCII twin and
# the rest is dropped (src/ui/NewsScreen.cpp: toAscii).
_ASCII_MAP = {
    0x2018: "'", 0x2019: "'", 0x02BC: "'",
    0x201C: '"', 0x201D: '"',
    0x2013: "-", 0x2014: "-", 0x2212: "-",
    0x2026: ".", 0x00A0: " ", 0x00B7: "-", 0x2192: ">",
    0x00C0: "A", 0x00C1: "A", 0x00C2: "A", 0x00C3: "A", 0x00C4: "A",
    0x00E0: "a", 0x00E1: "a", 0x00E2: "a", 0x00E3: "a", 0x00E4: "a",
    0x00C8: "E", 0x00C9: "E", 0x00CA: "E", 0x00CB: "E",
    0x00E8: "e", 0x00E9: "e", 0x00EA: "e", 0x00EB: "e",
    0x00CC: "I", 0x00CD: "I", 0x00CE: "I", 0x00CF: "I",
    0x00EC: "i", 0x00ED: "i", 0x00EE: "i", 0x00EF: "i",
    0x00D2: "O", 0x00D3: "O", 0x00D4: "O", 0x00D5: "O", 0x00D6: "O",
    0x00F2: "o", 0x00F3: "o", 0x00F4: "o", 0x00F5: "o", 0x00F6: "o",
    0x00D9: "U", 0x00DA: "U", 0x00DB: "U", 0x00DC: "U",
    0x00F9: "u", 0x00FA: "u", 0x00FB: "u", 0x00FC: "u",
    0x00C7: "C", 0x00E7: "c", 0x00D1: "N", 0x00F1: "n",
}

_ENTITY_MAP = {
    "amp": "&",
    "lt": "<",
    "gt": ">",
    "quot": '"',
    "apos": "'",
    "#39": "'",
    "#34": '"',
}


def decode_entities(text):
    def replace(match):
        return _ENTITY_MAP.get(match.group(1), match.group(0))

    return re.sub(r"&([a-z]+|#\d+);", replace, text)


def to_ascii(text):
    out = []
    for ch in text:
        code = ord(ch)
        if code < 0x80:
            out.append(ch)
            continue
        out.append(_ASCII_MAP.get(code, ""))
    return "".join(out)


def short_name(name):
    """'Hacker News' -> 'HN', 'BBC World' -> 'BW' (NewsScreen: shortName)."""
    out = []
    word_start = True
    for ch in name:
        if ch == " ":
            word_start = True
            continue
        if word_start and ch.isalpha():
            out.append(ch.upper())
            word_start = False
    if not out:
        return name[:SRC_MAX]
    return "".join(out)[:SRC_MAX]


def parse_feed(body, src, limit):
    """The firmware's parseFeed: every <item>/<entry> title becomes a row."""
    atom = "<item" not in body
    open_tag, close_tag = ("<entry", "</entry>") if atom else ("<item", "</item>")
    rows = []
    pos = 0
    while len(rows) < limit:
        start = body.find(open_tag, pos)
        if start < 0:
            break
        end = body.find(close_tag, start)
        if end < 0:
            break
        title_start = body.find("<title", start)
        if 0 <= title_start < end:
            gt = body.find(">", title_start)
            te = body.find("</title>", gt + 1) if gt >= 0 else -1
            if gt >= 0 and gt < end and te > gt and te < end:
                clean = body[gt + 1:te]
                if clean.startswith("<![CDATA["):
                    clean = clean[9:]
                    close = clean.find("]]>")
                    clean = clean[:close] if close >= 0 else ""
                clean = clean.strip(" \t\r\n")
                if clean:
                    clean = to_ascii(decode_entities(clean))
                    rows.append({"t": clean[:TITLE_MAX], "s": short_name(src)})
        pos = end + 1
    return rows


def fetch_feed(url):
    request = urllib.request.Request(url, headers={"User-Agent": "sparky-testdata/1.0"})
    context = ssl.create_default_context()
    with urllib.request.urlopen(request, timeout=20, context=context) as answer:
        return answer.read(MAX_BODY).decode("utf-8", "replace")


def from_device(base):
    try:
        with urllib.request.urlopen(base.rstrip("/") + "/api/news", timeout=30) as answer:
            payload = json.loads(answer.read().decode("utf-8", "replace"))
    except Exception as exc:  # the board may be offline or busy
        return None, "device unreachable: %s" % exc
    if payload.get("count"):
        return payload, "device"
    return payload, payload.get("error") or "empty list"


def from_feeds(feeds):
    items = []
    errors = []
    for name, url in feeds:
        try:
            body = fetch_feed(url)
        except Exception as exc:
            errors.append("%s: %s" % (name, exc))
            continue
        rows = parse_feed(body, name, MAX_ITEMS - len(items))
        if not rows:
            errors.append("%s: no title" % name)
        items.extend(rows)
    return items, errors


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--device", default=os.environ.get("SPARKY_URL", "http://192.168.1.100"))
    parser.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "device", "news.json"))
    parser.add_argument("--force-feeds", action="store_true",
                        help="skip the device and read the feeds directly")
    args = parser.parse_args()

    provenance = ""
    items = []
    device_payload = None
    if not args.force_feeds:
        device_payload, provenance = from_device(args.device)
        if device_payload and device_payload.get("count"):
            items = device_payload.get("items", [])
            provenance = "device (%s)" % args.device
        else:
            print("device: %s" % provenance)
            provenance = ""

    if not items:
        items, errors = from_feeds(DEFAULT_FEEDS)
        provenance = "direct feeds (the device refused its own fetch)"
        if errors:
            provenance += " - " + "; ".join(errors)

    payload = {
        "ok": True,
        "loading": False,
        "count": len(items),
        "error": "",
        "items": items[:MAX_ITEMS],
        "_provenance": provenance,
        "_feeds": [{"name": name, "url": url} for name, url in DEFAULT_FEEDS],
    }
    if device_payload and not device_payload.get("count"):
        payload["_device_error"] = device_payload.get("error", "")

    target = os.path.abspath(args.out)
    os.makedirs(os.path.dirname(target), exist_ok=True)
    with open(target, "w", encoding="utf-8") as handle:
        json.dump(payload, handle, indent=2, ensure_ascii=False)
        handle.write("\n")
    print("saved %d items -> %s (%s)" % (len(payload["items"]), target, provenance))
    return 0 if payload["items"] else 1


if __name__ == "__main__":
    sys.exit(main())

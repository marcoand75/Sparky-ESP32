"""Screenshot + layout analysis for the glass (368x448, 24-bit BMP from /api/screen.bmp).

Writes <name>.bmp, then prints an ASCII map (one char per 4x8 px cell) and the ink
coverage per band of the page, so a layout can be checked without eyes on the glass.

    python shot.py <app> [name]        open the app, wait, capture
    python shot.py -raw <name>         capture without opening anything
"""
import json
import os
import sys
import time
import urllib.request

IP = os.environ.get("SPARKY_IP", "192.168.1.100")
PAL = [
    ((0x0B, 0x0F, 0x18), " "),   # BG
    ((0x14, 0x1B, 0x2B), "."),   # SURFACE
    ((0x1B, 0x23, 0x34), ","),   # ROW
    ((0x24, 0x50, 0x6B), "s"),   # ROW_SEL
    ((0x27, 0x32, 0x4A), "-"),   # LINE
    ((0x8A, 0x93, 0xA6), "+"),   # MUTED
    ((0xFF, 0xFF, 0xFF), "#"),   # TEXT
    ((0x35, 0xE0, 0xFF), "A"),   # ACCENT
    ((0x50, 0xFF, 0xBE), "G"),   # OK
    ((0xFF, 0xB0, 0x20), "Y"),   # WARN
    ((0xFF, 0x40, 0x30), "R"),   # ERR
    ((0xE0, 0xE0, 0xE0), "w"),   # near-white (anti-aliased text)
]
INK = set("s#+AGYRw")


def get(path, binary=True):
    with urllib.request.urlopen("http://%s%s" % (IP, path), timeout=20) as r:
        return r.read() if binary else r.read().decode("utf-8", "replace")


def post(path):
    req = urllib.request.Request("http://%s%s" % (IP, path), method="POST")
    with urllib.request.urlopen(req, timeout=20) as r:
        r.read()


def load_bmp(b):
    off = int.from_bytes(b[10:14], "little")
    w = int.from_bytes(b[18:22], "little")
    h = int.from_bytes(b[22:26], "little")
    bpp = int.from_bytes(b[28:30], "little")
    stride = ((w * bpp // 8) + 3) & ~3
    rows = []
    for y in range(h):
        base = off + (h - 1 - y) * stride      # bottom-up
        row = []
        for x in range(w):
            p = base + x * (bpp // 8)
            row.append((b[p + 2], b[p + 1], b[p]))   # BGR -> RGB
        rows.append(row)
    return w, h, rows


def near(c, t, tol=26):
    return abs(c[0] - t[0]) <= tol and abs(c[1] - t[1]) <= tol and abs(c[2] - t[2]) <= tol


def classify(c):
    best, bd = "?", 1 << 30
    for t, ch in PAL:
        d = abs(c[0] - t[0]) + abs(c[1] - t[1]) + abs(c[2] - t[2])
        if d < bd:
            best, bd = ch, d
    return best if bd < 90 else "o"


def main():
    args = sys.argv[1:]
    name = "shot"
    lum = "-lum" in args
    if "-raw" in args:
        rest = [a for a in args if a not in ("-raw", "-lum")]
        if rest:
            name = rest[0]
    else:
        rest = [a for a in args if a not in ("-raw", "-lum")]
        app = rest[0] if rest else "launcher"
        name = rest[1] if len(rest) > 1 else app
        post("/api/app/" + app)
        time.sleep(1.6)
    b = get("/api/screen.bmp")
    # The BMPs land in tools/out (created on demand), next to this script.
    out_dir = os.path.join(os.path.dirname(os.path.abspath(__file__)), "out")
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, name + ".bmp")
    with open(path, "wb") as f:
        f.write(b)
    w, h, rows = load_bmp(b)
    if lum:
        print("== %s  %dx%d (luminance) ==" % (name, w, h))
        CW, CH = 4, 8
        for cy in range(h // CH):
            line = ""
            for cx in range(w // CW):
                tot = 0
                for y in range(cy * CH, cy * CH + CH):
                    for x in range(cx * CW, cx * CW + CW):
                        r, g, bl = rows[y][x]
                        tot += (r * 30 + g * 59 + bl * 11) // 100
                v = tot // (CW * CH)
                line += " .:-=+*#%@"[min(9, v // 26)]
            print("%4d|%s" % (round(-44.9 + (cy + 0.5) * CH / 2.875), line))
        vals = []
        for y in range(0, h, 4):
            for x in range(0, w, 4):
                r, g, bl = rows[y][x]
                vals.append((r * 30 + g * 59 + bl * 11) // 100)
        vals.sort()
        n = len(vals)
        print("-- luma: mean %.1f  p10 %d  p50 %d  p90 %d  max %d" % (
            sum(vals) / n, vals[n // 10], vals[n // 2], vals[9 * n // 10], vals[-1]))
        return

    # ASCII map: 4x8 px cells, ink wins over background
    CW, CH = 4, 8
    cols, lines = w // CW, h // CH
    counts = {}
    art = []
    for cy in range(lines):
        line = ""
        for cx in range(cols):
            cnt = {}
            for y in range(cy * CH, cy * CH + CH):
                for x in range(cx * CW, cx * CW + CW):
                    ch = classify(rows[y][x])
                    cnt[ch] = cnt.get(ch, 0) + 1
            # ink classes win when they cover >= 2 cells, else the most common
            ink = {k: v for k, v in cnt.items() if k in INK}
            pick = max(ink, key=ink.get) if ink and max(ink.values()) >= 3 else max(cnt, key=cnt.get)
            for k, v in cnt.items():
                counts[k] = counts.get(k, 0) + v
            line += pick
        art.append(line)

    print("== %s  %dx%d ==" % (name, w, h))
    print("   " + "".join(str((i // 10) % 10) if i % 10 == 0 else " " for i in range(cols)))
    for i, line in enumerate(art):
        # face-unit row for the left gutter: -44.9 at the top, +111 at the bottom
        fu = -44.9 + (i + 0.5) * CH / 2.875
        print("%4d|%s" % (round(fu), line))
    total = float(w * h)
    print("-- ink: " + ", ".join("%s %.1f%%" % (k, 100.0 * v / total) for k, v in sorted(counts.items(), key=lambda kv: -kv[1])[:8]))
    # per-band ink (bands of 16 px = 5.6 FU)
    print("-- bands (FU range: ink%%):")
    for y0 in range(0, h, 16):
        ink = tot = 0
        for y in range(y0, min(y0 + 16, h)):
            for x in range(0, w, 2):
                tot += 1
                if classify(rows[y][x]) in INK:
                    ink += 1
        print("   %6.1f..%6.1f : %4.1f%%" % (-44.9 + y0 / 2.875, -44.9 + min(y0 + 16, h) / 2.875, 100.0 * ink / max(tot, 1)))


main()
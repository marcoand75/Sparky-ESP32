"""API sweep: calls the core read-only endpoints and prints what answers.

    python tools/api_sweep.py [ip]

It is the smoke test of the HTTP surface: every checked route is listed with the HTTP code,
the time it took and a short body, so a regression (a route that 404s, a page that hangs, a
field that disappeared) is visible without a browser. Mutating or destructive endpoints
(reboot, uploads, deletes, reconnects) are intentionally left to targeted tests.
"""
import json
import os
import sys
import time
import urllib.error
import urllib.request

IP = sys.argv[1] if len(sys.argv) > 1 else os.environ.get("SPARKY_IP", "192.168.1.100")
BASE = "http://%s" % IP

# (path, what it must answer) — the expected status is 200 unless the device cannot
# (the SD, the radio, the assistant's API key).
ROUTES = [
    ("/api/info", "device"),
    ("/api/version", "version"),
    ("/api/perf", "perf"),
    ("/api/net", "net"),
    ("/api/news", "news"),
    ("/api/config", "config"),
    ("/api/levels", "levels"),
    ("/api/app", "apps"),
    ("/api/apps", "apps"),
    ("/api/screen", "screen"),
    ("/api/audio/status", "audio"),
    ("/api/music/status", "music"),
    ("/api/music/list", "music list"),
    ("/api/audio/list", "audio list"),
    ("/api/photos", "photos"),
    ("/api/photos/list", "photo list"),
    ("/api/assistant", "assistant"),
    ("/api/assistant/models", "models"),
    ("/api/assistant/voicebox", "voicebox"),
    ("/api/chat/status", "chat"),
    ("/api/voice/status", "voice"),
    ("/api/stream", "stream"),
    ("/api/ble", "ble"),
    ("/api/wifi/saved", "saved"),
    ("/api/wifi/scan", "scan"),
    ("/api/stats", "stats"),
    ("/api/diag", "diag"),
    ("/api/fs/list?path=/", "sd root"),
    ("/api/radar/state", "radar state"),
    ("/api/radar/config", "radar config"),
]
APPS = [
    "launcher", "music", "gallery", "gbc", "news", "stream", "info",
    "settings", "assistant", "diag", "bruce", "ble", "radar", "wifi",
]
# These are POST-only (the write side of the same resource): a GET falls through to the
# page, which is the correct answer but not the one to assert on.
POSTS = [
    ("/api/assistant/models", "{}"),
    ("/api/assistant/voicebox", "{}"),
    ("/api/levels", "{}"),
    ("/api/screen", "{}"),
]


def post(path, body="{}"):
    t0 = time.time()
    req = urllib.request.Request(BASE + path, data=body.encode(), method="POST",
                                 headers={"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=25) as r:
            return r.status, time.time() - t0, r.read()
    except urllib.error.HTTPError as e:
        return e.code, time.time() - t0, b""
    except Exception as e:
        return 0, time.time() - t0, str(e).encode()


def get(path, timeout=25):
    t0 = time.time()
    try:
        with urllib.request.urlopen(BASE + path, timeout=timeout) as r:
            body = r.read()
            code = r.status
    except urllib.error.HTTPError as e:
        return e.code, time.time() - t0, b""
    except Exception as e:  # a timeout is a result too
        return 0, time.time() - t0, str(e).encode()
    return code, time.time() - t0, body


def short(body):
    if not body:
        return ""
    try:
        d = json.loads(body)
        if isinstance(d, dict):
            return ",".join(list(d.keys())[:7])
        if isinstance(d, list):
            return "list[%d]" % len(d)
    except Exception:
        pass
    return body[:60].decode("utf-8", "replace").replace("\n", " ")


ok = bad = 0
print("== %s ==" % BASE)
for path, what in ROUTES:
    code, dt, body = get(path)
    flag = "OK " if code == 200 else ("--" if code == 0 else "ERR")
    if code == 200:
        ok += 1
    else:
        bad += 1
    print(" %s %-4s %-26s %6.0f ms  %s" % (flag, code, path, dt * 1000, short(body)))

print("-- POST-only routes --")
for path, body in POSTS:
    code, dt, resp = post(path, body)
    # Without the parameters the answer is 400, and it is the correct answer: what must not
    # happen is a 404 (route gone) or a hang.
    good = code in (200, 400)
    flag = "OK " if good else ("--" if code == 0 else "ERR")
    if good:
        ok += 1
    else:
        bad += 1
    note = " (needs params)" if code == 400 else ""
    print(" %s %-4s %-26s %6.0f ms  %s%s" % (flag, code, path, dt * 1000, short(resp), note))

print("-- one app at a time --")
for app in APPS:
    code, dt, body = get("/api/app/" + app)
    print(" %s %-4s %-26s %6.0f ms  %s" % ("OK " if code == 200 else "ERR", code, "/api/app/" + app, dt * 1000, short(body)))
    if code == 200:
        ok += 1
    else:
        bad += 1

print("== %d ok, %d not ok ==" % (ok, bad))
sys.exit(0 if bad == 0 else 1)
# Demo data taken from the real device

Everything in this folder is a real snapshot of the robot, pulled over its own HTTP API
(`http://192.168.100.79`) on 2026-11-27. It exists so the demos (host emulator, site
mock-ups, tests) work with real content instead of placeholders.

| File | What it is | How it was obtained |
| --- | --- | --- |
| `photos/IMG-20261010-WA0005.jpeg` | a real photo of the robot's camera | `GET /api/fs/download?path=/photos/IMG-20261010-WA0005.jpeg` |
| `photos/IMG-20261012-WA0013.jpeg` | a second real photo | `GET /api/fs/download?path=/photos/IMG-20261012-WA0013.jpeg` |
| `streams.json` | the six cameras (CANCELLO, GARAGE, GIARDINO, PORTICO, GOLF, INCROCIO) | `GET /api/streams` |
| `gbc/roms.json` | the inventory of the 15 Game Boy ROMs on the SD card | `GET /api/fs/list?path=/sparky/gbc` |
| `news.json` | the current headlines (Hacker News + BBC World) | `GET /api/news`, then the same feed URLs (see below) |

## What is deliberately not here

- **The ROM images.** `Tetris.DX.World.gbc` and `Aliens.Thanatos.Encounter.gbc` are
  commercial titles: they are staged locally in the emulator SD card
  (`emulator/sdcard/sparky/gbc/`, a folder ignored by git) and never committed.
- **The camera password.** The four local cameras carry it in the query string; in
  `streams.json` it is replaced by `REDACTED`. The GOLF and INCROCIO URLs are public and
  are kept verbatim.

## Refreshing the news

`fetch_news.py` asks the device first (`GET /api/news`) and falls back to the same feed
URLs, parsed exactly like the firmware does (`src/ui/NewsScreen.cpp`, `parseFeed`):

```sh
py testdata/fetch_news.py --out testdata/device/news.json
```

The fallback is not a preference: on the board the internal heap is tight
(`heap 49264, largest 31732` bytes) and the TLS handshake of the fetch wants 36 KB of
contiguous DRAM (`TLS_MIN_LARGEST`), so the device answers `{"error":"memoria bassa"}`
and keeps its list empty. The snapshot is therefore read from the very same feeds the
device is configured with (`GET /api/news/sources`), and the JSON records where it came
from in `_provenance`.

## Using it in the emulator

The emulator mounts the host folder `emulator/sdcard/` as the device's SD card:

```
emulator/sdcard/sparky/gbc/Tetris.DX.World.gbc
emulator/sdcard/sparky/gbc/Aliens.Thanatos.Encounter.gbc
emulator/sdcard/photos/IMG-20261010-WA0005.jpeg
emulator/sdcard/photos/IMG-20261012-WA0013.jpeg
```

The Game Boy page lists them like on the glass, and the gallery shows the two photos.

## Loading it on a device

`stage_testdata.py` has two sets: `smoke` (the generated test media) and `device` (this
folder). The `device` set loads the two photos and `streams.json`:

```sh
py testdata/stage_testdata.py --set device --base-url http://192.168.100.79
```

The photos go to `/sparky/photos` (the first folder the gallery looks at) and
`streams.json` to the root of the card, where the firmware reads it (`streamPath()` in
`src/app/Config.cpp`). Every file is read back and checked against the checksum in
`testdata/manifest.json`; the folder listing is not enough, because it hides the images
(`.jpg`/`.png` are filtered out as if they were cover art).

Two warnings:

- `streams.json` here has the camera password **redacted**: loading it on the robot that
  owns those cameras replaces the working file with one that cannot authenticate. Use it
  on a demo device, or put the password back before loading.
- `news.json` and `gbc/roms.json` are **not** loaded: the device reads the news from the
  feeds (there is no route to inject them) and the ROMs from the card, not from a JSON.
  They are snapshots for the mock-ups and the tests.

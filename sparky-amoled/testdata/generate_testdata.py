#!/usr/bin/env python3
"""Generate Sparky's small, self-authored test media.

The generated Game Boy cartridge is a homebrew smoke-test ROM: it clears VRAM,
draws a solid tile, enables the LCD and changes the Game Boy palette when an
action button is pressed.  It contains no third-party game code or artwork.

Run from this directory with Python 3:

    python generate_testdata.py

FFmpeg is optional.  When available it is used to create a small mono MP3 that
can be copied directly to /sparky/music on the SD card.
"""

from __future__ import annotations

import hashlib
import json
import math
import shutil
import struct
import subprocess
import wave
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent

# The 48-byte Nintendo logo is part of the public Game Boy cartridge header
# format.  It is required by the boot ROM; it is not third-party game artwork.
NINTENDO_LOGO = bytes(
    (
        0xCE, 0xED, 0x66, 0x66, 0xCC, 0x0D, 0x00, 0x0B,
        0x03, 0x73, 0x00, 0x83, 0x00, 0x0C, 0x00, 0x0D,
        0x00, 0x08, 0x11, 0x1F, 0x88, 0x89, 0x00, 0x0E,
        0xDC, 0xCC, 0x6E, 0xE6, 0xDD, 0xDD, 0xD9, 0x99,
        0xBB, 0xBB, 0x67, 0x63, 0x6E, 0x0E, 0xEC, 0xCC,
        0xDD, 0xDC, 0x99, 0x9F, 0xBB, 0xB9, 0x33, 0x3E,
    )
)


class Rom:
    """Tiny label-aware assembler for the handful of DMG opcodes we need."""

    def __init__(self, origin: int) -> None:
        self.origin = origin
        self.data = bytearray()
        self.labels: dict[str, int] = {}
        self.fixups: list[tuple[int, str]] = []

    @property
    def pc(self) -> int:
        return self.origin + len(self.data)

    def label(self, name: str) -> None:
        if name in self.labels:
            raise ValueError(f"duplicate label: {name}")
        self.labels[name] = self.pc

    def emit(self, *values: int) -> None:
        self.data.extend(values)

    def jr(self, label: str, condition: int | None = None) -> None:
        opcode = 0x18 if condition is None else (0x20 if condition == "NZ" else 0x30)
        self.emit(opcode, 0x00)
        self.fixups.append((len(self.data) - 1, label))

    def resolve(self) -> bytes:
        raw = bytearray(self.data)
        for offset, label in self.fixups:
            target = self.labels[label]
            # The displacement is relative to the instruction after JR. The operand
            # is at `offset`, so that instruction starts at offset + 1.
            delta = target - (self.origin + offset + 1)
            if not -128 <= delta <= 127:
                raise ValueError(f"relative jump to {label} is out of range")
            raw[offset] = delta & 0xFF
        return bytes(raw)


def build_gameboy_rom() -> bytes:
    """Build a 32 KiB, original, bootable DMG smoke-test cartridge."""
    rom = bytearray(32 * 1024)

    # Entry point and cartridge header.
    rom[0x100:0x104] = bytes((0x00, 0xC3, 0x50, 0x01))  # NOP; JP $0150
    rom[0x104:0x134] = NINTENDO_LOGO
    title = b"SPARKY TEST"
    rom[0x134:0x134 + len(title)] = title
    rom[0x143] = 0x00  # Not a CGB cart: the classic palette (BGP) is used.
    rom[0x144] = 0x33  # New licensee code (used with the classic logo).
    rom[0x145] = 0x00  # Not an SGB-aware build.
    rom[0x146] = 0x00  # ROM only.
    rom[0x147] = 0x03  # MBC1 + RAM + battery: the cart RAM is the save file.
    rom[0x148] = 0x00  # 32 KiB of ROM.
    rom[0x149] = 0x02  # 8 KiB of cart RAM (1 bank).
    rom[0x14A] = 0x01  # Non-Japanese destination.
    rom[0x14B] = 0x00  # Mask ROM version.
    # $014E and $014F hold the global checksum: it is computed at the end.

    code = Rom(0x0150)
    code.emit(0x31, 0xFE, 0xFF)       # LD SP,$FFFE
    code.emit(0x3E, 0x00)             # LD A,$00
    code.emit(0xE0, 0x40)             # LDH ($40),A  (LCD off)

    # The cart RAM: switched on and marked with two bytes. The emulator writes
    # them to the .sav file and reads them back at the next boot: the round trip
    # of the save is part of the smoke test.
    code.emit(0x3E, 0x0A)             # LD A,$0A
    code.emit(0xEA, 0x00, 0x00)       # LD ($0000),A  (cart RAM on)
    code.emit(0x3E, 0x42)             # LD A,$42
    code.emit(0xEA, 0x00, 0xA0)       # LD ($A000),A
    code.emit(0x3E, 0x24)             # LD A,$24
    code.emit(0xEA, 0x01, 0xA0)       # LD ($A001),A

    code.emit(0x21, 0xFF, 0x9F)       # LD HL,$9FFF
    code.emit(0x3E, 0x00)             # LD A,$00
    code.label("clear_vram")
    code.emit(0x32)                   # LD [HL-],A
    code.emit(0xCB, 0x7C)             # BIT 7,H
    code.jr("clear_vram", "NZ")

    code.emit(0x21, 0x10, 0x80)       # LD HL,$8010
    code.emit(0x06, 0x10)             # LD B,$10
    code.label("write_tile")
    code.emit(0x3E, 0xFF)             # LD A,$FF
    code.emit(0x32)                   # LD [HL-],A
    code.emit(0x05)                   # DEC B
    code.jr("write_tile", "NZ")

    code.emit(0x3E, 0xE4)             # LD A,$E4
    code.emit(0xE0, 0x47)             # LDH ($47),A  (BGP: grey field)
    code.emit(0x3E, 0x93)             # LD A,$93
    code.emit(0xE0, 0x40)             # LDH ($40),A  (LCD on)

    code.label("poll")
    code.emit(0x3E, 0x10)             # Select direction keys
    code.emit(0xE0, 0x00)
    code.emit(0xF0, 0x00)
    code.emit(0xE6, 0x0F)
    code.jr("direction_pressed", "NZ")
    code.emit(0x3E, 0x20)             # Select action keys
    code.emit(0xE0, 0x00)
    code.emit(0xF0, 0x00)
    code.emit(0xE6, 0x0F)
    code.jr("action_pressed", "NZ")
    code.jr("poll")

    code.label("direction_pressed")
    code.emit(0x3E, 0xD2)             # Alternate palette
    code.emit(0xE0, 0x47)
    code.jr("poll")

    code.label("action_pressed")
    code.emit(0x3E, 0x1B)             # Action button -> black field
    code.emit(0xE0, 0x47)
    code.jr("poll")

    rom[code.origin:code.origin + len(code.data)] = code.resolve()

    # Header checksum: x = 0; x = x - byte - 1 for $0134..$014C. The core
    # refuses a cartridge whose $014D does not match, so it has to be the last
    # thing written in the header.
    checksum = 0
    for value in rom[0x134:0x14D]:
        checksum = (checksum - value - 1) & 0xFF
    rom[0x14D] = checksum

    # Global checksum: the sum of the whole image without the two bytes that
    # hold it ($014E and $014F), big endian.
    global_checksum = (sum(rom) - rom[0x14E] - rom[0x14F]) & 0xFFFF
    rom[0x14E] = (global_checksum >> 8) & 0xFF
    rom[0x14F] = global_checksum & 0xFF
    return bytes(rom)


def png_chunk(kind: bytes, payload: bytes) -> bytes:
    return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", zlib.crc32(kind + payload) & 0xFFFFFFFF)


def write_png(path: Path, width: int, height: int, pixel) -> None:
    raw = bytearray()
    for y in range(height):
        raw.append(0)  # PNG filter: none
        for x in range(width):
            r, g, b = pixel(x, y)
            raw.extend((r, g, b))

    data = (
        b"\x89PNG\r\n\x1a\n"
        + png_chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
        + png_chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + png_chunk(b"IEND", b"")
    )
    path.write_bytes(data)


def build_photos() -> None:
    photos = ROOT / "photos"

    def logo_pixel(x: int, y: int) -> tuple[int, int, int]:
        border = 8
        if x < border or x >= 160 - border or y < border or y >= 144 - border:
            return (14, 23, 41)
        wave = (x * 7 + y * 11) % 48
        if wave < 12:
            return (76, 141, 255)
        if wave < 24:
            return (55, 212, 160)
        if wave < 36:
            return (255, 182, 72)
        return (20, 28, 43)

    write_png(photos / "sparky-test.png", 160, 144, logo_pixel)

    def checker_pixel(x: int, y: int) -> tuple[int, int, int]:
        if ((x // 8) + (y // 8)) % 2 == 0:
            return (233, 238, 248)
        return (35, 44, 60)

    write_png(photos / "sparky-test-pattern.png", 128, 96, checker_pixel)


def build_music() -> None:
    music = ROOT / "music"
    wav_path = music / "sparky-test-tone.wav"
    mp3_path = music / "sparky-test-tone.mp3"
    sample_rate = 16000
    duration = 2
    frames = bytearray()
    for n in range(sample_rate * duration):
        # A short two-tone tune followed by silence makes playback easy to hear.
        if n < sample_rate // 2:
            value = int(12000 * math.sin(2 * math.pi * 440 * n / sample_rate))
        elif n < sample_rate:
            value = int(12000 * math.sin(2 * math.pi * 660 * n / sample_rate))
        else:
            value = 0
        frames.extend(struct.pack("<h", value))

    with wave.open(str(wav_path), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(sample_rate)
        wav.writeframes(frames)

    ffmpeg = shutil.which("ffmpeg")
    if ffmpeg:
        subprocess.run(
            [
                ffmpeg, "-hide_banner", "-loglevel", "error", "-y",
                "-i", str(wav_path),
                "-ac", "1", "-ar", "16000", "-b:a", "64k",
                "-write_xing", "0", str(mp3_path),
            ],
            check=True,
        )
    elif mp3_path.exists():
        mp3_path.unlink()


def write_manifest() -> None:
    entries = []
    for path in sorted((ROOT / "gbc").glob("*")) + sorted((ROOT / "music").glob("*")) + sorted((ROOT / "photos").glob("*")):
        if not path.is_file() or path.name == "manifest.json":
            continue
        relative = path.relative_to(ROOT).as_posix()
        if relative.startswith("gbc/"):
            target = "/sparky/gbc/" + path.name
        elif relative.startswith("music/"):
            target = "/sparky/music/" + path.name
        else:
            target = "/sparky/photos/" + path.name
        entries.append(
            {
                "source": relative,
                "target": target,
                "size": path.stat().st_size,
                "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
            }
        )
    (ROOT / "manifest.json").write_text(json.dumps({"files": entries}, indent=2) + "\n", encoding="utf-8")


def main() -> None:
    (ROOT / "gbc").mkdir(exist_ok=True)
    (ROOT / "music").mkdir(exist_ok=True)
    (ROOT / "photos").mkdir(exist_ok=True)
    (ROOT / "gbc" / "sparky-test.gb").write_bytes(build_gameboy_rom())
    build_photos()
    build_music()
    write_manifest()
    print("Generated Sparky test media in", ROOT)


if __name__ == "__main__":
    main()

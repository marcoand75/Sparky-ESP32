#!/usr/bin/env python3
"""Offline repository consistency, versioning, i18n, and hygiene checks."""
from __future__ import annotations

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

REQUIRED_FILES = [
    "VERSION",
    "LICENSE",
    "THIRD-PARTY-NOTICES.txt",
    "CHANGELOG.md",
    "CONTRIBUTING.md",
    "CODE_OF_CONDUCT.md",
    "SECURITY.md",
    "README.md",
    "README.en.md",
    "docs/RELEASE.md",
    "tools/flash/flash.ps1",
    "tools/flash/flash.bat",
    "tools/flash/flash.sh",
    "tools/build_release.ps1",
]


def main() -> int:
    errors: list[str] = []

    for rel in REQUIRED_FILES:
        if not (ROOT / rel).is_file():
            errors.append(f"Missing required file: {rel}")

    version_txt = (ROOT / "VERSION").read_text(encoding="utf-8").strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+", version_txt):
        errors.append(f"VERSION is not valid SemVer: {version_txt!r}")

    changelog = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8")
    if f"[{version_txt}]" not in changelog:
        errors.append(f"CHANGELOG.md missing section for [{version_txt}]")

    notes = ROOT / "docs" / "RELEASE_NOTES" / f"{version_txt}.md"
    if not notes.is_file():
        errors.append(f"Missing release notes file: docs/RELEASE_NOTES/{version_txt}.md")

    # Verify I18n C++ string table parity (I18n.h vs it.cpp vs en.cpp)
    i18n_h = (ROOT / "sparky-amoled" / "src" / "core" / "I18n.h").read_text(encoding="utf-8")
    m_enum = re.search(r"enum\s+class\s+Str\s*:\s*uint16_t\s*\{([^}]+)\}", i18n_h)
    if not m_enum:
        errors.append("Could not parse enum class Str in I18n.h")
    else:
        entries = [
            re.sub(r"//.*", "", line).strip().rstrip(",")
            for line in m_enum.group(1).splitlines()
        ]
        entries = [e for e in entries if e and e != "COUNT"]
        for lang_file in ("it.cpp", "en.cpp"):
            src = (ROOT / "sparky-amoled" / "src" / "core" / "lang" / lang_file).read_text(encoding="utf-8")
            m_arr = re.search(r"=\s*\{(.*?)\};", src, re.S)
            if not m_arr:
                errors.append(f"Could not parse array in {lang_file}")
                continue
            strings = re.findall(r'"((?:[^"\\]|\\.)*)"', re.sub(r"//.*", "", m_arr.group(1)))
            if len(strings) != len(entries):
                errors.append(f"{lang_file}: {len(strings)} strings != {len(entries)} Str entries")
            for s in strings:
                if any(ord(ch) > 127 for ch in s):
                    errors.append(f"{lang_file}: non-ASCII character in bitmap font string {s!r}")

    # Check tracked code/tools/site files for leaked internal IPs or personal temp paths
    scan_dirs = [
        ROOT / "sparky-amoled" / "src",
        ROOT / "tools",
        ROOT / "site",
    ]
    for d in scan_dirs:
        if not d.exists():
            continue
        for p in d.rglob("*"):
            if not p.is_file() or p.suffix.lower() not in {".cpp", ".h", ".js", ".py", ".ps1", ".html", ".md", ".css"}:
                continue
            rel = p.relative_to(ROOT).as_posix()
            if rel in {"sparky-amoled/src/BuildVersion.h", "sparky-amoled/src/secrets.h", "sparky-amoled/src/web/WebAssets.h"}:
                continue
            txt = p.read_text(encoding="utf-8", errors="ignore")
            for bad in ("192.168.100.", "Temp\\kilo", "Temp/kilo", "AIzaSy"):
                if bad in txt:
                    errors.append(f"Sanitization issue ({bad!r}) in {rel}")

    if errors:
        for e in errors:
            print("ERROR:", e)
        return 1

    print(f"OK repo consistency (version={version_txt}, I18n IT/EN tables aligned)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

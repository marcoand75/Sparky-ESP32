# PlatformIO extra script for vocat-eyes-amoled
# Generates version info WITHOUT volatile build flags.
#
# IMPORTANT: do not append date/time (or any per-build value) to BUILD_FLAGS.
# A changing -D flag alters the compile command line of every translation unit,
# so SCons rebuilds the whole project (including the Arduino framework) every
# time. Only the git commit hash is stable between edits, so only that is used.

Import("env")
import os
import subprocess

def get_git_version():
    """Short commit hash (stable while you edit; no -dirty marker)."""
    try:
        return subprocess.check_output(
            ["git", "rev-parse", "--short", "HEAD"],
            cwd=env.subst("$PROJECT_DIR"), stderr=subprocess.DEVNULL
        ).decode().strip()
    except Exception:
        return "unknown"

version = get_git_version()
version_path = os.path.join(env.subst("$PROJECT_DIR"), "src", "BuildVersion.h")
version_h = f"""#ifndef BUILD_VERSION_H
#define BUILD_VERSION_H

#define BUILD_VERSION "{version}"

#endif
"""

# Write only when the content actually changes (avoids mtime churn / needless
# recompiles of anything that includes this header).
old = None
if os.path.isfile(version_path):
    try:
        with open(version_path, "r", encoding="utf-8") as f:
            old = f.read()
    except Exception:
        old = None
if old != version_h:
    with open(version_path, "w", encoding="utf-8") as f:
        f.write(version_h)
    print(f"Generated {version_path} (BUILD_VERSION={version})")

# NOTE: do NOT append -DBUILD_VERSION (or any per-commit value) to BUILD_FLAGS.
# A changing flag alters the compile command of every translation unit, so SCons
# rebuilds the whole project (framework included) after each commit. The version
# stays available in BuildVersion.h for anything that includes it.
print(f"BuildVersion.h: {version} (not injected as a build flag, to keep incremental builds)")
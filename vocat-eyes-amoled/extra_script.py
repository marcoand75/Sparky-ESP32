# PlatformIO extra script for vocat-eyes-amoled
# Generates version info and handles pre-build tasks

Import("env")
import os
import subprocess
import datetime

def get_git_version():
    """Get git version string"""
    try:
        # Get short commit hash
        hash = subprocess.check_output(
            ["git", "rev-parse", "--short", "HEAD"],
            cwd=env.subst("$PROJECT_DIR"), stderr=subprocess.DEVNULL
        ).decode().strip()
        # Check if dirty
        status = subprocess.check_output(
            ["git", "status", "--porcelain"],
            cwd=env.subst("$PROJECT_DIR"), stderr=subprocess.DEVNULL
        ).decode().strip()
        dirty = "-dirty" if status else ""
        return f"{hash}{dirty}"
    except:
        return "unknown"

def get_build_info():
    """Generate build info"""
    now = datetime.datetime.utcnow()
    return {
        "version": get_git_version(),
        "date": now.strftime("%Y-%m-%d"),
        "time": now.strftime("%H:%M:%S"),
        "timestamp": now.strftime("%Y%m%d_%H%M%S"),
    }

# Generate version.h
build_info = get_build_info()
version_h = f"""
#ifndef BUILD_VERSION_H
#define BUILD_VERSION_H

#define BUILD_VERSION "{build_info['version']}"
#define BUILD_DATE "{build_info['date']}"
#define BUILD_TIME "{build_info['time']}"
#define BUILD_TIMESTAMP "{build_info['timestamp']}"

#endif
"""

version_path = os.path.join(env.subst("$PROJECT_DIR"), "src", "BuildVersion.h")
with open(version_path, "w") as f:
    f.write(version_h)

print(f"Generated {version_path}")
print(f"Version: {build_info['version']}")

# Add build flags with version info
env.Append(BUILD_FLAGS=[
    f'-DBUILD_VERSION="{build_info["version"]}"',
    f'-DBUILD_DATE="{build_info["date"]}"',
    f'-DBUILD_TIME="{build_info["time"]}"',
])
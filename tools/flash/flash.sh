#!/usr/bin/env bash
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
PORT="${1:-${SPARKY_PORT:-/dev/ttyACM0}}"
BAUD="${BAUD:-460800}"

MERGED="$(find "$HERE" -maxdepth 1 -name '*-merged.bin' | head -n 1 || true)"
FW="$HERE/firmware.bin"
BOOT="$HERE/bootloader.bin"
PART="$HERE/partitions.bin"
BOOT_APP="$HERE/boot_app0.bin"

if [[ ! -f "$FW" ]] && [[ -f "$HERE/../../sparky-amoled/.pio/build/sparky_amoled/firmware.bin" ]]; then
  PIO_DIR="$HERE/../../sparky-amoled/.pio/build/sparky_amoled"
  FW="$PIO_DIR/firmware.bin"
  BOOT="$PIO_DIR/bootloader.bin"
  PART="$PIO_DIR/partitions.bin"
fi

if [[ ! -f "$FW" ]]; then
  echo "ERROR: firmware.bin not found." >&2
  exit 1
fi

if command -v esptool.py >/dev/null 2>&1; then
  ESPTOOL=(esptool.py)
elif command -v esptool >/dev/null 2>&1; then
  ESPTOOL=(esptool)
elif command -v python3 >/dev/null 2>&1; then
  ESPTOOL=(python3 -m esptool)
else
  echo "ERROR: esptool / python3 -m esptool not found. Install: pip install esptool" >&2
  exit 1
fi

ARGS=(--chip esp32s3 --port "$PORT" --baud "$BAUD" --before default-reset --after hard-reset write-flash -z)
if [[ -n "$MERGED" ]]; then
  echo "Flashing $MERGED @ 0x0 on $PORT..."
  ARGS+=(0x0 "$MERGED")
elif [[ -f "$BOOT" && -f "$PART" ]]; then
  echo "Flashing bootloader + partitions + firmware on $PORT..."
  ARGS+=(0x0 "$BOOT" 0x8000 "$PART")
  [[ -f "$BOOT_APP" ]] && ARGS+=(0xe000 "$BOOT_APP")
  ARGS+=(0x10000 "$FW")
else
  echo "Flashing $FW @ 0x10000 on $PORT..."
  ARGS+=(0x10000 "$FW")
fi

"${ESPTOOL[@]}" "${ARGS[@]}"
echo "Flash completed successfully!"

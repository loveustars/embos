#!/usr/bin/env bash
# flash_safe.sh - Safe wrapper around bk_loader for BK7258 CP partition (0x00011000).
# AI-assisted: Auto-detects /dev/ttyUSB*, enforces -b 460800 -s 0x11000, forbids -c/--chip-erase,
# runs verify_firmware_image.py first, and archives a timestamped log.

set -euo pipefail

if [[ $# -lt 1 ]]; then
  echo "Usage: $0 <firmware_crc.bin> [baudrate=460800]" >&2
  exit 1
fi

FW="$1"
BAUD="${2:-460800}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BK_LOADER="${BK_LOADER:-$HOME/.local/opt/bkfil/BEKEN_BKFIL_V2.1.11.8_20240509/bk_loader}"

if [[ ! -x "$BK_LOADER" ]]; then
  echo "FAIL: bk_loader not found or not executable: $BK_LOADER" >&2
  exit 1
fi

python3 "$SCRIPT_DIR/verify_firmware_image.py" "$FW" --baud "$BAUD"

PORT=$(ls /dev/ttyUSB* 2>/dev/null | head -n 1 || true)
if [[ -z "$PORT" ]]; then
  echo "FAIL: no /dev/ttyUSB* device found. Check USB cable / brltty." >&2
  exit 1
fi
IDX="${PORT#/dev/ttyUSB}"

LOG_DIR="${LOG_DIR:-/tmp/bk7258_flash_logs}"
mkdir -p "$LOG_DIR"
STAMP=$(date +%Y%m%d_%H%M%S)
LOG_FILE="$LOG_DIR/flash_${STAMP}.log"

echo "PORT: $PORT (-p $IDX)  BAUD: $BAUD  OFFSET: 0x11000 (NO chip-erase)"
echo "LOG:  $LOG_FILE"
echo ">>> Tap RST on the board once after 'Getting Bus...' appears <<<"

# Hard-coded safe flags: never pass -c / --chip-erase.
"$BK_LOADER" download -p "$IDX" -b "$BAUD" -s 0x11000 -i "$FW" | tee "$LOG_FILE"

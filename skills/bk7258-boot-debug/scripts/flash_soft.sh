#!/usr/bin/env bash
# flash_soft.sh - Hands-free software flashing via NSH `reboot_dl` + bk_loader.
# AI-assisted: Sends `reboot_dl` over /dev/ttyUSB*, closes port immediately on
# REBOOT_DL_ARMED, and invokes bk_loader (NO --chip-erase, -s 0x11000).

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
  echo "FAIL: bk_loader not found: $BK_LOADER" >&2
  exit 1
fi

python3 "$SCRIPT_DIR/verify_firmware_image.py" "$FW" --baud "$BAUD"

PORT=$(ls /dev/ttyUSB* 2>/dev/null | head -n 1 || true)
if [[ -z "$PORT" ]]; then
  echo "FAIL: no /dev/ttyUSB* device found" >&2
  exit 1
fi
IDX="${PORT#/dev/ttyUSB}"

LOG_DIR="${LOG_DIR:-/tmp/bk7258_flash_logs}"
mkdir -p "$LOG_DIR"
STAMP=$(date +%Y%m%d_%H%M%S)
LOG_FILE="$LOG_DIR/flash_soft_${STAMP}.log"

echo "Triggering reboot_dl on $PORT ..."
python3 - "$PORT" <<'PY'
import os, select, sys, time
port = sys.argv[1]
os.system(f"stty -F {port} 115200 cs8 -cstopb -parenb raw -echo")
fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
try:
    os.write(fd, b"\r\n")
    time.sleep(0.15)
    while select.select([fd], [], [], 0.05)[0]:
        os.read(fd, 4096)
    for ch in b"reboot_dl\r\n":
        os.write(fd, bytes([ch]))
        time.sleep(0.005)
    buf = b""
    t0 = time.time()
    while time.time() - t0 < 2.0:
        if select.select([fd], [], [], 0.02)[0]:
            d = os.read(fd, 4096)
            if d:
                buf += d
                if b"REBOOT_DL_ARMED" in buf:
                    print("ARMED: AON WDT reboot in ~200 ms")
                    break
    if b"REBOOT_DL_ARMED" not in buf:
        print("WARN: REBOOT_DL_ARMED not seen; proceeding to bk_loader anyway")
finally:
    os.close(fd)
PY

echo "Launching bk_loader on -p $IDX @ $BAUD (NO chip-erase) -> $LOG_FILE"
"$BK_LOADER" download -p "$IDX" -b "$BAUD" -s 0x11000 -i "$FW" | tee "$LOG_FILE"

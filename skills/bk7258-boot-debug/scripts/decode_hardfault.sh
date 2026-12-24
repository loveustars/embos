#!/usr/bin/env bash
# decode_hardfault.sh - Batch-translate HardFault/Assert hex addresses to source lines.
# AI-assisted: Uses arm-none-eabi-addr2line against a BK7258 nuttx ELF.

set -euo pipefail

if [[ $# -lt 2 ]]; then
  echo "Usage: $0 <nuttx_elf> <hex_addr> [hex_addr...]" >&2
  exit 1
fi

ELF="$1"
shift

ADDR2LINE="${ADDR2LINE:-/opt/gcc-arm-none-eabi-10.3-2021.10/bin/arm-none-eabi-addr2line}"
if ! command -v "$ADDR2LINE" >/dev/null 2>&1; then
  ADDR2LINE="$(command -v arm-none-eabi-addr2line || true)"
fi

if [[ -z "$ADDR2LINE" || ! -x "$ADDR2LINE" ]]; then
  echo "FAIL: arm-none-eabi-addr2line not found" >&2
  exit 1
fi

if [[ ! -f "$ELF" ]]; then
  echo "FAIL: ELF not found: $ELF" >&2
  exit 1
fi

echo "ELF: $ELF"
"$ADDR2LINE" -f -i -p -e "$ELF" "$@"

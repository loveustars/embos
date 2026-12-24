#!/usr/bin/env bash
# // AI-assisted: 主机侧模拟寄存器回归入口，待人工校验
set -eu
cd "$(dirname "$0")/.."
: "${SIM_NUTTX:?Set SIM_NUTTX to the configured offline sim:nsh nuttx directory}"
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test"; rmdir "$tmp"' EXIT
gcc -std=gnu11 -fno-pie -no-pie -Wall -Wextra -Werror -nostdinc \
  -Ichecks/mmio -I../src/nuttx/include -I../src/vendor/beken/chips/bk7258 -I"$SIM_NUTTX/include" \
  -isystem "$(gcc -print-file-name=include)" -DCONFIG_BK7258_CAMERA_MMAP \
  checks/test.c ../src/nuttx/drivers/video/gc2145.c -Wl,--section-start=.mockregs=0x48020000 \
  -o "$tmp/test"
"$tmp/test"

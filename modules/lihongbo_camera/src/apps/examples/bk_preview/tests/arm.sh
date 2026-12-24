#!/usr/bin/env bash
# AI-assisted: compile objects with openVela headers and P2's test config.
set -euo pipefail
n=$(cd "${NUTTX:?Set NUTTX to the openVela nuttx checkout}" && pwd)
cd "$(dirname "$0")/.."
tmp=$(mktemp -d "${TMPDIR:-/tmp}/bk-preview-arm.XXXXXXXX")
ln -s "$n/arch/arm/include" "$tmp/arch"
flags=(--target=arm-none-eabi -mcpu=cortex-m33 -mthumb -ffreestanding
       -nostdinc -std=gnu11 -O2 -Wall -Wextra -Werror -D__NuttX__
       -DCONFIG_LCD=1 -DCONFIG_LCD_DEV=1 -DCONFIG_LCD_MAXPOWER=1
       -DCONFIG_STREAM_OUT_BUFFER_SIZE=64 -DCONFIG_STREAM_HEXDUMP_BUFFER_SIZE=128
       -DCONFIG_STREAM_BASE64_BUFFER_SIZE=128
       -I../../../../tests/checks/mock -I../../../vendor/beken/chips/bk7258
       -I"$tmp" -I"$n/include" -I"$n/arch/arm/src/common"
       -I"$n/arch/arm/src/arm_m" -isystem "$(clang -print-resource-dir)/include")
for mode in default custom; do
  if [[ $mode == custom ]]; then
    flags+=(-DCONFIG_BK7258_CAMERA_CUSTOM_TIME=1 -DCONFIG_EXAMPLES_BK_PREVIEW_TRACE=1)
  fi
  for src in bk_preview_main.c uyvy_to_rgb565.c; do
    clang "${flags[@]}" -c "$src" -o "$tmp/$mode-$src.o"
  done
done
file "$tmp"/*.o

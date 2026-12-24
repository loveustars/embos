#!/usr/bin/env bash
# // AI-assisted: ARM object check with real openVela headers, test config.
set -euo pipefail
cd "$(dirname "$0")/../../../.."
root=$PWD
camera=$root/modules/lihongbo_camera
n=${NUTTX:?Set NUTTX to the openVela nuttx source directory}
n=$(cd "$n" && pwd)
tmp=$(mktemp -d /tmp/bk7258-arm.XXXXXXXX)
trap 'rm -rf -- "$tmp"' EXIT
clang --version
echo "ARM object check only. Config from tests/checks/mock/nuttx/config.h"
echo "NuttX $(git -C "$n" rev-parse "${NUTTX_REF:-HEAD}")"
git init -q "$tmp"
cd "$tmp"
for patch in "$root"/patches/000[12]-*.patch \
  "$root"/modules/xushihao_kernel_xts/patches/0001-vendor-beken-*.patch \
  "$camera"/patches/0001-bk7258_dvp-P2-YUV_BUF-I2C.patch; do
  git apply --check "$patch"
  git apply "$patch"
done
chip=chips/bk7258
board=boards/bk7258/bk7258-devkit/src
mkdir -p cfg/nuttx cfg/arch/chip
cp "$camera/tests/checks/mock/nuttx/config.h" cfg/nuttx/
cp "$chip"/include/{chip,irq}.h cfg/arch/chip/
mkdir inc
ln -s "$n/arch/arm/include" inc/arch
flags=(--target=arm-none-eabi -mcpu=cortex-m33 -mthumb -ffreestanding
       -nostdinc -std=gnu11 -O2 -Wall -Wextra -Werror
       -Icfg -Iinc -I"$chip" -I"$camera/src/nuttx/include" -I"$n/include"
       -I"$n/arch/arm/src/common" -I"$n/arch/arm/src/arm_m"
       -isystem "$(clang -print-resource-dir)/include")
echo "clang ${flags[*]}"
for mode in default custom; do
  if [[ $mode == custom ]]; then
    flags+=(-DCONFIG_BK7258_CAMERA_CUSTOM_TIME=1)
  fi
  for src in "$camera/src/nuttx/drivers/video/gc2145.c" \
    "$chip"/bk7258_{i2c_bitbang,dvp,camera_plat}.c \
    "$board"/{bk7258_camera,beken_ap}.c \
    "$camera/src/apps/examples/bk_camtest/bk_camtest_main.c"; do
    clang "${flags[@]}" -c "$src" -o "${src##*/}.o"
    echo "PASS $mode ${src##*/}"
  done
done
file *.o

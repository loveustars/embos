#!/usr/bin/env bash
# // AI-assisted: 离线 ARM 类型与警告检查，待人工校验
set -eu
cd "$(dirname "$0")/.."
vela=${VELA:-$HOME/vela-opensource}
cc=${CC:-$vela/prebuilts/gcc/linux-x86_64/arm-none-eabi/bin/arm-none-eabi-gcc}
chip=../src/vendor/beken/chips/bk7258
flags=(-xc -std=gnu11 -mcpu=cortex-m33 -mthumb -ffreestanding -nostdinc
       -fsyntax-only -Wall -Wextra -Werror
       -Ichecks/mock -I../src/nuttx/include -I"$vela/nuttx/arch/arm/src/common" -I"$vela/nuttx/arch/arm/src/arm_m" -I"$chip" -I"$vela/nuttx/include"
       -isystem "$("$cc" -print-file-name=include)")
"$cc" --version | head -1
sources=(../src/nuttx/drivers/video/gc2145.c "$chip"/bk7258_{i2c_bitbang,dvp,camera_plat}.c
         ../src/vendor/beken/boards/bk7258/bk7258-devkit/src/bk7258_camera.c
         "../src/apps/examples/bk_camtest/bk_camtest_main.c")
if [[ ${1:-} == --matrix ]]; then
  for fps in 15 20 25 30; do
    "$cc" "${flags[@]}" -DCONFIG_VIDEO_GC2145_FPS=$fps       "${sources[0]}" "${sources[2]}"
    echo "PASS compiled sensor/data ${fps} fps"
  done
  "$cc" "${flags[@]}" -DCONFIG_VIDEO_GC2145_COLORBAR "${sources[0]}"
  echo 'PASS compiled optional pattern path (no hardware claim)'
  exit 0
fi
if (( $# )); then sources=("$@"); fi
rc=0
for src in "${sources[@]}"; do
  if "$cc" "${flags[@]}" "$src"; then
    echo "PASS ${src##*/}"
  else
    echo "FAIL ${src##*/}"
    rc=1
  fi
done
exit "$rc"

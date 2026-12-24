#!/usr/bin/env bash
# // AI-assisted: Link five real camera drivers against host primitives.
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d "${TMPDIR:-/tmp}/bk7258-host.XXXXXXXX")
trap 'rm -f "$tmp/check"; rmdir "$tmp"' EXIT
cc=${CC:-clang}
chip=src/vendor/beken/chips/bk7258
board=src/vendor/beken/boards/bk7258/bk7258-devkit/src
host=tests/host_portable
python3 "$host/probe.py"
uname -sm
"$cc" --version
for mode in default custom; do
  opt=
  if [[ $mode == custom ]]; then
    opt="-DCONFIG_BK7258_CAMERA_CUSTOM_TIME=1 -Dclock_gettime=host_clock_gettime"
  fi
  set -x
  "$cc" -std=gnu11 -O2 -Wall -Wextra -Werror $opt \
    -I"$host/mock_inc" -Isrc/nuttx/include -I"$chip" \
    "$host/host_verify.c" src/nuttx/drivers/video/gc2145.c \
    "$chip"/bk7258_{i2c_bitbang,dvp,camera_plat}.c \
    "$board/bk7258_camera.c" -o "$tmp/check"
  set +x
  symbols=$(nm -u "$tmp/check")
  if echo "$symbols" | grep -E 'bk7258_|gc2145_|irq_attach|_critical_section|reg32'; then
    echo "Unresolved driver or port symbol" >&2
    exit 1
  fi
  echo "PASS $mode link, no unresolved driver or port symbols"
  "$tmp/check"
  "$tmp/check" fail-stop
done

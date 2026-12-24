#!/bin/sh
set -eu
cd "$(dirname "$0")"
chip=../../src/vendor/beken/chips/bk7258
bin=$(mktemp "${TMPDIR:-/tmp}/bk7258-psram.XXXXXXXX")
trap 'rm -f "$bin"' EXIT
clang -std=gnu11 -O2 -Wall -Wextra -Werror -DBK7258_PSRAM_HOST \
  -I"$chip" -I. "$chip/bk7258_psram.c" replay.c -o "$bin"
"$bin" 64
"$bin" 128
"$bin" retry
"$bin" silent

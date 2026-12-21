#!/usr/bin/env bash
# // AI-assisted: P2 最小 V4L2 采集，待人工校验
# Run from the isolated sim:nsh nuttx directory with the synthetic host source.
set -eu
run_case() {
  printf '%s\n' "$@" poweroff | BK_FAULT="${fault:-}" timeout 60 ./nuttx
}
run_case 'bk_camtest single' \
  'bk_camtest single -d /dev/video0 -m userptr' \
  'bk_camtest single -f rgb565 -w 320 -h 240 -b 1' \
  'bk_camtest single -m userptr -f rgb565 -b 4' \
  'bk_camtest single -d /dev/video0 -w 640 -h 480 -f yuyv -b 2 -m userptr -t 2000' \
  'bk_camtest single -f uyvy' \
  'bk_camtest single -f uyvy -m userptr -r 20' \
  'bk_camtest stream -q -f uyvy' \
  'bk_camtest stream' \
  'bk_camtest stream -q -c 60' \
  'bk_camtest stream -c 3 -q -r 20 -m userptr -b 2 -t 2000' \
  'bk_camtest stream -r 30 -c 3' \
  'bk_camtest stream -r 1 -c 1 -q' \
  'bk_camtest stream -r 120 -c 1' \
  'bk_camtest stream -m userptr -c 60' \
  'bk_camtest stream -f rgb565 -b 1 -c 5' \
  'bk_camtest neg' \
  'bk_camtest stress' \
  'bk_camtest stress -m userptr -b 4' \
  'bk_camtest stress -m userptr -b 1' \
  'bk_camtest stream -t 5 -c 2' \
  'bk_camtest stream -q -t 5 -c 2' \
  'bk_camtest stream -r 0' \
  'bk_camtest stream -r 121' \
  'bk_camtest stream -q -r' \
  'bk_camtest stream -r -q' \
  'bk_camtest stream -r 20x' \
  'bk_camtest single -d /dev/missing' \
  'bk_camtest single -b 0' \
  'bk_camtest single -b 5' \
  'bk_camtest single -w 65536' \
  'bk_camtest single -h 0' \
  'bk_camtest stream -c -1' \
  'bk_camtest single -f uyvy -w 123' \
  'bk_camtest single -f bad' \
  'bk_camtest single -m bad' \
  'bk_camtest single -t' \
  'bk_camtest single -w 123 -h 45 -f rgb565' \
  'bk_camtest single -m userptr -b 3'
for fault in zero ff short; do
  printf '\nBK_FAULT=%s\n' "$fault"
  run_case 'bk_camtest single -m userptr'
done

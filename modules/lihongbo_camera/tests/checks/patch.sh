#!/usr/bin/env bash
# // AI-assisted: 在临时副本检查 V4L2 草案与原有诊断，待人工校验
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
src=${VELA:-$HOME/vela-opensource}/nuttx/drivers/video
dst="$tmp/nuttx/drivers/video"
mkdir -p "$dst"
cp "$src"/{v4l2_cap.c,video_framebuff.h} "$dst/"
diagnose() {
  if checks/check.sh "$dst/v4l2_cap.c" > "$tmp/$1" 2>&1; then
    : > "$tmp/$1.txt"
  else
    grep 'error:' "$tmp/$1" | sed 's/^.*error: //' | sort > "$tmp/$1.txt"
    test -s "$tmp/$1.txt"
  fi
}
diagnose original
git -C "$tmp" apply --check "$PWD/patches/v4l2_cap.patch"
patch --dry-run -d "$tmp" -p1 < patches/v4l2_cap.patch
echo "PASS git apply --check and patch --dry-run -p1"
patch -d "$tmp" -p1 < patches/v4l2_cap.patch
diagnose patched
comm -13 "$tmp/original.txt" "$tmp/patched.txt" > "$tmp/new"
cat "$tmp/new"
test ! -s "$tmp/new"
echo "PASS patch applied to temporary copy, no new compiler diagnostics"
echo "Original diagnostics $(wc -l < "$tmp/original.txt"), patched $(wc -l < "$tmp/patched.txt")"

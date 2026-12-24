#!/usr/bin/env bash
# // AI-assisted: Replay vendor patches in disposable Git worktrees.
set -euo pipefail
cd "$(dirname "$0")/../../../.."
root=$PWD
camera=$root/modules/lihongbo_camera
display=$root/modules/jiangboran_display/patches/vendor-beken
tmp=$(mktemp -d /tmp/bk7258-replay.XXXXXXXX)
trap 'rm -rf -- "$tmp"' EXIT
echo "embos base $(git rev-parse HEAD)"
git --version

apply_checked() {
  local patch=$1
  shift
  echo "git apply --check --index $* ${patch##*/}"
  git apply --check --index "$@" "$patch"
  git apply --index "$@" "$patch"
}

apply_display() {
  local patch
  for patch in "$display"/000[12]-*.patch; do
    apply_checked "$patch" --include='chips/bk7258/bk7258_gc9d01.c' \
      --include='chips/bk7258/bk7258_lcdspi.c' \
      --include='chips/bk7258/bk7258_lcdspi.h'
  done
  for name in bk7258_gc9d01.c bk7258_lcdspi.c bk7258_lcdspi.h; do
    test -s "chips/bk7258/$name"
  done
  grep -q 'DMA' chips/bk7258/bk7258_lcdspi.c
}

for order in p2 display-first display-last; do
  echo "=== $order ==="
  git init -q "$tmp/$order"
  cd "$tmp/$order"
  for patch in "$root"/patches/000[12]-*.patch \
    "$root"/modules/xushihao_kernel_xts/patches/0001-vendor-beken-*.patch; do
    apply_checked "$patch"
  done
  if [[ $order == p2 ]]; then
    # PR #2 is a raw diff. Only test mail import on the P2 patch.
    git -c user.name=Replay -c user.email=replay@localhost commit -qm baseline
    git clone -q . "$tmp/mail"
    git -C "$tmp/mail" -c user.name=Replay -c user.email=replay@localhost \
      am "$camera"/patches/0001-bk7258_dvp-P2-YUV_BUF-I2C.patch
    echo "PASS standalone P2 git am on PR #2"
  fi
  if [[ $order == display-first ]]; then apply_display; fi
  apply_checked "$camera"/patches/0001-bk7258_dvp-P2-YUV_BUF-I2C.patch
  if [[ $order == display-last ]]; then apply_display; fi

  board=boards/bk7258/bk7258-devkit
  chip=chips/bk7258
  for src in "$camera/src/vendor/beken/$board/src/bk7258_camera.c" \
             "$camera/src/vendor/beken/$board/configs/p2-cam/defconfig" \
             "$camera/src/vendor/beken/$chip/bk7258_camera_plat.c" \
             "$camera/src/vendor/beken/$chip/bk7258_camera_plat.h" \
             "$camera/src/vendor/beken/$chip/bk7258_dvp.c" \
             "$camera/src/vendor/beken/$chip/bk7258_i2c_bitbang.c" \
             "$camera/src/vendor/beken/$chip/include/irq.h"; do
    cmp "$src" "${src#"$camera/src/vendor/beken/"}"
  done
  grep -q 'bk7258_camera_initialize()' "$board/src/beken_ap.c"
  grep -q 'bk7258_camera_plat.c' "$chip/Make.defs"
  grep -q 'bk7258_camera_plat.c' "$chip/CMakeLists.txt"
  grep -q 'bk7258_camera.c' "$board/src/CMakeLists.txt"
  grep -q '^config BK7258_CAMERA$' "$chip/Kconfig"
  sed -n '/^config BK7258_DVP/,$p' "$camera/src/Kconfig.p2_fragment" > "$tmp/expected"
  sed -n '/^config BK7258_DVP/,$p' "$chip/Kconfig" | sed '$d' | sed '$d' > "$tmp/actual"
  cmp "$tmp/expected" "$tmp/actual"
  if [[ $order == p2 ]]; then
    cat > CMakeLists.txt <<'CMAKE'
# // AI-assisted: Verify vendor target membership without building NuttX.
cmake_minimum_required(VERSION 3.16)
project(cp_sources NONE)
add_library(arch OBJECT)
add_library(board OBJECT)
set_target_properties(arch board PROPERTIES LINKER_LANGUAGE C)
set(CONFIG_ARCH_CHIP_BK7258 ON)
set(CONFIG_BK7258_DVP ON)
set(CONFIG_BK7258_CAMERA ON)
add_subdirectory(chips/bk7258)
add_subdirectory(boards/bk7258/bk7258-devkit)
foreach(target arch board)
  get_target_property(files ${target} SOURCES)
  message(STATUS "${target}: ${files}")
  if(target STREQUAL "arch")
    set(required bk7258_dvp.c bk7258_camera_plat.c bk7258_i2c_bitbang.c)
  else()
    set(required beken_ap.c bk7258_camera.c)
  endif()
  foreach(name IN LISTS required)
    if(NOT "${CMAKE_CURRENT_SOURCE_DIR}/chips/bk7258/${name}" IN_LIST files
       AND NOT "${CMAKE_CURRENT_SOURCE_DIR}/boards/bk7258/bk7258-devkit/src/${name}" IN_LIST files)
      message(FATAL_ERROR "Missing ${name}")
    endif()
  endforeach()
endforeach()
CMAKE
    cmake -S . -B build
  fi
  echo "PASS $order, vendor sources byte-identical, CP build wiring present"
done

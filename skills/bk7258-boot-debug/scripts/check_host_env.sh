#!/usr/bin/env bash
# Deterministic host & serial environment check for BK7258 openVela bring-up.
# Usage: bash check_host_env.sh [SERIAL_PORT]
set -u

SERIAL_PORT="${1:-${SERIAL_PORT:-/dev/ttyUSB0}}"
PATH="$HOME/.local/bin:$PATH"

echo "=== Host Environment Check ==="
if command -v lsb_release >/dev/null 2>&1; then
  echo "OS: $(lsb_release -ds)"
else
  echo "OS: $(uname -srm)"
fi
echo "ARCH: $(uname -m)"
echo "CPUS: $(nproc)"
echo "MEM: $(free -h | awk '/^Mem:/ {print $2 " total, " $7 " avail"}')"
echo "DISK_HOME: $(df -h "$HOME" | awk 'NR==2 {print $4 " avail / " $2 " total (" $5 " used)"}')"

echo "=== Tools Check ==="
for cmd in git git-lfs repo python3 cmake picocom; do
  if command -v "$cmd" >/dev/null 2>&1; then
    if [ "$cmd" = "picocom" ]; then
      ver="$("$cmd" --help 2>&1 | head -n 1)"
    elif [ "$cmd" = "repo" ]; then
      ver="$("$cmd" --version 2>&1 | grep -m1 'repo launcher version' || "$cmd" --version 2>&1 | head -n 1)"
    else
      ver="$("$cmd" --version 2>&1 | head -n 1)"
    fi
    echo "OK   $cmd: $ver"
  else
    echo "MISS $cmd"
  fi
done

echo "=== Serial Check ==="
if [ -e "$SERIAL_PORT" ]; then
  ls -la "$SERIAL_PORT"
  echo "OK   serial_node: $SERIAL_PORT"
elif AUTO_PORT="$(ls /dev/ttyUSB* 2>/dev/null | head -n 1)" && [ -n "$AUTO_PORT" ]; then
  ls -la "$AUTO_PORT"
  echo "OK   serial_node: $AUTO_PORT (auto-detected)"
else
  echo "MISS serial_node: /dev/ttyUSB*"
fi

if id -nG 2>/dev/null | grep -qw dialout; then
  echo "OK   group_dialout_active: yes"
elif getent group dialout 2>/dev/null | grep -qw "$(id -un)"; then
  echo "WARN group_dialout_active: configured (re-login or run 'newgrp dialout')"
else
  echo "MISS group_dialout_active: user not in dialout group"
fi

if dpkg -l brltty 2>/dev/null | grep -q '^ii'; then
  echo "WARN brltty: installed (may hijack CH340 1a86:7523)"
else
  echo "OK   brltty: not installed"
fi

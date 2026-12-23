#!/usr/bin/env python3
"""check_defconfig.py - Deterministic Kconfig red-line checker for BK7258 openVela.
AI-assisted: Encodes verified hardware/runtime traps E006, E007, E009, and 240 MHz
LOOPSPERMSEC calibration checks against a NuttX .config file.
"""

import argparse
import os
import re
import sys


def parse_config(path: str) -> dict:
    cfg = {}
    with open(path, "r", encoding="utf-8", errors="ignore") as f:
        for raw in f:
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            if "=" in line:
                k, v = line.split("=", 1)
                cfg[k.strip()] = v.strip()
    return cfg


def main() -> int:
    parser = argparse.ArgumentParser(description="Check BK7258 NuttX .config against known traps")
    parser.add_argument("config", help="Path to cmake_out/<build>/.config")
    args = parser.parse_args()

    if not os.path.isfile(args.config):
        print(f"FAIL: config not found: {args.config}", file=sys.stderr)
        return 1

    cfg = parse_config(args.config)
    fails = 0
    warns = 0

    def report(level: str, msg: str) -> None:
        nonlocal fails, warns
        print(f"{level:<4} {msg}")
        if level == "FAIL":
            fails += 1
        elif level == "WARN":
            warns += 1

    # E006: builtin apps require both CONFIG_BUILTIN and CONFIG_NSH_BUILTIN_APPS
    has_builtin = cfg.get("CONFIG_BUILTIN") == "y"
    has_nsh_builtin = cfg.get("CONFIG_NSH_BUILTIN_APPS") == "y"
    has_apps = any(cfg.get(k) == "y" for k in (
        "CONFIG_EXAMPLES_LCD_DEMO",
        "CONFIG_EXAMPLES_BK_CAMTEST",
        "CONFIG_EXAMPLES_PREVIEW_E2E",
    ))
    if has_apps and not (has_builtin and has_nsh_builtin):
        report("FAIL", "E006: custom app enabled without CONFIG_BUILTIN=y and CONFIG_NSH_BUILTIN_APPS=y")
    else:
        report("OK", f"builtin_apps: CONFIG_BUILTIN={cfg.get('CONFIG_BUILTIN', 'n')} "
                     f"CONFIG_NSH_BUILTIN_APPS={cfg.get('CONFIG_NSH_BUILTIN_APPS', 'n')}")

    # E007: procfs broke CP-only early boot
    if cfg.get("CONFIG_FS_PROCFS") == "y":
        report("FAIL", "E007: CONFIG_FS_PROCFS=y is enabled (known silent boot hang on CP-only)")
    else:
        report("OK", "procfs: disabled (safe for CP-only boot)")

    # E009: BK7258 DMA0 only has channels 0..7
    if cfg.get("CONFIG_BK7258_GC9D01_DMA") == "y":
        ch_str = cfg.get("CONFIG_BK7258_GC9D01_DMA_CHANNEL", "")
        if re.fullmatch(r"\d+", ch_str):
            ch = int(ch_str)
            if 0 <= ch <= 7:
                report("OK", f"dma0_channel: {ch} (within 0..7)")
            else:
                report("FAIL", f"E009: CONFIG_BK7258_GC9D01_DMA_CHANNEL={ch} out of range 0..7")
        else:
            report("FAIL", f"E009: invalid CONFIG_BK7258_GC9D01_DMA_CHANNEL='{ch_str}'")
    else:
        report("OK", "dma0_channel: GC9D01 DMA not enabled")

    # 240 MHz LOOPSPERMSEC sanity check
    loops_str = cfg.get("CONFIG_BOARD_LOOPSPERMSEC", "")
    if re.fullmatch(r"\d+", loops_str):
        loops = int(loops_str)
        if loops < 100000:
            report("WARN", f"loops_per_msec: {loops} (low for 240MHz+I-Cache; expected ~180000 for GC2145 I2C/reset)")
        else:
            report("OK", f"loops_per_msec: {loops}")
    else:
        report("WARN", f"loops_per_msec: not set or non-numeric ('{loops_str}')")

    # Camera / V4L2 buffer sanity
    if cfg.get("CONFIG_BK7258_CAMERA") == "y":
        req_max = cfg.get("CONFIG_VIDEO_REQBUFS_COUNT_MAX", "0")
        if int(req_max) >= 2:
            report("OK", f"camera_reqbufs_max: {req_max}")
        else:
            report("WARN", f"camera_reqbufs_max: {req_max} (< 2 may block streaming)")

    print(f"SUMMARY: fails={fails} warns={warns}")
    return 1 if fails > 0 else 0


if __name__ == "__main__":
    sys.exit(main())

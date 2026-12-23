#!/usr/bin/env python3
"""probe_board.py - Auto-detect /dev/ttyUSB* and run deterministic NSH checks.
AI-assisted: Stdlib-only serial probe (no pyserial dependency) for BK7258 openVela.
Supports modes: dev, lcd, cam, e2e.
"""

import argparse
import glob
import os
import select
import sys
import time


def open_serial(port: str) -> int:
    os.system(f"stty -F {port} 115200 cs8 -cstopb -parenb raw -echo")
    return os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)


def wait_for(fd: int, marker: bytes, timeout: float, nudge: bool = False) -> bytes:
    buf = b""
    t0 = time.time()
    last_nudge = t0
    while time.time() - t0 < timeout:
        if nudge and time.time() - last_nudge > 2.0:
            os.write(fd, b"\r\n")
            last_nudge = time.time()
        if select.select([fd], [], [], 0.1)[0]:
            d = os.read(fd, 4096)
            if d:
                buf += d
                sys.stdout.buffer.write(d)
                sys.stdout.flush()
                if marker in buf:
                    return buf
    return buf


def run_cmd(fd: int, cmd: str, marker: bytes, timeout: float) -> bytes:
    hdr = f"\n=== {cmd} ===\n".encode()
    sys.stdout.buffer.write(hdr)
    sys.stdout.flush()
    for ch in (cmd + "\r\n").encode():
        os.write(fd, bytes([ch]))
        time.sleep(0.01)
    return hdr + wait_for(fd, marker, timeout)


def main() -> int:
    parser = argparse.ArgumentParser(description="Probe BK7258 openVela over serial")
    parser.add_argument("--mode", choices=("dev", "lcd", "cam", "e2e"), default="dev")
    parser.add_argument("--port", default="", help="Override serial port (auto-detect if omitted)")
    parser.add_argument("--log", default="", help="Save raw serial output to this file")
    parser.add_argument("--boot-timeout", type=float, default=20.0)
    args = parser.parse_args()

    if args.port:
        port = args.port
    else:
        ports = sorted(glob.glob("/dev/ttyUSB*"))
        if not ports:
            print("FAIL: no /dev/ttyUSB* device found", file=sys.stderr)
            return 1
        port = ports[0]

    print(f"PORT: {port}  MODE: {args.mode}")
    fd = open_serial(port)
    try:
        out = wait_for(fd, b"nsh>", args.boot_timeout, nudge=True)
        if b"nsh>" not in out:
            print("\nVERDICT: NO_NSH_PROMPT")
            return 1

        if args.mode == "dev":
            out += run_cmd(fd, "ls /dev", b"zero", 3.0)
        elif args.mode == "lcd":
            out += run_cmd(fd, "lcd_demo checker /dev/lcd0", b"avg_us=", 6.0)
            time.sleep(0.2)
            out += run_cmd(fd, "lcd_demo checker /dev/lcd1", b"avg_us=", 6.0)
        elif args.mode == "cam":
            out += run_cmd(fd, "bk_camtest single -f uyvy", b"bk_camtest single", 15.0)
            time.sleep(0.2)
            out += run_cmd(fd, "bk_camtest stream -f uyvy -c 3 -q", b"ok=", 12.0)
        elif args.mode == "e2e":
            out += run_cmd(fd, "preview_e2e 5", b"PREVIEW_E2E_SUMMARY", 25.0)

        if args.log:
            os.makedirs(os.path.dirname(os.path.abspath(args.log)), exist_ok=True)
            with open(args.log, "wb") as f:
                f.write(out)
            print(f"\nSAVED: {args.log}")
        print("\nVERDICT: DONE")
        return 0
    finally:
        os.close(fd)


if __name__ == "__main__":
    sys.exit(main())

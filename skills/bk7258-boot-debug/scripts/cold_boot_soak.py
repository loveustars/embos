#!/usr/bin/env python3
"""cold_boot_soak.py - Deterministic reboot & stability soak tester for BK7258 openVela.
AI-assisted: Uses board `reboot_dl` (AON WDT full SoC reset) to run N automated
boot cycles, and/or periodic heartbeat checks for M minutes. Saves raw serial log.
"""

import argparse
import glob
import os
import select
import sys
import time

FAULT_KEYWORDS = (b"HardFault", b"BusFault", b"MemManage", b"UsageFault", b"panic", b"Assertion failed")


def find_port(override: str) -> str:
    if override:
        return override
    ports = sorted(glob.glob("/dev/ttyUSB*"))
    if not ports:
        raise RuntimeError("No /dev/ttyUSB* device found")
    return ports[0]


def open_serial(port: str) -> int:
    os.system(f"stty -F {port} 115200 cs8 -cstopb -parenb raw -echo")
    return os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)


def wait_for(fd: int, marker: bytes, timeout: float, nudge: bool = False) -> bytes:
    buf = b""
    t0 = time.time()
    last_nudge = t0
    while time.time() - t0 < timeout:
        if nudge and time.time() - last_nudge > 1.0:
            os.write(fd, b"\r\n")
            last_nudge = time.time()
        if select.select([fd], [], [], 0.1)[0]:
            d = os.read(fd, 4096)
            if d:
                buf += d
                if marker in buf:
                    return buf
    return buf


def send_line(fd: int, cmd: str) -> None:
    for ch in (cmd + "\r\n").encode():
        os.write(fd, bytes([ch]))
        time.sleep(0.008)


def has_fault(data: bytes) -> bool:
    return any(kw in data for kw in FAULT_KEYWORDS)


def run_reboots(port: str, count: int, logf) -> int:
    ok = 0
    times = []
    faults = 0
    fd = open_serial(port)
    try:
        # Ensure we start at nsh>
        init = wait_for(fd, b"nsh>", 10.0, nudge=True)
        logf.write(b"\n=== INIT ===\n" + init)
        logf.flush()
        if b"nsh>" not in init:
            print("FAIL: initial nsh> prompt not reached", flush=True)
            return 1

        for i in range(1, count + 1):
            hdr = f"\n=== REBOOT CYCLE {i}/{count} ===\n"
            print(hdr.strip(), flush=True)
            logf.write(hdr.encode())
            t0 = time.time()
            send_line(fd, "reboot_dl")
            armed = wait_for(fd, b"REBOOT_DL_ARMED", 3.0)
            logf.write(armed)
            # Wait for chip reset & fresh NSH prompt
            time.sleep(0.5)
            # Drain any leftover echo before waiting for new boot
            while select.select([fd], [], [], 0.05)[0]:
                os.read(fd, 4096)
            boot = wait_for(fd, b"nsh>", 15.0, nudge=True)
            dt = time.time() - t0
            logf.write(boot)
            logf.flush()
            fault = has_fault(boot)
            if fault:
                faults += 1
            if b"nsh>" in boot and not fault:
                ok += 1
                times.append(dt)
                print(f"  PASS cycle={i} boot_s={dt:.2f}", flush=True)
            else:
                print(f"  FAIL cycle={i} boot_s={dt:.2f} fault={fault}", flush=True)

        avg = sum(times) / len(times) if times else 0.0
        summary = f"\nREBOOT_SUMMARY ok={ok}/{count} faults={faults} avg_boot_s={avg:.2f}\n"
        print(summary.strip(), flush=True)
        logf.write(summary.encode())
        logf.flush()
        return 0 if (ok == count and faults == 0) else 1
    finally:
        os.close(fd)


def run_soak(port: str, minutes: float, interval_s: float, logf) -> int:
    fd = open_serial(port)
    ok = 0
    total = 0
    faults = 0
    deadline = time.time() + minutes * 60.0
    try:
        init = wait_for(fd, b"nsh>", 10.0, nudge=True)
        logf.write(b"\n=== SOAK START ===\n" + init)
        logf.flush()
        if b"nsh>" not in init:
            print("FAIL: soak initial nsh> not reached", flush=True)
            return 1

        while time.time() < deadline:
            total += 1
            ts = time.strftime("%Y-%m-%d %H:%M:%S")
            hdr = f"\n=== HEARTBEAT {total} @ {ts} ===\n"
            logf.write(hdr.encode())
            send_line(fd, "uptime")
            resp = wait_for(fd, b"nsh>", 5.0)
            logf.write(resp)
            # Check /dev every 5th heartbeat
            if total % 5 == 0:
                send_line(fd, "ls /dev")
                dev = wait_for(fd, b"zero", 4.0)
                logf.write(dev)
                resp += dev
            logf.flush()
            fault = has_fault(resp)
            if fault:
                faults += 1
            if b"nsh>" in resp and not fault:
                ok += 1
                status = "OK"
            else:
                status = "FAIL"
            line = f"[{ts}] hb={total} status={status} fault={fault}"
            print(line, flush=True)
            logf.write((line + "\n").encode())
            logf.flush()
            rem = deadline - time.time()
            if rem <= 0:
                break
            time.sleep(min(interval_s, rem))

        summary = f"\nSOAK_SUMMARY minutes={minutes} ok={ok}/{total} faults={faults}\n"
        print(summary.strip(), flush=True)
        logf.write(summary.encode())
        logf.flush()
        return 0 if (ok == total and faults == 0) else 1
    finally:
        os.close(fd)


def main() -> int:
    parser = argparse.ArgumentParser(description="BK7258 reboot & stability soak tester")
    parser.add_argument("--port", default="")
    parser.add_argument("--reboots", type=int, default=0, help="Number of reboot_dl cycles")
    parser.add_argument("--soak-minutes", type=float, default=0.0, help="Soak test duration in minutes")
    parser.add_argument("--interval", type=float, default=60.0, help="Heartbeat interval in seconds")
    parser.add_argument("--log", required=True, help="Output raw serial log path")
    args = parser.parse_args()

    if args.reboots <= 0 and args.soak_minutes <= 0:
        print("Specify --reboots N and/or --soak-minutes M", file=sys.stderr)
        return 1

    port = find_port(args.port)
    os.makedirs(os.path.dirname(os.path.abspath(args.log)), exist_ok=True)
    rc = 0
    with open(args.log, "wb") as logf:
        logf.write(f"PORT={port} REBOOTS={args.reboots} SOAK_MIN={args.soak_minutes}\n".encode())
        if args.reboots > 0:
            rc |= run_reboots(port, args.reboots, logf)
        if args.soak_minutes > 0:
            rc |= run_soak(port, args.soak_minutes, args.interval, logf)
    return rc


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Build and check bk_preview on macOS or Linux with only clang and Python 3."""
import errno
import random
import re
import struct
import subprocess
import tempfile
from pathlib import Path

APP = Path(__file__).resolve().parents[1]
LOG = APP.parents[3] / "logs/realboard_probe_20261215.log"
ADDRESSES = (0x60411F40, 0x60669FE0)


def dump(log, address):
    # Strip the per-byte UART prefix, then use the row offsets, never ASCII.
    marker = b"dump,address: 0x%08X size: 0x00000040" % address
    assert log.count(marker) == 1
    block = log.split(marker)[1].split(b"=== CMD:", 1)[0]
    rows = re.findall(rb"^\$?([0-9A-F]{8}): ((?:[0-9A-F]{2} ){16})", block, re.M)
    assert [int(off, 16) for off, _ in rows] == [0, 16, 32, 48]
    return b"".join(bytes.fromhex(row.decode("ascii")) for _, row in rows)


def fixture():
    # Different Y0/Y1, U/V, rows and neighbors including values outside
    # nominal video range. Place both pixels of each logged pair at sampled
    # positions so all 32 luminances per dump survive decimation.
    n = 640 * 480 * 2
    src = bytearray(random.Random(7258).getrandbits(8 * n).to_bytes(n, "little"))
    log = re.sub(rb"cpu1:\(\d+\):", b"", LOG.read_bytes())
    for dy, addr in enumerate(ADDRESSES):
        data = dump(log, addr)
        y, uv = data[1::2], data[::2]
        assert len(data) == 64 and 55 <= min(y) < max(y) <= 90
        assert all(abs(c - 128) <= 16 for c in uv)
        if dy == 0:
            assert data[:4] == bytes.fromhex("85 3b 77 3b")
            assert (min(y), max(y)) == (59, 87)
        print(f"UART 0x{addr:X} Y={min(y)}..{max(y)} UV={min(uv)}..{max(uv)}")
        for dx in range(32):
            off = 3 * dy * 1280 + 4 * ((80 + 3 * dx) // 2)
            pair = 4 * (dx // 2)
            src[off:off + 4] = data[pair:pair + 4]
    return src


def reference(src, swap):
    # Scalar oracle, independent of the two-output stepping in the C loop.
    pixels = []
    for dy in range(160):
        for dx in range(160):
            x = 80 + 3 * dx
            off = 1280 * (3 * dy) + 4 * (x // 2)
            u, y0, v, y1 = src[off:off + 4]
            if swap:
                u, v = v, u
            c = (y0, y1)[x % 2] - 16
            d, e = u - 128, v - 128
            rgb = (298*c + 409*e, 298*c - 100*d - 208*e, 298*c + 516*d)
            r, g, b = (min(255, max(0, (k + 128) // 256)) for k in rgb)
            pixels.append((r // 8) * 2048 + (g // 4) * 32 + b // 8)
    return pixels


def check_rgb(path, expected, src):
    pixels = struct.unpack("<25600H", path.read_bytes())
    for i, pixel in enumerate(pixels):
        assert pixel == expected[i], (i % 160, i // 160, pixel, expected[i])
    for dy, addr in enumerate(ADDRESSES):
        spread = []
        for dx in range(32):
            p = pixels[160 * dy + dx]
            r = (p >> 11) * 255 // 31
            g = ((p >> 5) & 63) * 255 // 63
            b = (p & 31) * 255 // 31
            spread.append(max(r, g, b) - min(r, g, b))
            y = src[1280 * dy * 3 + 2 * (80 + dx * 3) + 1]
            luma = (77 * r + 150 * g + 29 * b + 128) // 256
            assert abs(luma - (y - 16) * 298 // 256) <= 7, (addr, dx)
        assert max(spread) <= 55, (addr, max(spread))
        print(f"PASS 0x{addr:X} 32 pixels, max RGB spread={max(spread)}")
    print("PASS 25600/25600 RGB565-LE words")


def check_ppm(path):
    header = b"P6\n160 160\n255\n"
    data = path.read_bytes()
    assert data.startswith(header)
    data = data[len(header):]
    colors = [bytes.fromhex(s) for s in
              ("ff0000", "00ff00", "0000ff", "ffffff", "838183", "000000")]
    row = b"".join(colors[x * 3 // 80] for x in range(160))
    white = colors[3] * 160
    assert data == row * 128 + white * 4 + row * 28
    print("PASS P6 160x160, 6 bands, white stripe rows 128..131")


def check_times(output):
    trace = re.findall(r"frame=(\d+) index=(\d+) rc=(-?\d+) T1_us=(\d+) "
                       r"T2_us=(\d+) T3_us=(\d+) T4_us=(\d+)", output)
    assert len(trace) == 8
    samples = []
    for i, fields in enumerate(trace, 1):
        n, idx, rc, t1, t2, t3, t4 = map(int, fields)
        assert (n, idx) == (i, (i - 1) % 2)
        assert rc == {2: -errno.EIO, 4: -errno.ETIMEDOUT}.get(i, 0)
        assert 0 < t1 <= t2 <= t3 <= t4
        if not rc:
            samples.append((t2 - t1, t3 - t2, t4 - t3, t4 - t1))
    for name, times in zip(("T1->T2", "T2->T3", "T3->T4", "T1->T4"), zip(*samples)):
        stats = f"{min(times)}/{sum(times) // len(times)}/{max(times)}"
        assert f"{name} us min/avg/max={stats}" in output
    print("PASS timestamps and min/avg/max for all four intervals")


def main():
    src = fixture()
    work = Path(tempfile.mkdtemp(prefix="bk-preview-"))
    inp = work / "probe.uyvy"
    out = work / "probe.rgb565"
    inp.write_bytes(src)
    flags = ["clang", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror"]
    for swap in (0, 1):
        expected = reference(src, swap)
        for san in (False, True):
            name = f"preview-{swap}" + ("-san" if san else "")
            exe = work / name
            ppm = work / (name + ".ppm")
            cmd = flags + [f"-DUV_SWAP={swap}"]
            if san:
                cmd += ["-DCONFIG_EXAMPLES_BK_PREVIEW_TRACE=1",
                        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        "-fno-omit-frame-pointer"]
            print(" ".join(cmd), flush=True)
            subprocess.run(cmd + ["bk_preview_main.c", "uyvy_to_rgb565.c", "-o", exe],
                           cwd=APP, check=True)
            result = subprocess.run([exe, inp, out, ppm], stdout=subprocess.PIPE,
                                    text=True, check=True)
            print(result.stdout, end="")
            if san:
                check_times(result.stdout)
            check_rgb(out, expected, src)
            check_ppm(ppm)
    print("PPM", work / "preview-0.ppm")


if __name__ == "__main__":
    main()

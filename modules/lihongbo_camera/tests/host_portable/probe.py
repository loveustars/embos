# // AI-assisted: Decode preserved little-endian UART dump samples.
from pathlib import Path
import re

log = Path(__file__).resolve().parents[2] / "logs/realboard_probe_20261215.log"
lines = log.read_bytes().split(b"\n")


def row(line, offset):
    text = re.sub(rb"cpu1:\(\d+\):", b"", lines[line - 1]).lstrip(b"$")
    prefix = b"%08X: " % offset
    assert text.startswith(prefix), (line, text)
    return bytes.fromhex(text[len(prefix):].split(b"  ")[0].decode("ascii"))


def words(data):
    return tuple(int.from_bytes(data[i:i+4], "little")
                 for i in range(0, len(data), 4))


for source, expected in [
    ((828, 832, 834), (0xc, 0xc70a8095, 0, 0x60000480)),
    ((1398, 1404, 1406), (0x27800c, 0xdf0a8095, 0x209, 0x60002500)),
    ((1512, 1518, 1520), (0x27800c, 0xcf0a8095, 0, 0x60002580)),
]:
    a, b, c = source
    actual = words(row(a, 32)[8:12] + row(b, 48)[:8] + row(c, 64)[:4])
    assert actual == expected, (source, actual)
    print("PASS SYS", source, *(f"{x:08x}" for x in actual))

# Line 1291 is interrupted by console output. Check complete rows only.
pads = {}
for line, offset in [(1289, 0), (1295, 32), (1297, 48), (1299, 64), (1301, 80)]:
    for index, value in enumerate(words(row(line, offset))):
        pads[26 + offset // 4 + index] = value
for pin in (27, 29, 34, 35, 36, 37, 38, 39):
    assert pads[pin] & 0xff == 0x48
for pin in (28, 42, 43, 49):
    assert pads[pin] & 0xff == 3
print("PASS GPIO complete rows in factory dump (not a software I2C trace)")

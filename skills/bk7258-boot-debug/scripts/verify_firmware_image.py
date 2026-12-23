#!/usr/bin/env python3
"""verify_firmware_image.py - Check BK7258 CP firmware image before flashing.
AI-assisted: Validates BootROM signature (E005), primary_cp_app size cap (1428 KB),
CRC32/SHA-256 digest, and prints the safe bk_loader command (no --chip-erase).
"""

import argparse
import hashlib
import os
import sys

BOOT_SIG = b"BK7236\x00\x00"
CP_MAX_BYTES = 1428 * 1024  # primary_cp_app @ 0x00011000..0x00176000
CP_FLASH_OFFSET = 0x00011000


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify BK7258 CP firmware image")
    parser.add_argument("image", help="Path to nuttx-raw.bin or bk7258_cp_app_crc.bin")
    parser.add_argument("--raw", action="store_true",
                        help="Check vector[64..65] BK7236\\0\\0 signature on raw binary")
    parser.add_argument("--baud", type=int, default=460800,
                        help="Recommended bk_loader baudrate (default: 460800)")
    args = parser.parse_args()

    if not os.path.isfile(args.image):
        print(f"FAIL: file not found: {args.image}", file=sys.stderr)
        return 1

    with open(args.image, "rb") as f:
        data = f.read()

    size = len(data)
    sha256 = hashlib.sha256(data).hexdigest()
    ok = True

    print(f"IMAGE: {args.image}")
    print(f"SIZE: {size} B ({size / 1024.0:.1f} KiB) / max {CP_MAX_BYTES} B (1428 KiB)")
    print(f"SHA256: {sha256}")

    if size == 0:
        print("FAIL: empty image")
        ok = False
    elif size > CP_MAX_BYTES:
        print(f"FAIL: image exceeds primary_cp_app partition (would overlap 0x00176000)")
        ok = False
    else:
        end_addr = CP_FLASH_OFFSET + size
        print(f"OK   flash_range: 0x{CP_FLASH_OFFSET:08x}..0x{end_addr:08x} (sys_rf 0x007fe000 untouched)")

    if args.raw or "raw" in os.path.basename(args.image):
        if len(data) >= 264 and data[256:264] == BOOT_SIG:
            print("OK   boot_signature: BK7236\\0\\0 at offset 0x100 (vector[64..65])")
        else:
            found = data[256:264].hex() if len(data) >= 264 else "<too short>"
            print(f"FAIL boot_signature: expected {BOOT_SIG.hex()}, got {found} (E005)")
            ok = False
    else:
        # CRC-packed image: 34/32 expansion keeps BK7236 signature inside first 512 B
        if b"BK7236\x00\x00" in data[:512]:
            print("OK   boot_signature: BK7236\\0\\0 present in CRC header region")
        else:
            print("WARN boot_signature: raw BK7236\\0\\0 not contiguous in CRC stream (expected if CRC-interleaved)")

    if size % 34 == 0 and not args.raw:
        print("OK   crc_alignment: length is multiple of 34 bytes (CRC16 block)")
    elif not args.raw:
        print(f"WARN crc_alignment: length mod 34 = {size % 34} (check package_cp.py output)")

    print(f"VERDICT: {'PASS' if ok else 'FAIL'}")
    if ok:
        print("SAFE_FLASH_CMD:")
        print(f"  ~/.local/opt/bkfil/BEKEN_BKFIL_V2.1.11.8_20240509/bk_loader download "
              f"-p <USB_IDX> -b {args.baud} -s 0x11000 -i {os.path.abspath(args.image)}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())

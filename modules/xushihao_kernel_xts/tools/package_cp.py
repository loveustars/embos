#!/usr/bin/env python3
"""Package a raw BK7258 CP(CPU0) application BIN for the 34/32 CRC flash layout.

This host-only tool performs no device I/O.  It validates the NuttX vector
table, pads the raw logical image to 32-byte blocks with 0xff, appends a
big-endian Beken CRC16 (MSB-first poly 0x8005, init 0xffff) after each block,
and writes the result for the CP application partition at flash offset
0x00011000.  Never write the raw nuttx.bin directly to flash.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

FLASH_XIP_BASE = 0x02000000
CP_FLASH_OFFSET = 0x00011000
CP_FLASH_SIZE = 0x00165000          # 1428 KiB physical partition
CP_XIP_ADDRESS = 0x02010000         # 0x02000000 + 0x11000 / 34 * 32
CP_LOGICAL_CAPACITY = CP_FLASH_SIZE // 34 * 32  # 0x00150000
CP_SRAM_START = 0x2806EC00
CP_SRAM_END = 0x2809F700            # PWR_MNG boundary, must not be crossed
VECTOR_COUNT = 80
BOOT_SIGNATURE = b"BK7236\x00\x00"  # vector[64..65], little-endian words
OUTPUT_NAME = "bk7258_cp_app_crc.bin"


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def crc16(data: bytes) -> int:
    """Beken MSB-first CRC16: poly 0x8005, init 0xffff, no reflection."""
    value = 0xFFFF
    for byte in data:
        value ^= byte << 8
        for _ in range(8):
            value = ((value << 1) ^ (0x8005 if value & 0x8000 else 0)) & 0xFFFF
    return value


def encode_34_32(raw: bytes) -> tuple[bytes, int]:
    """Return the flash-encoded image and the padded logical size."""
    padded = raw + b"\xff" * (-len(raw) % 32)
    encoded = bytearray()
    for offset in range(0, len(padded), 32):
        block = padded[offset:offset + 32]
        encoded.extend(block)
        encoded.extend(struct.pack(">H", crc16(block)))
    return bytes(encoded), len(padded)


def validate_raw(raw: bytes) -> dict:
    if len(raw) < VECTOR_COUNT * 4:
        raise ValueError("raw BIN is shorter than the 80-entry vector table")
    if len(raw) > CP_LOGICAL_CAPACITY:
        raise ValueError(
            f"raw BIN is {len(raw)} bytes; logical CP capacity is "
            f"{CP_LOGICAL_CAPACITY} bytes"
        )

    vectors = struct.unpack_from("<80I", raw)
    msp, reset = vectors[0], vectors[1]
    if msp % 8 or not (CP_SRAM_START < msp <= CP_SRAM_END):
        raise ValueError(
            f"initial MSP 0x{msp:08x} is outside CP SRAM or not 8-byte aligned"
        )
    if raw[256:264] != BOOT_SIGNATURE:
        raise ValueError(
            "vector[64..65] boot signature is not BK7236 (expected "
            "0x32374b42, 0x00003633)"
        )
    if not (reset & 1):
        raise ValueError(f"reset vector 0x{reset:08x} is not a Thumb address")

    image_end = CP_XIP_ADDRESS + len(raw)
    for index, vector in enumerate(vectors):
        if index in (0, 64, 65):
            continue
        if not (vector & 1):
            raise ValueError(f"vector[{index}] 0x{vector:08x} is not Thumb")
        target = vector & ~1
        if not (CP_XIP_ADDRESS + VECTOR_COUNT * 4 <= target < image_end):
            raise ValueError(
                f"vector[{index}] 0x{vector:08x} points outside the raw BIN"
            )

    return {
        "initial_msp": f"0x{msp:08x}",
        "reset_vector": f"0x{reset:08x}",
        "boot_signature_hex": raw[256:264].hex(),
        "vector_count": VECTOR_COUNT,
    }


def decode_34_32(encoded: bytes) -> bytes:
    """Decode and verify a 34/32 CRC image (used as a self-check)."""
    if len(encoded) % 34:
        raise ValueError("encoded image is not a multiple of 34 bytes")
    decoded = bytearray()
    for offset in range(0, len(encoded), 34):
        block = encoded[offset:offset + 32]
        expected = int.from_bytes(encoded[offset + 32:offset + 34], "big")
        if crc16(block) != expected:
            raise ValueError(f"bad CRC at encoded offset 0x{offset:x}")
        decoded.extend(block)
    return bytes(decoded)


def package(input_path: Path, out_dir: Path, force: bool = False) -> dict:
    raw = input_path.read_bytes()
    vectors = validate_raw(raw)
    encoded, padded_size = encode_34_32(raw)
    if len(encoded) > CP_FLASH_SIZE:
        raise ValueError(
            f"encoded image {len(encoded)} bytes exceeds CP partition "
            f"{CP_FLASH_SIZE} bytes"
        )

    # Host-side round trip: every CRC block must decode to the padded raw data.
    expected_padded = raw + b"\xff" * (padded_size - len(raw))
    if decode_34_32(encoded) != expected_padded:
        raise ValueError("internal round-trip check failed")

    output_path = out_dir / OUTPUT_NAME
    manifest_path = out_dir / "manifest.json"
    if not force and (output_path.exists() or manifest_path.exists()):
        raise FileExistsError(
            f"output already exists in {out_dir}; pass --force to replace it"
        )

    manifest = {
        "status": "ok",
        "tool": "package_cp.py",
        "format": "bk7258-cp-34-32-crc16",
        "crc": {
            "width": 16,
            "poly": "0x8005",
            "init": "0xffff",
            "refin": False,
            "refout": False,
            "xorout": "0x0000",
            "byte_order": "big-endian",
        },
        "target": {
            "partition": "primary_cp_app",
            "flash_offset": f"0x{CP_FLASH_OFFSET:08x}",
            "partition_size": f"0x{CP_FLASH_SIZE:08x}",
            "xip_address": f"0x{CP_XIP_ADDRESS:08x}",
            "logical_capacity": f"0x{CP_LOGICAL_CAPACITY:08x}",
        },
        "input": {
            "file": input_path.name,
            "raw_size": len(raw),
            "raw_size_hex": f"0x{len(raw):x}",
            "raw_sha256": sha256(raw),
        },
        "output": {
            "file": OUTPUT_NAME,
            "padded_logical_size": padded_size,
            "encoded_size": len(encoded),
            "encoded_size_hex": f"0x{len(encoded):x}",
            "encoded_sha256": sha256(encoded),
        },
        "vectors": vectors,
        "warnings": [
            "Write only to CP application partition 0x00011000.",
            "Never erase primary_bootloader (0x00000000), sys_rf (0x007fe000), "
            "easyflash (0x007fa000), easyflash_ap (0x007fc000), or "
            "sys_net (0x007ff000).",
            "This file is CRC-encoded physical flash data, not an ELF or raw BIN.",
        ],
    }

    out_dir.mkdir(parents=True, exist_ok=True)
    output_path.write_bytes(encoded)
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    if output_path.read_bytes() != encoded:
        raise ValueError("output readback differs from generated image")
    if json.loads(manifest_path.read_text(encoding="utf-8")) != manifest:
        raise ValueError("manifest readback differs from generated manifest")
    return manifest


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, required=True,
                        help="raw logical nuttx.bin produced by NuttX")
    parser.add_argument("--out", type=Path, required=True,
                        help="output directory for CRC BIN and manifest.json")
    parser.add_argument("--force", action="store_true",
                        help="replace existing output files in --out")
    args = parser.parse_args()
    try:
        manifest = package(args.input, args.out, args.force)
    except (OSError, ValueError) as error:
        parser.exit(1, f"package_cp: {error}\n")
    print(f"{args.out / OUTPUT_NAME}: ok")
    print(f"write at flash offset {manifest['target']['flash_offset']} "
          f"({manifest['output']['encoded_size']} bytes)")
    print(f"sha256 {manifest['output']['encoded_sha256']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

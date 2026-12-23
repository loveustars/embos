#!/usr/bin/env python3
"""Package a linked BK7258 CP binary using the official SDK CRC formatter."""

import argparse
import hashlib
import json
from pathlib import Path
import runpy
import struct


FLASH_VADDR = 0x02010000
CP_RAM_START = 0x2806EC00
CP_RAM_END = 0x2809F700
CP_FLASH_START = 0x00011000
CP_FLASH_END = 0x00176000
PAYLOAD_BYTES = 32
RECORD_BYTES = 34
ERASE_ALIGNMENT = 4096


def check(condition, message):
    if not condition:
        raise ValueError(message)


def validate_layout(elf, raw):
    check(elf[:7] == b"\x7fELF\x01\x01\x01", "Expected a 32-bit little-endian ELF")
    image_type, machine, _, entry, phoff = struct.unpack_from("<HHIII", elf, 16)
    check(image_type == 2 and machine == 40, "Expected an ARM executable")
    phsize, phcount = struct.unpack_from("<HH", elf, 42)
    check(phsize == 32 and phcount > 0, "Bad program-header table")
    check(len(raw) >= 80 * 4, "Binary is missing the 80-entry vector table")
    check(len(raw) <= 0x150000, "Binary exceeds the mapped CP flash size")

    vector_msp, reset = struct.unpack_from("<II", raw)
    check(vector_msp == CP_RAM_END, "Unexpected initial CP stack pointer")
    check(reset == entry and (entry & 1), "Reset vector and Thumb ELF entry disagree")
    main_vector = struct.unpack_from("<I", raw, 2 * 4)[0]
    for i, vector in enumerate(struct.unpack_from("<80I", raw)):
        if i < 2:
            continue
        if i in (8, 9, 10, 13):
            check(vector == 0, f"Reserved vector {i} is nonzero")
        else:
            check(vector & 1 and FLASH_VADDR <= vector < FLASH_VADDR + len(raw),
                  f"Vector {i} does not point to Thumb code in CP flash")
            check(vector == main_vector, f"Unexpected interrupt path at vector {i}")

    has_vectors = False
    ram_high = CP_RAM_START
    for i in range(phcount):
        segment = struct.unpack_from("<8I", elf, phoff + i * phsize)
        kind, offset, vaddr, paddr, filesz, memsz, _, _ = segment
        if kind != 1 or memsz == 0:
            continue
        if CP_RAM_START <= vaddr < CP_RAM_END:
            check(vaddr + memsz <= CP_RAM_END, "ELF segment overlaps reserved CP RAM")
            ram_high = max(ram_high, vaddr + memsz)
        else:
            check(FLASH_VADDR <= vaddr < FLASH_VADDR + len(raw),
                  "Unexpected ELF load address")
            check(vaddr + memsz <= FLASH_VADDR + len(raw),
                  "ELF load segment exceeds the CP binary")
        if filesz:
            start = paddr - FLASH_VADDR
            check(start >= 0 and start + filesz <= len(raw),
                  "ELF file bytes are outside the CP image")
            check(raw[start : start + filesz] == elf[offset : offset + filesz],
                  "Raw firmware does not match its ELF load segment")
            has_vectors |= start == 0 and vaddr == FLASH_VADDR

    check(has_vectors, "Missing vector-table load segment")
    check(ram_high > CP_RAM_START, "Expected initialized CP RAM and an idle stack")
    return entry, ram_high


def crc16(payload):
    """Independent check using the documented Beken CRC residue."""
    value = 0xFFFF
    for octet in payload:
        value ^= octet << 8
        for _ in range(8):
            top = value >> 15
            value = ((value << 1) & 0xFFFF) ^ (0x8005 if top else 0)
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("raw", type=Path)
    parser.add_argument("sdk_crc16", type=Path, help="SDK tools/env_tools/bk_py_libs/bk_crc/bk_crc16.py")
    parser.add_argument("output", type=Path, help="Only the CP application partition image")
    args = parser.parse_args()

    elf = args.elf.read_bytes()
    raw = args.raw.read_bytes()
    entry, ram_high = validate_layout(elf, raw)
    encoder = runpy.run_path(str(args.sdk_crc16))["bk_crc16"]()
    payload = encoder.crc16_data(raw)
    pad = b"\xff" * (-len(raw) % PAYLOAD_BYTES)
    padded = raw + pad
    check(len(payload) == len(padded) // PAYLOAD_BYTES * RECORD_BYTES,
          "Wrong 34/32 output length")
    for offset in range(0, len(payload), RECORD_BYTES):
        record = payload[offset : offset + RECORD_BYTES]
        source = offset // RECORD_BYTES * PAYLOAD_BYTES
        block = padded[source : source + PAYLOAD_BYTES]
        check(record[:PAYLOAD_BYTES] == block and
              record[PAYLOAD_BYTES:] == crc16(block).to_bytes(2, "big"),
              f"CRC verification failed on record {offset // RECORD_BYTES}")

    image = payload + b"\xff" * RECORD_BYTES  # SDK linear packager prefetch padding.
    end = CP_FLASH_START + len(image)
    erase_end = (end + ERASE_ALIGNMENT - 1) & ~(ERASE_ALIGNMENT - 1)
    check(erase_end <= CP_FLASH_END, "Sector erase would overlap the AP partition")
    args.output.write_bytes(image)
    print(json.dumps({
        "image": args.output.name,
        "sha256": hashlib.sha256(image).hexdigest(),
        "elf_entry": f"0x{entry:08x}",
        "cp_ram_loaded_end_exclusive": f"0x{ram_high:08x}",
        "raw_bytes": len(raw),
        "verified_crc_records": len(payload) // RECORD_BYTES,
        "download_bytes": len(image),
        "flash_start": f"0x{CP_FLASH_START:08x}",
        "flash_end_exclusive": f"0x{end:08x}",
        "erase_end_exclusive": f"0x{erase_end:08x}",
        "cp_partition_end_exclusive": f"0x{CP_FLASH_END:08x}",
    }, indent=2))


if __name__ == "__main__":
    main()

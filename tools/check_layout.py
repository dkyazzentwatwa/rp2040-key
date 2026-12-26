#!/usr/bin/env python3
"""Prove that the firmware image and the vault region can't overlap.

Usage: python3 -I tools/check_layout.py BUILD_DIR

Reads the linker map for the region limits, and every block of the .uf2 for
the addresses that flashing it really writes.
"""
import pathlib
import re
import struct
import sys

XIP = 0x10000000
FLASH_SIZE = 2 * 1024 * 1024
REGION_SIZE = 128 * 1024
RP2040_FAMILY = 0xE48BFF56


def symbol(text: str, name: str) -> int:
    m = re.search(rf"(0x[0-9a-f]+)\s+(?:PROVIDE \()?{name} = ", text)
    if not m:
        sys.exit(f"{name} not found in the map file")
    return int(m.group(1), 16)


def main() -> None:
    build = pathlib.Path(sys.argv[1])
    text = (build / "zerovault.ino.map").read_text(errors="replace")
    m = re.search(r"^FLASH\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)", text, re.M)
    flash_start, flash_len = int(m.group(1), 16), int(m.group(2), 16)
    fs_start, fs_end = symbol(text, "_FS_start"), symbol(text, "_FS_end")
    bss_end = symbol(text, "__bss_end__")

    uf2 = (build / "zerovault.ino.uf2").read_bytes()
    low, high, blocks = 1 << 32, 0, 0
    for i in range(0, len(uf2), 512):
        m0, m1, _, addr, size, _, _, family = struct.unpack_from("<8I", uf2, i)
        assert (m0, m1) == (0x0A324655, 0x9E5D5157), "not a UF2 block"
        assert family == RP2040_FAMILY, f"unexpected family {family:#x}"
        low, high, blocks = min(low, addr), max(high, addr + size), blocks + 1

    print(f"firmware may use  {flash_start:#x} - {flash_start + flash_len:#x}  (linker limit)")
    print(f".uf2 writes       {low:#x} - {high:#x}  ({high - low:,} bytes)")
    print(f"vault region      {fs_start:#x} - {fs_end:#x}")
    print(f"static RAM        {bss_end - 0x20000000:,} of 262,144 bytes")

    checks = {
        "vault region is 128 KiB": fs_end - fs_start == REGION_SIZE,
        "vault region is inside flash": XIP < fs_start < fs_end <= XIP + FLASH_SIZE - 4096,
        "linker limit is below the vault": flash_start + flash_len <= fs_start,
        "every .uf2 block is below the vault": XIP <= low and high <= fs_start,
    }
    for name, ok in checks.items():
        print(("ok    " if ok else "FAIL  ") + name)
    sys.exit(0 if all(checks.values()) else 1)


main()

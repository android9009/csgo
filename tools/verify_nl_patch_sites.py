#!/usr/bin/env python3
"""Offline check of the patch sites used by neverlose/nl_patches.cpp.

The DLL resolves every site through FindPattern and validates the surrounding
bytes before it writes anything. This script does the same walk over the
shipped image (neverlose/bins/nl.bin) so a rebuilt image cannot silently move a
site without the build noticing.

Image mapping: file_offset = virtual_address - 0x412A0000.
Run:  python tools/verify_nl_patch_sites.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

IMAGE_BASE = 0x412A0000
IMAGE = Path(__file__).resolve().parent.parent / "neverlose" / "bins" / "nl.bin"
WILD = 0xCC

# Signatures copied from neverlose/nl_patches.cpp (kWild marks a wildcard).
SIGNATURES = {
    "defensive gate": [
        0x80, 0x3D, WILD, WILD, WILD, WILD, 0x00,
        0x0F, 0x84, WILD, WILD, WILD, WILD,
        0x83, 0x3D, WILD, WILD, WILD, WILD, 0x00,
        0x0F, 0x8E, WILD, WILD, WILD, WILD, 0xB3, 0x01,
    ],
    "defensive depth": [
        0x4F, 0x3B, 0x3D, WILD, WILD, WILD, WILD,
        0x0F, 0x8F, WILD, WILD, WILD, WILD, 0x8B, 0x45,
    ],
    "defensive arm": [0xC6, 0x46, 0x1A, 0x01, 0xE9, WILD, WILD, WILD, WILD],
    "defensive clear": [
        0x8B, 0x46, 0x0C, 0xC6, 0x40, 0x1A, 0x00,
        0x8B, 0x46, 0x40, 0x8B, 0x40, 0x04,
        0x80, 0xBE, 0x86, 0x00, 0x00, 0x00, 0x00,
    ],
    "record ring": [
        0x89, 0x86, 0xB0, 0x00, 0x00, 0x00, 0xA1, WILD, WILD, WILD, WILD,
        0x89, 0x86, 0xAC, 0x00, 0x00, 0x00,
    ],
    "record select": [
        0xF6, 0x81, 0xB0, 0x00, 0x00, 0x00, 0x08,
        0xF3, 0x0F, 0x10, 0x0C, 0x24,
        0x0F, 0x85, WILD, WILD, WILD, WILD,
        0x8B, 0x04, 0x87,
        0x80, 0xB8, 0xA4, 0x00, 0x00, 0x00, 0x00,
    ],
    "entity index": [
        0x8D, 0x59, 0x08, 0x8B, 0x41, 0x08, 0x89, 0xD9, 0xFF, 0x50, 0x28,
        0x83, 0xF8, 0x41,
    ],
    "record fallback": [
        0x8B, 0x0D, WILD, WILD, WILD, WILD,
        0x8D, 0x87, 0xA4, 0x00, 0x00, 0x00,
        0xF3, 0x0F, 0x10, 0x87, 0x94, 0x00, 0x00, 0x00,
    ],
    "record_valid": [
        0x83, 0x79, 0x10, 0x02, 0x73, 0x03, 0x31, 0xC0, 0xC3, 0x56, 0x8B, 0x41, 0x0C,
    ],
    "record_expired": [
        0x56, 0xA1, WILD, WILD, WILD, WILD, 0x89, 0xC2, 0xC1, 0xEA, 0x1F, 0x01, 0xC2, 0xD1, 0xFA,
    ],
    "record return": [
        0xFF, 0x74, 0x24, WILD, 0xFF, 0x74, 0x24, WILD, 0xE8, WILD, WILD, WILD, WILD,
        0x89, 0xC6, 0x8B, 0x4C, 0x24, 0x0C, 0x31, 0xE1,
    ],
    "preserve valid": [0xA9, 0x08, 0x08, 0x00, 0x00, 0x75, 0x0F, 0x43],
    "break distance A": [
        0x49, 0x21, 0xD9, 0x8B, 0x0C, 0x88, 0xE8, WILD, WILD, WILD, WILD,
        0x84, 0xC0, 0x0F, 0x84,
    ],
    "break distance B": [
        0x48, 0x21, 0xD8, 0x8B, 0x0C, 0x81, 0xE8, WILD, WILD, WILD, WILD,
        0x84, 0xC0, 0x74,
    ],
}

# Resolved addresses the patch code derives its jump targets from.
EXPECTED = {
    "defensive gate": 0x4148EE55,
    "defensive depth": 0x4148EF1D,
    "defensive arm": 0x4148ED22,
    "defensive clear": 0x414A8498,
    "record ring": 0x4134EAC6,
    "record select": 0x4148F4E1,
    "entity index": 0x4148F19C,
    "record fallback": 0x4148F57C,
    "record_valid": 0x413FE710,
    "record_expired": 0x413F6D50,
    "record return": 0x4148F2A0,
    "preserve valid": 0x4148F52E,
    "break distance A": 0x4148F43B,
    "break distance B": 0x4148F7A5,
}

# Bytes each site must start with, i.e. what nl_patches.cpp writes over.
EXPECTED_PATCH_LENGTH = {
    "record select": 39,
    "entity index": 5,
    "record fallback": 6,
    "defensive depth": 13,
    "defensive arm": 9,
    "defensive clear": 7,
    "break distance A": 5,
    "break distance B": 5,
}


# Sites whose patch does not start at the signature address.
PATCH_SITE = {
    "entity index": EXPECTED["entity index"] + 11,      # cmp eax,41h / jb
    "break distance A": EXPECTED["break distance A"] + 6,  # the call itself
    "break distance B": EXPECTED["break distance B"] + 6,
}


def to_regex(signature: list[int]) -> re.Pattern[bytes]:
    pattern = b""
    for byte in signature:
        pattern += b"." if byte == WILD else re.escape(bytes([byte]))
    return re.compile(pattern, re.S)


def main() -> int:
    if not IMAGE.is_file():
        print(f"missing image: {IMAGE}")
        return 1

    image = IMAGE.read_bytes()
    failures: list[str] = []

    print(f"image {IMAGE.name}: {len(image):#x} bytes, base {IMAGE_BASE:#x}")

    for name, signature in SIGNATURES.items():
        hits = [match.start() + IMAGE_BASE for match in to_regex(signature).finditer(image)]
        where = ", ".join(f"{hit:#010x}" for hit in hits) or "none"

        if len(hits) != 1:
            failures.append(f"{name}: expected exactly one hit, found {len(hits)} ({where})")
            print(f"  {name:16s} FAIL  {len(hits)} hit(s): {where}")
            continue

        expected = EXPECTED[name]
        status = "ok" if hits[0] == expected else "MOVED"
        if hits[0] != expected:
            failures.append(f"{name}: at {hits[0]:#010x}, expected {expected:#010x}")
        print(f"  {name:16s} {status:5s} {hits[0]:#010x}")

    # jump targets the stub builders compute from the raw sites
    eix_site = EXPECTED["entity index"] + 11
    if eix_site != 0x4148F1A7:
        failures.append(f"entity index patch site: {eix_site:#010x}, expected 0x4148f1a7")
    ret_addr = EXPECTED["record return"] + 15
    if ret_addr != 0x4148F2AF:
        failures.append(f"record return site: {ret_addr:#010x}, expected 0x4148f2af")

    # defensive threshold global read from the depth block's disp32
    # dec edi / cmp edi,[disp32] / jg rel32 - the absolute operand is three
    # bytes into the block, not two
    depth_off = EXPECTED["defensive depth"] - IMAGE_BASE
    threshold = int.from_bytes(image[depth_off + 3:depth_off + 7], "little")
    if threshold != 0x4250527C:
        failures.append(f"defensive threshold global: {threshold:#010x}, expected 0x4250527c")
    else:
        print(f"  {'threshold global':16s} ok    {threshold:#010x}")

    # fallback global
    fallback_off = EXPECTED["record fallback"] - IMAGE_BASE
    fallback_global = int.from_bytes(image[fallback_off + 2:fallback_off + 6], "little")
    if fallback_global != 0x424B004C:
        failures.append(f"fallback global: {fallback_global:#010x}, expected 0x424b004c")

    preserve_off = EXPECTED["preserve valid"] - IMAGE_BASE
    if image[preserve_off + 6:preserve_off + 8] != b"\x0f\x43":
        failures.append(
            f"preserve valid: byte pair at +6 is {image[preserve_off + 6:preserve_off + 8].hex()}, expected 0f43")
    else:
        print(f"  {'preserve valid':16s} ok    jne +0F at +6")

    for name in ("break distance A", "break distance B"):
        off = EXPECTED[name] - IMAGE_BASE + 6
        if image[off] != 0xE8:
            failures.append(f"{name}: call opcode at +6 is {image[off]:#04x}, expected 0xe8")
        else:
            print(f"  {name:16s} ok    call at +6")

    # optional: every patched site must start on instruction boundaries of the
    # exact length the patch expects
    try:
        import capstone  # type: ignore
    except ImportError:
        print("  capstone not installed, skipping the instruction boundary check")
    else:
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        for name, length in EXPECTED_PATCH_LENGTH.items():
            address = PATCH_SITE.get(name, EXPECTED[name])
            offset = address - IMAGE_BASE
            covered = 0
            for insn in md.disasm(image[offset:offset + length + 16], address):
                if covered >= length:
                    break
                covered += insn.size
            if covered != length:
                failures.append(
                    f"{name}: {length} byte patch spans {covered} bytes of instructions")
                print(f"  {name:16s} BAD   patch length does not match instruction flow")
            else:
                print(f"  {name:16s} ok    {length} bytes of whole instructions")

    print()
    if failures:
        for failure in failures:
            print(f"FAILED: {failure}")
        return 1
    print("all patch sites verified")
    return 0


if __name__ == "__main__":
    sys.exit(main())

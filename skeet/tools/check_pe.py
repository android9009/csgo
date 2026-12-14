#!/usr/bin/env python3
"""Verify the Windows x86 DLL produced by build-linux.sh.

The image header alone does not prove that the linked artifact is the client
DLL: a host executable, a PE32+ image, or a DLL without the startup interface
all link successfully. This tool checks the PE32/i386 machine type and resolves
the exported entry points through the export directory.
"""
import argparse
import struct
from pathlib import Path

REQUIRED_EXPORTS = ("SkeetGetStatus", "SkeetCopyStartupError")


def section_table(data, pe):
    count = struct.unpack_from("<H", data, pe + 6)[0]
    optional_size = struct.unpack_from("<H", data, pe + 20)[0]
    start = pe + 24 + optional_size
    return [struct.unpack_from("<8sIIII", data, start + 40 * index) for index in range(count)]


def rva_to_offset(data, sections, rva):
    for name, virtual_size, virtual_address, raw_size, raw_offset in sections:
        if virtual_address <= rva < virtual_address + max(virtual_size, raw_size):
            offset = raw_offset + rva - virtual_address
            if 0 <= offset < len(data):
                return offset
    return None


def exports(data, pe):
    sections = section_table(data, pe)
    directory_rva = struct.unpack_from("<I", data, pe + 24 + 96)[0]
    directory = rva_to_offset(data, sections, directory_rva) if directory_rva else None
    if directory is None or directory + 0x28 > len(data):
        return []
    functions_rva, names_rva, ordinals_rva = struct.unpack_from("<III", data, directory + 0x1C)
    count = struct.unpack_from("<I", data, directory + 0x18)[0]
    names_offset = rva_to_offset(data, sections, names_rva)
    if names_offset is None or names_offset + 4 * count > len(data):
        return []
    result = []
    for index in range(count):
        name_offset = rva_to_offset(data, sections, struct.unpack_from(
            "<I", data, names_offset + 4 * index)[0])
        if name_offset is None:
            continue
        end = data.find(b"\0", name_offset)
        if end < 0:
            continue
        result.append(data[name_offset:end].decode("ascii", "replace"))
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dll", type=Path)
    args = parser.parse_args()
    data = args.dll.read_bytes()
    if data[:2] != b"MZ" or len(data) < 64:
        parser.error(f"{args.dll}: not a PE image")
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if pe + 26 > len(data) or data[pe:pe + 4] != b"PE\0\0":
        parser.error(f"{args.dll}: invalid PE header")
    machine, count = struct.unpack_from("<HH", data, pe + 4)
    optional_size = struct.unpack_from("<H", data, pe + 20)[0]
    if pe + 24 + optional_size + count * 40 > len(data):
        parser.error(f"{args.dll}: truncated section table")
    if machine != 0x14C:
        parser.error(f"{args.dll}: machine {machine:#06x} is not i386 (0x14c)")
    magic = struct.unpack_from("<H", data, pe + 24)[0]
    if magic != 0x10B:
        parser.error(f"{args.dll}: optional header magic {magic:#06x} is not PE32 (0x10b)")
    available = set(exports(data, pe))
    missing = [name for name in REQUIRED_EXPORTS if name not in available]
    if missing:
        parser.error(f"{args.dll}: missing exports: {', '.join(missing)}")
    print(f"OK  PE32 i386 DLL, {len(data):,} bytes, exports: {', '.join(REQUIRED_EXPORTS)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

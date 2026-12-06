#!/usr/bin/env python3
"""Анализатор PE/дампа для реверса лагрекора и мультипойнтов.

Работает и с файлом с диска, и с дампом образа из памяти: для дампа достаточно
указать `--image-base`, потому что в памяти секции лежат по виртуальным адресам,
а не по файловым смещениям.

Что умеет:

  sections            секции и их границы
  strings             строки (ascii + utf-16) с адресами, с фильтром по словам
  xref                кто ссылается на строку (push imm32 / mov reg, imm32) и
                      что вокруг — с дизассемблером
  scan                поиск байтовой сигнатуры с wildcard'ами
  func                дизассемблирование участка вокруг адреса

Примеры:

  python3 tools/nl_analyze.py dist/skeet.dll sections
  python3 tools/nl_analyze.py dist/skeet.dll strings --grep lag,maxunlag,backtrack
  python3 tools/nl_analyze.py dist/skeet.dll xref "sv_maxunlag"
  python3 tools/nl_analyze.py dump.bin --image-base 0x10000000 scan "48 8B 05 ?? ?? ?? ??"
"""

from __future__ import annotations

import argparse
import re
import struct
import sys
from typing import Iterable, Iterator

try:
    import pefile
except ImportError:  # pragma: no cover
    print("нужен pefile: pip install pefile capstone", file=sys.stderr)
    raise

try:
    import capstone
except ImportError:  # pragma: no cover
    capstone = None


ASCII_MIN = 4


def load(path: str, image_base: int | None) -> tuple[pefile.PE, bytearray]:
    data = bytearray(open(path, "rb").read())
    pe = pefile.PE(data=bytes(data), fast_load=True)
    if image_base is not None:
        pe.OPTIONAL_HEADER.ImageBase = image_base
    return pe, data


def virtual_size(pe: pefile.PE) -> int:
    end = 0
    for section in pe.sections:
        end = max(end, section.VirtualAddress + max(section.Misc_VirtualSize, section.SizeOfRawData))
    return end


def read_virtual(pe: pefile.PE, data: bytearray, address: int, size: int) -> bytes | None:
    """Читает size байт по виртуальному адресу из файла или из дампа образа."""
    image_base = pe.OPTIONAL_HEADER.ImageBase
    rva = address - image_base
    if rva < 0:
        return None
    for section in pe.sections:
        span = max(section.Misc_VirtualSize, section.SizeOfRawData)
        if section.VirtualAddress <= rva < section.VirtualAddress + span:
            offset = rva - section.VirtualAddress
            if offset + size <= section.SizeOfRawData:
                start = section.PointerToRawData + offset
                return bytes(data[start:start + size])
            # Дамп образа: секция лежит как есть, по виртуальному смещению.
            start = offset
            if start + size <= len(data):
                return bytes(data[start:start + size])
            return None
    return None


def iter_strings(pe: pefile.PE, data: bytearray, minimum: int = ASCII_MIN) -> Iterator[tuple[int, str]]:
    image_base = pe.OPTIONAL_HEADER.ImageBase
    for section in pe.sections:
        raw = data[section.PointerToRawData:section.PointerToRawData + section.SizeOfRawData]
        if not raw:
            continue
        base = image_base + section.VirtualAddress
        for match in re.finditer(rb"[\x20-\x7e]{%d,}" % minimum, raw):
            text = match.group().decode("latin-1")
            yield base + match.start(), text
        for match in re.finditer(rb"(?:[\x20-\x7e]\x00){%d,}" % minimum, raw):
            text = match.group().decode("utf-16-le", "ignore")
            yield base + match.start(), text


def find_string(pe: pefile.PE, data: bytearray, needle: str) -> list[tuple[int, str]]:
    hits = []
    lowered = needle.lower()
    for address, text in iter_strings(pe, data):
        if lowered in text.lower():
            hits.append((address, text))
    return hits


def xrefs_to(pe: pefile.PE, data: bytearray, address: int) -> list[tuple[int, str]]:
    """Ищет абсолютные ссылки на адрес: push imm32 и mov reg, imm32."""
    image_base = pe.OPTIONAL_HEADER.ImageBase
    target = struct.pack("<I", address & 0xFFFFFFFF)
    out = []
    for section in pe.sections:
        raw = data[section.PointerToRawData:section.PointerToRawData + section.SizeOfRawData]
        if not raw:
            continue
        start = 0
        while True:
            index = raw.find(target, start)
            if index < 0:
                break
            start = index + 1
            prefix = raw[max(0, index - 1):index]
            kind = "unknown"
            if prefix and prefix[0] in (0x68,):
                kind = "push imm32"
            elif index >= 1 and raw[index - 1] in (0xB8, 0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF):
                kind = "mov reg, imm32"
            elif prefix and prefix[0] == 0xC7:
                kind = "mov [mem], imm32"
            out.append((image_base + section.VirtualAddress + index - 1, kind))
    return out


def disassemble(pe: pefile.PE, data: bytearray, address: int, count: int = 40) -> str:
    if capstone is None:
        return "(capstone не установлен)"
    code = read_virtual(pe, data, address, count * 8)
    if not code:
        return "(не читается)"
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    lines = []
    for insn in md.disasm(code, address):
        lines.append(f"  {insn.address:08X}  {insn.bytes.hex():<20} {insn.mnemonic} {insn.op_str}")
        if len(lines) >= count:
            break
    return "\n".join(lines)


def parse_signature(text: str) -> bytes | list[int | None]:
    out: list[int | None] = []
    for token in text.split():
        if token in ("?", "??", "**"):
            out.append(None)
        else:
            out.append(int(token, 16))
    return out


def scan_signature(pe: pefile.PE, data: bytearray, pattern: list[int | None]) -> list[int]:
    image_base = pe.OPTIONAL_HEADER.ImageBase
    needle = bytes(b if b is not None else 0 for b in pattern)
    mask = [b is not None for b in pattern]
    results = []
    for section in pe.sections:
        raw = data[section.PointerToRawData:section.PointerToRawData + section.SizeOfRawData]
        if not raw:
            continue
        start = 0
        while True:
            index = raw.find(needle, start)
            if index < 0:
                break
            start = index + 1
            # проверяем wildcard-позиции отдельно
            if all(not mask[i] or raw[index + i] == needle[i] for i in range(len(needle))):
                results.append(image_base + section.VirtualAddress + index)
            if len(results) >= 32:
                return results
    return results


def cmd_sections(pe: pefile.PE) -> None:
    print(f"ImageBase 0x{pe.OPTIONAL_HEADER.ImageBase:08X}, размер образа 0x{virtual_size(pe):X}")
    print(f"{'имя':<10}{'VA':>12}{'virt':>12}{'raw':>12}{'файл':>12}  права")
    for section in pe.sections:
        name = section.Name.rstrip(b"\x00").decode("latin-1")
        flags = section.Characteristics
        rights = "".join([
            "R" if flags & 0x40000000 else "-",
            "W" if flags & 0x80000000 else "-",
            "X" if flags & 0x20000000 else "-",
        ])
        print(f"{name:<10}0x{section.VirtualAddress:>10X}0x{section.Misc_VirtualSize:>10X}"
              f"0x{section.PointerToRawData:>10X}0x{section.SizeOfRawData:>10X}  {rights}")


def cmd_strings(pe: pefile.PE, data: bytearray, grep: str | None, limit: int) -> None:
    keywords = [k.strip().lower() for k in grep.split(",")] if grep else []
    shown = 0
    for address, text in iter_strings(pe, data):
        if keywords and not any(k in text.lower() for k in keywords):
            continue
        print(f"{address:08X}  {text}")
        shown += 1
        if limit and shown >= limit:
            break


def cmd_xref(pe: pefile.PE, data: bytearray, needle: str, context: int) -> None:
    hits = find_string(pe, data, needle)
    if not hits:
        print(f"строка «{needle}» не найдена")
        return
    for address, text in hits[:8]:
        print(f"\nстрока {address:08X}: {text!r}")
        refs = xrefs_to(pe, data, address)
        if not refs:
            print("  ссылок в коде не нашёл (может быть через таблицу/относительно)")
            continue
        for ref_address, kind in refs[:8]:
            print(f"  ссылка {ref_address:08X} ({kind})")
            print(disassemble(pe, data, ref_address - 24, context))


def cmd_scan(pe: pefile.PE, data: bytearray, signature: str) -> None:
    pattern = parse_signature(signature)
    hits = scan_signature(pe, data, pattern)
    base = pe.OPTIONAL_HEADER.ImageBase
    print(f"совпадений: {len(hits)}")
    for hit in hits:
        print(f"  {hit:08X}  (модуль+{hit - base:X})")


def cmd_func(pe: pefile.PE, data: bytearray, address: str, count: int) -> None:
    target = int(address, 16)
    print(disassemble(pe, data, target, count))


def main(argv: Iterable[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("path", help="PE-файл или дамп образа")
    parser.add_argument("--image-base", type=lambda v: int(v, 0), default=None,
                        help="база образа для дампа, например 0x10000000")
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("sections")

    strings = sub.add_parser("strings")
    strings.add_argument("--grep", default=None, help="слова через запятую")
    strings.add_argument("--limit", type=int, default=200)

    xref = sub.add_parser("xref")
    xref.add_argument("needle")
    xref.add_argument("--context", type=int, default=30)

    scan = sub.add_parser("scan")
    scan.add_argument("signature")

    func = sub.add_parser("func")
    func.add_argument("address")
    func.add_argument("--count", type=int, default=60)

    args = parser.parse_args(list(argv))
    pe, data = load(args.path, args.image_base)

    if args.command == "sections":
        cmd_sections(pe)
    elif args.command == "strings":
        cmd_strings(pe, data, args.grep, args.limit)
    elif args.command == "xref":
        cmd_xref(pe, data, args.needle, args.context)
    elif args.command == "scan":
        cmd_scan(pe, data, args.signature)
    elif args.command == "func":
        cmd_func(pe, data, args.address, args.count)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))

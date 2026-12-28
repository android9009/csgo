#!/usr/bin/env python3
"""Small reverse-engineering toolkit for neverlose/bins/nl.bin.

The dump is a raw 32-bit image mapped at 0x412A0000 (it is not a PE: e_lfanew is
zero), so every address in here is `file_offset = va - BASE`.

    nl_re.py strings [--min N] [--grep RE]
    nl_re.py find PATTERN              # hex bytes, "??" wildcards
    nl_re.py dis VA [--count N]        # disassemble, x86 32-bit
    nl_re.py xref VA [--limit N]       # code/data references to an absolute VA
    nl_re.py hash TEXT...              # djb2, the menu's child hash
    nl_re.py around VA [--before N] [--after N]
    nl_re.py callers VA                # `call rel32` sites that land on VA
    nl_re.py jumpers VA                # `jmp rel32` / `jmp rel8` sites that land on VA
"""

import argparse
import re
import struct
import sys

BASE = 0x412A0000
IMAGE = "neverlose/bins/nl.bin"

_cache = {}


def image():
    if "data" not in _cache:
        with open(IMAGE, "rb") as handle:
            _cache["data"] = handle.read()
    return _cache["data"]


def va_of(offset):
    return BASE + offset


def off_of(va):
    return va - BASE


def djb2(text):
    value = 5381
    for byte in text.encode():
        value = (value * 33 + byte) & 0xFFFFFFFF
    return value


def compile_pattern(pattern):
    tokens = pattern.split()
    regex = bytearray()
    for token in tokens:
        if token in ("??", "?", "**"):
            regex += b"."
        else:
            assert len(token) == 2, f"bad token {token!r}"
            regex += re.escape(bytes([int(token, 16)]))
    return re.compile(bytes(regex), re.S)


def scan(pattern, limit=0):
    hits = []
    for match in compile_pattern(pattern).finditer(image()):
        hits.append(va_of(match.start()))
        if limit and len(hits) >= limit:
            break
    return hits


def strings(min_length=6):
    data = image()
    for match in re.finditer(rb"[\x20-\x7e]{%d,}" % min_length, data):
        yield va_of(match.start()), match.group().decode("ascii", "replace")


def disassemble(va, count=40):
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32

    engine = Cs(CS_ARCH_X86, CS_MODE_32)
    engine.detail = False
    code = image()[off_of(va): off_of(va) + count * 16]
    out = []
    for index, instruction in enumerate(engine.disasm(code, va)):
        if index >= count:
            break
        out.append(instruction)
    return out


def u32(va):
    return struct.unpack_from("<I", image(), off_of(va))[0]


def xrefs(target, limit=0):
    """Any 4-byte little-endian occurrence of `target` (imm32 / disp32)."""
    needle = struct.pack("<I", target & 0xFFFFFFFF)
    hits = []
    start = 0
    data = image()
    while True:
        found = data.find(needle, start)
        if found < 0:
            break
        hits.append(va_of(found))
        start = found + 1
        if limit and len(hits) >= limit:
            break
    return hits


def callers(target, limit=0):
    """Every `call rel32` in the image whose destination is `target`."""
    data = image()
    needle = bytes([0xE8])
    hits = []
    start = 0
    while True:
        found = data.find(needle, start)
        if found < 0:
            break
        start = found + 1
        if found + 5 > len(data):
            break
        rel = struct.unpack_from("<i", data, found + 1)[0]
        destination = BASE + found + 5 + rel
        if destination == target:
            hits.append(va_of(found))
            if limit and len(hits) >= limit:
                break
    return hits


def jumpers(target, limit=0):
    """`jmp rel32` (E9) and short `jmp rel8` (EB) whose destination is `target`."""
    data = image()
    hits = []
    for opcode, size in ((0xE9, 5), (0xEB, 2)):
        start = 0
        needle = bytes([opcode])
        while True:
            found = data.find(needle, start)
            if found < 0:
                break
            start = found + 1
            if found + size > len(data):
                break
            rel = (struct.unpack_from("<i", data, found + 1)[0] if size == 5
                   else struct.unpack_from("<b", data, found + 1)[0])
            if BASE + found + size + rel == target:
                hits.append(va_of(found))
                if limit and len(hits) >= limit:
                    return hits
    return hits


def main(argv):
    parser = argparse.ArgumentParser()
    parser.add_argument("command")
    parser.add_argument("argument", nargs="*")
    parser.add_argument("--min", type=int, default=6)
    parser.add_argument("--grep", default=None)
    parser.add_argument("--count", type=int, default=40)
    parser.add_argument("--limit", type=int, default=0)
    parser.add_argument("--before", type=int, default=16)
    parser.add_argument("--after", type=int, default=16)
    args = parser.parse_args(argv)
    args.argument = args.argument[0] if len(args.argument) == 1 else args.argument

    if args.command == "strings":
        matcher = re.compile(args.grep, re.I) if args.grep else None
        for va, text in strings(args.min):
            if matcher is None or matcher.search(text):
                print(f"{va:#010x}  {text}")
        return 0

    if args.command == "find":
        hits = scan(args.argument, args.limit)
        for va in hits:
            print(f"{va:#010x}")
        print(f"-- {len(hits)} hit(s)")
        return 0

    if args.command == "dis":
        for instruction in disassemble(int(args.argument, 0), args.count):
            print(f"{instruction.address:#010x}  {instruction.mnemonic:<8} {instruction.op_str}")
        return 0

    if args.command == "xref":
        target = int(args.argument, 0)
        hits = xrefs(target, args.limit)
        for va in hits:
            print(f"{va:#010x}")
        print(f"-- {len(hits)} reference(s)")
        return 0

    if args.command in ("callers", "jumpers"):
        target = int(args.argument, 0)
        hits = callers(target, args.limit) if args.command == "callers" else jumpers(target, args.limit)
        for va in hits:
            print(f"{va:#010x}")
        print(f"-- {len(hits)} {args.command[:-1]}(s) to {target:#x}")
        return 0

    if args.command == "hash":
        for text in (args.argument if isinstance(args.argument, list) else [args.argument]):
            print(f"{djb2(text):#010x}  {text}")
        return 0

    if args.command == "around":
        va = int(args.argument, 0)
        start = va - args.before
        for instruction in disassemble(start, args.before + args.after):
            marker = "->" if instruction.address == va else "  "
            print(f"{marker}{instruction.address:#010x}  {instruction.mnemonic:<8} {instruction.op_str}")
        return 0

    parser.error(f"unknown command {args.command!r}")
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

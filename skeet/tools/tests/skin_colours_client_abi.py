"""Audit the two supplied signatures against an x86 client PE (pass its path)."""
import struct
import sys
from pathlib import Path
b = Path(sys.argv[1]).read_bytes()
u16 = lambda p: struct.unpack_from('<H', b, p)[0]
u32 = lambda p: struct.unpack_from('<I', b, p)[0]
pe = u32(0x3c)
assert b[:2] == b'MZ' and b[pe:pe+4] == b'PE\0\0' and u16(pe+4) == 0x14c
section_base = pe + 24 + u16(pe+20)
sections = []
for n in range(u16(pe+6)):
    p = section_base + 40*n
    size, rva, raw_size, raw = struct.unpack_from('<IIII', b, p+8)
    if u32(p+36) & 0x20000000:
        sections.append((rva, raw, min(raw_size, size)))
patterns = [(0xa1, None, None, None, None, 0x85, 0xc0, 0x75, 0x53),
            (0xe8, None, None, None, None, 0x8b, 0xf0, 0x8b, 0x4e, 0x7c)]
for pattern in patterns:
    matches = []
    for rva, raw, size in sections:
        for i in range(raw, raw+size-len(pattern)+1):
            if b[i] == pattern[0] and all(x is None or b[i+j] == x for j,x in enumerate(pattern)):
                matches.append(rva+i-raw)
    assert len(matches) == 1, matches
    print('unique signature:', hex(matches[0]))

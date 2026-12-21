#!/usr/bin/env python3
"""Check the exact native constructor and visibility anchors used to hide the tab."""
import hashlib
import struct
from pathlib import Path

p = Path(__file__).resolve().parents[1] / 'neverlose' / 'bins' / 'nl.bin'
b = p.read_bytes()
base = 0x412A0000
assert hashlib.sha256(b).hexdigest() == '682ce73b371349f87da6fd9365f8550e240dcdb97951e80445e70286275ad96e'
def read(addr, n):
    return b[addr - base:addr - base + n]
assert read(0x412E57EE, 6) == bytes.fromhex('8d 88 70 7d 01 00')
assert read(0x412E5808, 5) == bytes.fromhex('68 5f c2 23 7e')
assert read(0x412E5815, 10) == bytes.fromhex('c7 80 70 7d 01 00 54 bc 05 42')
assert struct.unpack('<I', read(0x4205BC54 + 0x24, 4))[0] == 0x41BB9E90
assert struct.unpack('<I', read(0x4205BC54 + 0x28, 4))[0] == 0x412F7E40
assert read(0x412F7E40, 5) == bytes.fromhex('0f b6 41 08 c3')
assert read(0x41BB9E94, 7) == bytes.fromhex('8b 01 ff 50 28 84 c0')
print('Legitbot constructor, vtable and visibility anchors match')

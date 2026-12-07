#!/usr/bin/env python3
"""Offline checks against the user-supplied legacy client (not distributed)."""
import struct
import sys

if len(sys.argv) != 2:
    raise SystemExit('usage: skin_decal_client_abi.py /path/to/client.dll')
data = open(sys.argv[1], 'rb').read()
u16 = lambda p: struct.unpack_from('<H', data, p)[0]
u32 = lambda p: struct.unpack_from('<I', data, p)[0]
nt = u32(0x3c)
assert data[:2] == b'MZ' and data[nt:nt+4] == b'PE\0\0'
assert u16(nt+4) == 0x14c and u32(nt+8) == 0x65272025
assert u32(nt+0x50) == 0x5509000 and u32(nt+0x58) == 0xfa635f
base = u32(nt+0x34)
section = nt + 24 + u16(nt+20)
sections = []
for i in range(u16(nt+6)):
    p = section + 40*i
    sections.append((u32(p+12), u32(p+16), u32(p+20)))
def raw(rva):
    for va, size, pointer in sections:
        if va <= rva < va+size:
            return pointer + rva-va
    raise ValueError(hex(rva))
def dword(rva): return u32(raw(rva))
table=0xcba0b4
assert dword(table-4) == base+0xd7dc68
assert dword(table+16) == base+0x6e28b0
assert dword(table+20) == base+0x6e29a0
assert data[raw(0x6e28b0):raw(0x6e28b0)+6] == b'\x55\x8b\xec\x83\xe4\xf8'
assert data[raw(0x6e2995):raw(0x6e2995)+3] == b'\xc2\x0c\x00'
assert data[raw(0x6e2a49):raw(0x6e2a49)+3] == b'\xc2\x0c\x00'
assert data[raw(0x7158b4):raw(0x7158b4)+7] == b'\x0f\xb7\x8b\xea\x01\x00\x00'
assert data[raw(0x3d786f):raw(0x3d786f)+7] == b'\xc7\x45\xf0\xc4\x19\x01\x00'
assert data[raw(0x3e0cb3):raw(0x3e0cb3)+6] == b'\x8d\xb3\xc4\x19\x01\x00'
# Receive setup pushes a 64-element, 4-byte m_hMyWeapons array.
assert data[raw(0x1e253f):raw(0x1e2545)] == b'\x60\x78\xb9\x10\x6a\x40'
# A client routine receives a player secondary interface at player+0xC.
# It compares the five actual patch indices starting at player+0x119C4
# with cached values and calls the cosmetic rebuild when they change.
assert data[raw(0x3e2570):raw(0x3e2576)] == b'\x8b\x47\xf8\x8d\x4f\xf8'
assert data[raw(0x3e2587):raw(0x3e258d)] == b'\x8b\x87\xb8\x19\x01\x00'
assert data[raw(0x3e2691):raw(0x3e269c)] == b'\x51\x6a\x26\x8d\x4f\xf4\xe8\x04\xe6\xff\xff'
print('Legacy client sticker vtable and player patch array: ABI checks OK')

#!/usr/bin/env python3
"""Offline regression check against the user's original, unrelocated DLLs."""
import struct
import sys
from pathlib import Path

def u16(d, p): return struct.unpack_from('<H', d, p)[0]
def u32(d, p): return struct.unpack_from('<I', d, p)[0]
def check(path, timestamp, image_size, checksum):
    d = Path(path).read_bytes()
    assert d[:2] == b'MZ'
    e = u32(d, 0x3c)
    assert e == 0x150 and d[e:e+4] == b'PE\0\0'
    assert u16(d, e+4) == 0x14c and u16(d, e+24) == 0x10b
    assert (u32(d, e+8), u32(d, e+24+56), u32(d, e+24+64)) == (timestamp, image_size, checksum)
    sections, optional = u16(d, e+6), u16(d, e+20)
    table = e + 24 + optional
    def at(rva, size):
        for i in range(sections):
            h = table + i*40
            vs, va, raw_size, raw = struct.unpack_from('<IIII', d, h+8)
            if va <= rva and rva + size <= va + min(vs, raw_size):
                return d[raw + rva - va:raw + rva - va + size]
        raise ValueError('RVA not file-backed: ' + hex(rva))
    return at, u32(d, e+24+28)

if len(sys.argv) != 3:
    raise SystemExit('usage: check_profiles.py engine.dll client.dll')
engine, eb = check(sys.argv[1], 0x64ee7e86, 0x39c0000, 0x64174e)
client, cb = check(sys.argv[2], 0x65272025, 0x5509000, 0xfa635f)
assert engine(0xe20f0, 14) == b'\x57\x8b\x3d' + struct.pack('<I', eb+0x59f19c) + b'\x83\xbf\x08\x01\x00\x00\x06'
assert client(0x5abfa0, 8) == b'\x55\x8b\xec\xa1' + struct.pack('<I', cb+0x5264784)
assert client(0x5abfc5, 7) == b'\xc7\x45\xf4' + struct.pack('<I', cb+0xc242ac)
assert client(0xc242ac, 27) == b'CSGO_GAME_UI_STATE_MAINMENU'
assert client(0x4e943e, 6) == b'\x89\x3d' + struct.pack('<I', cb+0x53454c8)
assert client(0x4e93fe, 6) == b'\xc7\x07' + struct.pack('<I', cb+0xc4b888)
assert client(0x4e97aa, 4) == b'\xc6\x47\x38\x01'
print('engine/client fingerprints and menu-state references match')

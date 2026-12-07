#!/usr/bin/env python3
"""Offline ABI regression for the supplied October 2023 client PE (unrelocated)."""
import hashlib
import struct
import sys
from pathlib import Path

if len(sys.argv) != 2:
    raise SystemExit('usage: viewmodel_client_abi.py client.dll')
d = Path(sys.argv[1]).read_bytes()
assert hashlib.sha256(d).hexdigest() == '183d42fac8a4ecc24dc02edf5f09122f37fe9e7533ca093a867718b25cfdeb03'
base = 0x10000000
def text(rva, n): return d[rva - 0xc00:rva - 0xc00 + n]
def rdata_u32(rva): return struct.unpack_from('<I', d, rva - 0x1600)[0]
# Primary MSVC RTTI COL and predicted model's slot 250.
assert rdata_u32(0xbe09f0) == base + 0xd5a9e0
assert rdata_u32(0xd5a9e4) == 0
assert rdata_u32(0xd5a9ec) == base + 0xe22298
assert rdata_u32(0xbe09f4 + 250 * 4) == base + 0x3420e0
assert text(0x3420e0, 4) == bytes.fromhex('55 8b ec a1')
assert text(0x1b7f80, 8) == bytes.fromhex('55 8b ec 83 ec 58 56 57')
# thiscall forwards the three stack arguments then calls the base method.
assert text(0x3420fc, 11) == bytes.fromhex('ff 75 10 8b cf ff 75 0c ff 75 08')
assert text(0x342107, 1) == b'\xe8'
rel = struct.unpack('<i', text(0x342108, 4))[0]
assert 0x34210c + rel == 0x1b7f80
print('October predicted viewmodel slot 250 and forwarding ABI verified')

# Primary ClientModeCSNormal table, the non-hooked FOV virtual and size.
assert rdata_u32(0xc0497c) == base + 0xd61d9c
assert rdata_u32(0xc04980 + 35 * 4) == base + 0x278bd0
assert text(0x278bd0, 6) == bytes.fromhex('55 8b ec 8b 4d 04')
assert all(base + 0x1000 <= rdata_u32(0xc04980 + i*4) < base + 0xb39409 for i in range(59))
assert not (base + 0x1000 <= rdata_u32(0xc04980 + 59*4) < base + 0xb39409)
print('October ClientMode GetViewModelFOV slot 35 and 59-entry table verified')

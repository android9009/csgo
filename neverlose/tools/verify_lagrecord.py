#!/usr/bin/env python3
"""Check raw x86 anchors, without executing or changing the image."""
import hashlib
import struct
from pathlib import Path

IMAGE = Path(__file__).resolve().parents[1] / 'neverlose' / 'bins' / 'nl.bin'
BASE = 0x412A0000
EXPECTED_SHA256 = '682ce73b371349f87da6fd9365f8550e240dcdb97951e80445e70286275ad96e'
CHECKS = {
    'selector prologue': (0x4148F180, '55 53 57 56 83 ec 10 8b 4c 24 24'),
    'selector ring walk': (0x4148F362, '8b 45 00 8b 5d 0c 8b 10 31 f6'),
    'record pointer and flag': (0x4148F3FC, '8b 42 04 8b 4a 08 49 21 d9 8b 04 88 80 b8 a4 00 00 00 00'),
    'candidate comparison': (0x4148F4B9, '0f 2e c8 76 69 89 c6 0f 28 c8'),
    'selector branch block': (0x4148F4E1, 'f6 81 b0 00 00 00 08 f3 0f 10 0c 24 0f 85 93 02 00 00 8b 04 87 80 b8 a4 00 00 00 00 8b 7c 24 08 75 24 e9 da 02 00 00'),
    'loop and break flags': (0x4148F527, '0f b7 80 b0 00 00 00 a9 08 08 00 00 75 0f 43 8b 47 10 03 47 0c 39 c3 0f 85 3c fe ff ff'),
    'ring predicate': (0x413FE710, '83 79 10 02 73 03 31 c0 c3 56 8b 41 0c 8b 51 04 8b 71 08 4e 21 c6 8b 14 b2'),
    'record predicate': (0x413F6D50, '56 a1 24 dc 23 42 89 c2 c1 ea 1f 01 c2 d1 fa 8b 41 40'),
}
CALLS = {
    0x4149789F: 0x4148F180,
    0x4148F3EC: 0x41400BF0,
    0x4148F429: 0x413FE710,
    0x4148F786: 0x413F6D50,
    0x4148F793: 0x413FE710,
    0x4148F5B4: 0x41400BF0,
}

def check(condition, message):
    if not condition:
        raise SystemExit('FAIL: ' + message)

image = IMAGE.read_bytes()
check(len(image) == 0x3501000, 'unexpected image size')
check(hashlib.sha256(image).hexdigest() == EXPECTED_SHA256, 'unexpected SHA-256')
for name, (address, text) in CHECKS.items():
    expected = bytes.fromhex(text)
    offset = address - BASE
    check(image[offset:offset + len(expected)] == expected, f'{name} at 0x{address:08X}')
    print(f'OK {name}: 0x{address:08X}')
for source, target in CALLS.items():
    offset = source - BASE
    check(image[offset] == 0xE8, f'CALL opcode at 0x{source:08X}')
    actual = (source + 5 + struct.unpack_from('<i', image, offset + 1)[0]) & 0xFFFFFFFF
    check(actual == target, f'CALL at 0x{source:08X} resolves to 0x{actual:08X}')
    print(f'OK CALL 0x{source:08X} -> 0x{target:08X}')
print('Raw-byte checks passed; these do not validate runtime behavior or ABI.')

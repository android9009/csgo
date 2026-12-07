#!/usr/bin/env python3
"""Audit candidate signatures on an unrelocated CS:GO x86 client DLL.

Candidates are from the repository's original main:offsets.cpp. A match is
only a starting point for analysis, not proof of a callable ABI or behavior.
No game code is patched or executed by this tool.
"""
import argparse
import hashlib
import re
import struct
from pathlib import Path

PATTERNS = {
    'calc_viewmodel_view (legacy)': '55 8B EC 83 EC 58 56 57',
    'calc_viewmodel_view (other)': '55 8B EC 83 EC 64 56 57',
    'add_view_model_bob': '55 8B EC A1 ?? ?? ?? ?? 83 EC 20 8B 40 34',
    'calc_view_model_bob': '55 8B EC A1 ?? ?? ?? ?? 83 EC 10 56 8B F1 B9',
    'world_to_screen_matrix': '0F 10 05 ?? ?? ?? ?? 8D 85 ?? ?? ?? ?? B9',
}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('client', type=Path)
    args = parser.parse_args()
    data = args.client.read_bytes()
    if data[:2] != b'MZ' or len(data) < 64:
        parser.error('not a PE file')
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    if pe + 24 > len(data) or data[pe:pe+4] != b'PE\0\0':
        parser.error('invalid PE header')
    machine, count = struct.unpack_from('<HH', data, pe+4)
    timestamp = struct.unpack_from('<I', data, pe+8)[0]
    optional_size = struct.unpack_from('<H', data, pe+20)[0]
    if machine != 0x14c or pe + 24 + optional_size + count * 40 > len(data):
        parser.error('expected a complete x86 PE')
    sections = []
    start = pe + 24 + optional_size
    for i in range(count):
        offset = start + 40*i
        name = data[offset:offset+8].split(b'\0',1)[0].decode('ascii', 'replace')
        vsize, va, rawsize, raw = struct.unpack_from('<IIII', data, offset+8)
        flags = struct.unpack_from('<I', data, offset+36)[0]
        if flags & 0x20000000 and raw <= len(data) and rawsize <= len(data)-raw:
            sections.append((name, va, raw, min(rawsize, vsize or rawsize)))
    print('SHA256:', hashlib.sha256(data).hexdigest(), 'PE timestamp:', hex(timestamp))
    for name, pattern in PATTERNS.items():
        parts = pattern.split()
        regex = b''.join(b'.' if '?' in part else re.escape(bytes([int(part,16)])) for part in parts)
        found = []
        for section, va, raw, length in sections:
            for match in re.finditer(regex, data[raw:raw+length], re.DOTALL):
                found.append((section, va + match.start()))
        print(name + ':', len(found), 'match(es)', ', '.join(f'{sec}:RVA=0x{rva:x}' for sec,rva in found))
    print('Candidate ConVar names (strings only, not verified behavior):')
    for name in ('viewmodel_fov', 'viewmodel_offset_x', 'viewmodel_offset_y',
                 'viewmodel_offset_z', 'cl_bob_lower_amt', 'cl_bobamt_lat',
                 'cl_bobamt_vert', 'cl_bobcycle', 'cl_wpn_sway_scale', 'cl_wpn_sway_interp'):
        print(' ', name + ':', data.count(name.encode('ascii') + b'\0'))
    print('Signatures and strings alone do not verify ABI, calling context, or safety.')

if __name__ == '__main__':
    main()

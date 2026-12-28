#!/usr/bin/env python3
"""Structural miners for nl.bin.

    nl_mine.py funcs VA [VA...]        # enclosing function of an address
    nl_mine.py calls FN                # every call from one function, with counts
    nl_mine.py globals FN              # (global, displacement) pairs read in FN
    nl_mine.py floats FN               # immediates that decode as sane floats
    nl_mine.py fields FN               # small [reg+disp] offsets, ranked
    nl_mine.py chain VA [--depth N]    # callers up the call graph

Every command takes a function entry address; if you pass an address inside a
function, the enclosing function start is resolved first (function boundaries
come from the int3 padding between functions, which is how MSVC lays this image
out).
"""

import argparse
import bisect
import collections
import re
import struct
import sys

sys.path.insert(0, __import__('os').path.dirname(__file__))
import nl_re as R

from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone import CS_GRP_JUMP
from capstone.x86 import X86_OP_MEM, X86_OP_IMM, X86_OP_REG

ENGINE = Cs(CS_ARCH_X86, CS_MODE_32)
ENGINE.detail = True

_STARTS = None


def starts():
    global _STARTS
    if _STARTS is not None:
        return _STARTS
    data = R.image()
    found = []
    for match in re.finditer(rb'\xcc{3,}', data):
        end = match.end()
        while end < len(data) and data[end] == 0xCC:
            end += 1
        va = R.va_of(end)
        if 0x412A1000 <= va <= 0x41C00000:
            found.append(va)
    _STARTS = sorted(set(found))
    return _STARTS


def function_of(va):
    table = starts()
    index = bisect.bisect_right(table, va) - 1
    return table[index] if index >= 0 else None


def function_end(fn):
    table = starts()
    index = bisect.bisect_right(table, fn)
    return table[index] if index < len(table) else fn + 0x4000


def instructions(fn):
    """Reachable instructions only.

    A linear sweep is useless here: the image contains junk islands that decode to
    plausible-looking garbage (for example 38 bytes right after 0x4148F1AA), so we
    follow the control flow instead and never look at what a branch skips.
    """
    data = R.image()
    end = function_end(fn)
    out = []
    seen = set()
    stack = [fn]
    while stack:
        va = stack.pop()
        while fn <= va < end and va not in seen:
            insn = next(iter(ENGINE.disasm(data[R.off_of(va):R.off_of(va) + 16], va, count=1)), None)
            if insn is None:
                break
            seen.add(va)
            out.append(insn)
            following = va + insn.size
            if insn.mnemonic.startswith('ret'):
                break
            if insn.group(CS_GRP_JUMP):
                target = None
                if insn.operands and insn.operands[0].type == X86_OP_IMM:
                    target = insn.operands[0].imm
                if target is not None and fn <= target < end:
                    stack.append(target)
                if insn.mnemonic == 'jmp':
                    break
            va = following
    return sorted(out, key=lambda insn: insn.address)


def call_sites(function):
    return {fn: R.callers(fn) for fn in (function,)}


def cmd_funcs(addresses):
    for text in addresses:
        va = int(text, 0)
        fn = function_of(va)
        print(f'{va:#010x}: function {fn:#010x} .. {function_end(fn):#010x} '
              f'(+{va - fn:#x}, size {function_end(fn) - fn:#x})')
    return 0


def cmd_calls(function):
    counts = collections.Counter()
    for insn in instructions(function):
        if insn.mnemonic == 'call' and insn.op_str.startswith('0x'):
            counts[int(insn.op_str, 16)] += 1
    print(f'{function:#010x}: {sum(counts.values())} call(s) to {len(counts)} target(s)')
    for target, count in counts.most_common():
        callee = function_of(target) if target < 0x41C00000 else 0
        marker = 'function' if callee == target else 'inside'
        print(f'  {target:#010x} x{count:<3} {marker}')
    return 0


def _globals_of(function):
    """(global, displacement) pairs: `mov r,[global]` followed by `[r+disp]`."""
    data = R.image()
    loaded = {}
    pairs = collections.Counter()
    samples = collections.defaultdict(list)
    for insn in instructions(function):
        if insn.mnemonic == 'mov' and len(insn.operands) == 2:
            destination, source = insn.operands
            if destination.type == X86_OP_REG and source.type == X86_OP_MEM \
                    and source.mem.base == 0 and source.mem.index == 0:
                global_address = source.mem.disp & 0xFFFFFFFF
                if 0x412A1000 <= global_address <= 0x42600000:
                    loaded[insn.reg_name(destination.reg)] = global_address
                    continue
            if destination.type == X86_OP_REG:
                loaded.pop(insn.reg_name(destination.reg), None)
        for operand in insn.operands:
            if operand.type != X86_OP_MEM:
                continue
            if operand.mem.base == 0 or operand.mem.index != 0:
                continue
            base = insn.reg_name(operand.mem.base)
            if base in loaded:
                pair = (loaded[base], operand.mem.disp)
                pairs[pair] += 1
                if len(samples[pair]) < 4:
                    samples[pair].append(insn.address)
    return pairs, samples


def cmd_globals(function):
    pairs, samples = _globals_of(function)
    print(f'{function:#010x}: {len(pairs)} (global, +disp) pair(s)')
    for (global_address, disp), count in pairs.most_common(60):
        where = ' '.join(f'{address:#x}' for address in samples[(global_address, disp)])
        print(f'  [{global_address:#010x}+{disp:#07x}] x{count:<3} {where}')
    return 0


def cmd_fields(function):
    counts = collections.Counter()
    for insn in instructions(function):
        for operand in insn.operands:
            if operand.type == X86_OP_MEM and operand.mem.disp:
                counts[operand.mem.disp] += 1
    print(f'{function:#010x}: {len(counts)} distinct displacement(s)')
    for disp, count in counts.most_common(60):
        note = ''
        if 0 < disp < 0x4000:
            note = 'small field'
        elif disp > 0x42600000 - 0x412A0000 + 0x412A0000:
            note = 'absolute'
        print(f'  {disp:#010x} x{count:<4} {note}')
    return 0


def cmd_floats(function):
    seen = collections.Counter()
    for insn in instructions(function):
        for operand in insn.operands:
            if operand.type != X86_OP_IMM:
                continue
            raw = operand.imm & 0xFFFFFFFF
            value = struct.unpack('<f', struct.pack('<I', raw))[0]
            if value != value or value in (float('inf'), float('-inf')):
                continue
            if 1e-4 <= abs(value) <= 1e6 and abs(value - round(value)) > 1e-6:
                seen[(raw, round(value, 6))] += 1
    print(f'{function:#010x}: {len(seen)} float immediate(s)')
    for (raw, value), count in seen.most_common(40):
        print(f'  {raw:#010x} = {value:<14} x{count}')
    return 0


def cmd_chain(address, depth):
    level = int(address, 0)
    seen = set()
    for step in range(depth):
        fn = function_of(level)
        if fn is None or fn in seen:
            break
        seen.add(fn)
        callers = R.callers(fn)
        print(f'[{step}] {fn:#010x} .. {function_end(fn):#010x} size {function_end(fn) - fn:#6x} '
              f'callers={[hex(c) for c in callers][:6]}')
        if not callers:
            break
        level = callers[0]
    return 0


def main(argv):
    parser = argparse.ArgumentParser()
    parser.add_argument('command')
    parser.add_argument('targets', nargs='+')
    parser.add_argument('--depth', type=int, default=8)
    args = parser.parse_args(argv)

    if args.command == 'funcs':
        return cmd_funcs(args.targets)
    if args.command == 'chain':
        return cmd_chain(args.targets[0], args.depth)

    function = function_of(int(args.targets[0], 0))
    if args.command == 'calls':
        return cmd_calls(function)
    if args.command == 'globals':
        return cmd_globals(function)
    if args.command == 'fields':
        return cmd_fields(function)
    if args.command == 'floats':
        return cmd_floats(function)

    parser.error(f'unknown command {args.command!r}')
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

#!/usr/bin/env bash
# Собрать rust/injector (injector.exe) со ВСТРОЕННОЙ discord.dll.
# Сначала собирается интернал-DLL (../internal/build.sh), затем её байты
# уходят в dll_payload.h и линкуются в exe.
set -euo pipefail
cd "$(dirname "$0")"

if command -v zig >/dev/null 2>&1; then
    ZIG=(zig)
elif python3 -c 'import ziglang' >/dev/null 2>&1; then
    ZIG=(python3 -m ziglang)
else
    echo "нужен zig: pip install --user ziglang==0.14.1 (или zig из PATH)" >&2
    exit 1
fi

DLL=../internal/build/discord.dll
if [ ! -f "$DLL" ]; then
    echo "сначала собираю интернал-DLL..."
    bash ../internal/build.sh
fi

mkdir -p build

# payload → заголовок
python3 - "$DLL" src/dll_payload.h <<'PY'
import sys
src, dst = sys.argv[1], sys.argv[2]
data = open(src, 'rb').read()
with open(dst, 'w') as f:
    f.write('#pragma once\n// генерируется build.sh из %s (%d байт)\n' % (src, len(data)))
    f.write('#include <cstddef>\nstatic const unsigned char kDll[] = {\n')
    for i in range(0, len(data), 20):
        f.write('    ' + ','.join(str(b) for b in data[i:i+20]) + ',\n')
    f.write('};\nstatic const size_t kDllLen = sizeof(kDll);\n')
print('payload: %s (%d байт)' % (dst, len(data)))
PY

OUT=build/injector.exe
echo "LD  $OUT"
"${ZIG[@]}" c++ -target x86_64-windows-gnu -std=c++20 -O2 -DUNICODE -D_UNICODE \
    -Isrc src/main.cpp -o "$OUT" \
    -Wl,--subsystem,windows -luser32

# Проверка: PE32+ x64, subsystem Windows (2)
python3 - "$OUT" <<'PY'
import struct, sys
p = sys.argv[1]
img = open(p, 'rb').read()
assert img[:2] == b'MZ', 'нет MZ'
e = struct.unpack_from('<I', img, 0x3C)[0]
assert img[e:e+4] == b'PE\0\0', 'нет PE'
coff = e + 4
machine, nsec, _, _, _, optsz, chars = struct.unpack_from('<HHIIIHH', img, coff)
opt = coff + 20
magic = struct.unpack_from('<H', img, opt)[0]
subsystem = struct.unpack_from('<H', img, opt + 68)[0]
entry = struct.unpack_from('<I', img, opt + 16)[0]
assert machine == 0x8664, f'machine=0x{machine:X} (нужен x64)'
assert magic == 0x20B,    f'magic=0x{magic:X} (нужен PE32+)'
assert subsystem == 2,    f'subsystem={subsystem} (нужен Windows GUI=2)'
assert entry != 0,        'пустая точка входа'
print(f'OK {p}: PE32+ x64 Windows GUI, {len(img)} байт, entry=0x{entry:X}')
PY

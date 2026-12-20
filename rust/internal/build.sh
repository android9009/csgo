#!/usr/bin/env bash
# Собрать rust/internal (discord.dll) на Linux — zig cc, x86_64-windows-gnu.
# Интернал-база: DX11-хук + ImGui-меню, без игровой логики.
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

TARGET=x86_64-windows-gnu
OUT=build/discord.dll
IMGUI=../base/src/menu/imgui
mkdir -p build/obj

# Кейс-шимы: mingw-заголовки в нижнем регистре
mkdir -p build/wincase
printf '#pragma once\n#include <windows.h>\n'    > build/wincase/Windows.h
printf '#pragma once\n#include <tlhelp32.h>\n'   > build/wincase/TlHelp32.h
printf '#pragma once\n#include <shlobj.h>\n'     > build/wincase/ShlObj.h

FLAGS=(-std=c++20 -O2 -fexceptions -DUNICODE -D_UNICODE
       -Ibuild/wincase -Isrc -I../base/src -I../base/src/core
       -I../base/src/sdk -I../base/src/features -I../base/src/menu)

SOURCES=(
    src/dllmain.cpp
    src/hook.cpp
    src/mem_internal.cpp
    src/unity_w2s.cpp
    src/functions.cpp
    ../base/src/features/cache.cpp
    ../base/src/features/aim.cpp
    ../base/src/sdk/rust.cpp
    $IMGUI/imgui.cpp
    $IMGUI/imgui_draw.cpp
    $IMGUI/imgui_tables.cpp
    $IMGUI/imgui_widgets.cpp
    $IMGUI/imgui_impl_dx11.cpp
    $IMGUI/imgui_impl_win32.cpp
)

for f in "${SOURCES[@]}"; do
    o="build/obj/$(echo "$f" | sed 's/\.cpp$//' | tr '/.' '__').o"
    echo "CXX $f"
    "${ZIG[@]}" c++ -target "$TARGET" "${FLAGS[@]}" -c "$f" -o "$o"
done

echo "LD  $OUT"
"${ZIG[@]}" c++ -target "$TARGET" -O2 -shared build/obj/*.o -o "$OUT" \
    -ld3d11 -ldxgi -lgdi32 -lole32 -luser32 -lshell32 -ldwmapi -lcomdlg32 -ld3dcompiler_47

# Проверка: PE32+ x64 DLL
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
entry = struct.unpack_from('<I', img, opt + 16)[0]
assert machine == 0x8664, f'machine=0x{machine:X} (нужен x64)'
assert magic == 0x20B,    f'magic=0x{magic:X} (нужен PE32+)'
assert chars & 0x2000,    'не DLL (нет IMAGE_FILE_DLL)'
assert entry != 0,        'пустая точка входа'
print(f'OK {p}: PE32+ x64 DLL, {len(img)} байт, entry=0x{entry:X}')
PY

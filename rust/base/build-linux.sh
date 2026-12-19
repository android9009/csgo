#!/usr/bin/env bash
# Собрать rust/base (mmallocate.exe) на Linux без MSVC — zig cc, x86_64-windows-gnu.
# Инструмент: zig 0.14.x (как в CI скита) — либо zig в PATH, либо pip: ziglang==0.14.1.
# MSVC-сборка (mmallocate.sln, Release x64) остаётся основной на Windows;
# этот скрипт — для песочницы/CI: полный кодоген + линк + проверка PE.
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
OUT=build/mmallocate.exe
mkdir -p build/obj

# Кейс-шимы: mingw-заголовки в нижнем регистре, исходники пишут <Windows.h>
mkdir -p build/wincase
printf '#pragma once\n#include <windows.h>\n'    > build/wincase/Windows.h
printf '#pragma once\n#include <tlhelp32.h>\n'   > build/wincase/TlHelp32.h

FLAGS=(-std=c++20 -O2 -fexceptions -DUNICODE -D_UNICODE
       -Ibuild/wincase -Isrc -Isrc/core -Isrc/sdk -Isrc/features -Isrc/menu -Isrc/overlay)

SOURCES=(
    src/app/main.cpp
    src/core/memory.cpp
    src/sdk/rust.cpp
    src/features/cache.cpp
    src/features/aim.cpp
    src/features/world.cpp
    src/overlay/overlay.cpp
    src/menu/imgui/imgui.cpp
    src/menu/imgui/imgui_draw.cpp
    src/menu/imgui/imgui_tables.cpp
    src/menu/imgui/imgui_widgets.cpp
    src/menu/imgui/imgui_impl_dx11.cpp
    src/menu/imgui/imgui_impl_win32.cpp
)

for f in "${SOURCES[@]}"; do
    o="build/obj/$(echo "$f" | tr '/' '_' | sed 's/\.cpp$/.o/')"
    echo "CXX $f"
    "${ZIG[@]}" c++ -target "$TARGET" "${FLAGS[@]}" -c "$f" -o "$o"
done

echo "ASM src/core/rax.S"
"${ZIG[@]}" cc -target "$TARGET" -c src/core/rax.S -o build/obj/rax.o

echo "LD  $OUT"
"${ZIG[@]}" c++ -target "$TARGET" -O2 build/obj/*.o -o "$OUT" \
    -ld3d11 -ldxgi -ld3dcompiler_47 -ldwmapi -lwinmm \
    -lshell32 -lole32 -lgdi32 -lcomdlg32

# Проверка: PE32+ x64, subsystem Console (как в vcxproj), точка входа непуста
python3 - "$OUT" <<'PY'
import struct, sys
p = sys.argv[1]
img = open(p, 'rb').read()
assert img[:2] == b'MZ', 'нет MZ'
e = struct.unpack_from('<I', img, 0x3C)[0]
assert img[e:e+4] == b'PE\0\0', 'нет PE'
coff = e + 4
machine, nsec, _, _, _, optsz, _ = struct.unpack_from('<HHIIIHH', img, coff)
opt = coff + 20
magic = struct.unpack_from('<H', img, opt)[0]
subsystem = struct.unpack_from('<H', img, opt + 68)[0]
entry = struct.unpack_from('<I', img, opt + 16)[0]
assert machine == 0x8664,  f'machine=0x{machine:X} (нужен x64)'
assert magic == 0x20B,    f'magic=0x{magic:X} (нужен PE32+)'
assert subsystem == 3,    f'subsystem={subsystem} (нужен Console=3)'
assert entry != 0,        'пустая точка входа'
print(f'OK {p}: PE32+ x64 Console, {len(img)} байт, entry=0x{entry:X}')
PY

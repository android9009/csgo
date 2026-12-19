#!/usr/bin/env bash
# Собрать MyRustDrv.sys + loader.exe на Linux без WDK — zig cc + mingw-w64 ddk.
# Заголовки ядра (mingw-w64 ddk, лицензия zlib/png) скачиваются один раз в .winddk.
# Тот же результат на Windows даёт driver.vcxproj (WDK) — но этот путь
# воспроизводим и в CI, и в песочнице.
set -euo pipefail
cd "$(dirname "$0")"

if command -v zig >/dev/null 2>&1; then
    ZIG=(zig)
elif python3 -c 'import ziglang' >/dev/null 2>&1; then
    ZIG=(python3 -m ziglang)
else
    echo "нужен zig: pip install --user ziglang==0.14.1" >&2
    exit 1
fi

TARGET=x86_64-windows-gnu
mkdir -p build

# --- заголовки mingw-w64 ddk (один раз) ---
if [ ! -f .winddk/ddk/ddk/ntddk.h ]; then
    echo "fetch mingw-w64 headers..."
    MW=https://codeload.github.com/mingw-w64/mingw-w64/tar.gz/refs/heads/master
    if command -v curl >/dev/null 2>&1; then curl -sL "$MW" -o build/mw64.tgz
    else wget -qO build/mw64.tgz "$MW"; fi
    rm -rf build/mingw-w64-master
    tar -xzf build/mw64.tgz -C build \
        --wildcards "mingw-w64-master/mingw-w64-headers/include/*" \
                    "mingw-w64-master/mingw-w64-headers/ddk/*" \
                    "mingw-w64-master/mingw-w64-headers/crt/excpt.h"
    mkdir -p .winddk/ddk
    cp -r build/mingw-w64-master/mingw-w64-headers/include/* .winddk/
    cp -r build/mingw-w64-master/mingw-w64-headers/ddk/include/* .winddk/ddk/
    cp build/mingw-w64-master/mingw-w64-headers/crt/excpt.h .winddk/
    rm -rf build/mingw-w64-master build/mw64.tgz
fi

# --- импорт-либа ntoskrnl из .def ---
echo "DLLTOOL libntoskrnl.a"
"${ZIG[@]}" dlltool -d ntoskrnl.def -l build/libntoskrnl.a -m i386:x86-64

# --- драйвер ---
echo "CC   driver.c"
"${ZIG[@]}" cc -target "$TARGET" -ffreestanding -fno-builtin -O2 \
    -D_CRT_BEGIN_C_HEADER= -D_CRT_END_C_HEADER= \
    -I.winddk/ddk/ddk -I.winddk/ddk -I.winddk \
    -c driver.c -o build/driver.o

echo "LD   MyRustDrv.sys"
"${ZIG[@]}" cc -target "$TARGET" -nostdlib -ffreestanding \
    -Lbuild -lntoskrnl \
    -Wl,--subsystem=native -Wl,--entry=DriverEntry \
    build/driver.o -o build/MyRustDrv.sys

# --- usermode-загрузчик ---
echo "CXX  loader.cpp"
"${ZIG[@]}" c++ -target "$TARGET" -O2 loader.cpp -o build/loader.exe -ladvapi32

# --- проверка PE ---
python3 - <<'PY'
import struct, sys

def pe(path, want_subsys):
    img = open(path, 'rb').read()
    assert img[:2] == b'MZ', f'{path}: нет MZ'
    e = struct.unpack_from('<I', img, 0x3C)[0]
    assert img[e:e+4] == b'PE\0\0', f'{path}: нет PE'
    coff = e + 4
    machine, nsec, _, _, _, optsz, _ = struct.unpack_from('<HHIIIHH', img, coff)
    opt = coff + 20
    magic = struct.unpack_from('<H', img, opt)[0]
    subsystem = struct.unpack_from('<H', img, opt + 68)[0]
    entry = struct.unpack_from('<I', img, opt + 16)[0]
    assert machine == 0x8664, f'{path}: machine=0x{machine:X}'
    assert magic == 0x20B, f'{path}: magic=0x{magic:X}'
    assert subsystem == want_subsys, f'{path}: subsystem={subsystem}, ждём {want_subsys}'
    assert entry != 0, f'{path}: пустой entry'
    # импорты
    sec_off = opt + optsz
    secs = []
    for i in range(nsec):
        o = sec_off + i * 40
        vsize, va, rsize, raw = struct.unpack_from('<IIII', img, o + 8)
        secs.append((va, vsize, raw, rsize))
    def rva2o(r):
        for va, vsize, raw, rsize in secs:
            if va <= r < va + max(vsize, rsize):
                return raw + (r - va)
        return None
    dd = opt + (112 if magic == 0x20B else 96)
    imp_rva = struct.unpack_from('<I', img, dd + 8)[0]
    dlls = []
    if imp_rva:
        o = rva2o(imp_rva)
        while True:
            _, _, _, nrva, _ = struct.unpack_from('<IIIII', img, o)
            if nrva == 0:
                break
            no = rva2o(nrva)
            dlls.append(img[no:img.index(b'\0', no)].decode())
            o += 20
    print(f'OK {path}: PE32+ x64 subsystem={subsystem} entry=0x{entry:X} '
          f'{len(img)} байт imports={dlls}')
    return dlls

sys_dlls = pe('build/MyRustDrv.sys', 1)          # native
pe('build/loader.exe', 3)                        # console
assert any('ntoskrnl' in d.lower() for d in sys_dlls), 'нет импорта ntoskrnl'
print('ВСЁ ОК')
PY

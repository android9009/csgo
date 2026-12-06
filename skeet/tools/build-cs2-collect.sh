#!/usr/bin/env bash
# Собирает cs2_collect.exe (Windows x64) на Linux через zig.
# Использование: bash tools/build-cs2-collect.sh [выходной файл]
set -euo pipefail
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SRC/.." && pwd)"
OUT="${1:-$ROOT/dist/cs2_collect.exe}"
ZIG="${ZIG:-}"
if [ -z "$ZIG" ]; then
  for candidate in "$ROOT/.toolchain/zig-install/zig" "$ROOT/.toolchain/ziglang/zig"; do
    [ -x "$candidate" ] && ZIG="$candidate" && break
  done
fi
[ -n "${ZIG:-}" ] || { echo "zig not found; set ZIG=/path/to/zig" >&2; exit 1; }

mkdir -p "$(dirname "$OUT")"
# x86_64: сам инструмент 64-битный (работает на любой Win10/11), -municode — для
# wmain с широкими путями (кириллица в путях Steam-библиотек).
"$ZIG" c++ -target x86_64-windows-gnu -std=c++20 -municode -O2 -s \
  -Wl,--subsystem,console \
  -D_WIN32_WINNT=0x0601 -DWIN32_LEAN_AND_MEAN -DNOMINMAX \
  "$SRC/cs2_collect.cpp" -o "$OUT"
echo "==> $OUT ($(stat -c %s "$OUT") байт)"

#!/usr/bin/env bash
# Собирает skeet-loader.exe (Windows x86) на Linux через zig.
# Аргументов не нужно: путь к zig берётся из .toolchain (рядом с build-linux.sh).
set -euo pipefail
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SRC/.." && pwd)"
OUT="${1:-$ROOT/dist/skeet-loader.exe}"
ZIG="${ZIG:-}"
if [ -z "$ZIG" ]; then
  for candidate in "$ROOT/.toolchain/zig-install/zig" "$ROOT/.toolchain/ziglang/zig"; do
    [ -x "$candidate" ] && ZIG="$candidate" && break
  done
fi
[ -n "${ZIG:-}" ] || { echo "zig not found; set ZIG=/path/to/zig" >&2; exit 1; }

mkdir -p "$(dirname "$OUT")"
# -Wl,--subsystem,windows: оконная подсистема без консоли (двойной клик =
# только MessageBox). -mwindows у zig/llvm для этой цели не срабатывает.
"$ZIG" c++ -target x86-windows-gnu -std=c++20 -m32 -municode -O2 -s \
  -Wl,--subsystem,windows \
  -D_WIN32_WINNT=0x0601 -DWIN32_LEAN_AND_MEAN -DNOMINMAX \
  "$SRC/loader.cpp" -o "$OUT" -lwinhttp -ladvapi32 -luser32 -lshell32
echo "==> $OUT ($(stat -c %s "$OUT") байт)"

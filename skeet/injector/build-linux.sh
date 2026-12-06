#!/usr/bin/env bash
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
zig="${ZIG:-zig}"
out="${1:-$here/../build/bin/skeet-loader.exe}"
mkdir -p "$(dirname "$out")"
"$zig" c++ -target x86-windows-gnu -std=c++20 -m32 -O2 \
  "$here/main.cpp" -o "$out" -luser32 -ladvapi32 -lwinhttp
printf 'Built %s\n' "$out"

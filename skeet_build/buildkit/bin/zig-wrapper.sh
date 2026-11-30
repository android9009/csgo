#!/usr/bin/env bash
# Emulates one tool of the LLVM-Mingw i686 toolchain using zig (python -m ziglang).
# Usage: zig-wrapper.sh <cc|c++|cc-host|ar|ranlib|rc> [args...]
set -euo pipefail
mode="$1"; shift

# Locate zig:
#  1) $SKEET_ZIG            -- explicit path to a zig executable
#  2) ./zig next to this script
#  3) zig on PATH
#  4) the venv python that has ziglang installed
run_zig() {
  if [ -n "${SKEET_ZIG:-}" ] && [ -x "$SKEET_ZIG" ]; then
    exec "$SKEET_ZIG" "$@"
  fi
  local here zigbin
  here="$(dirname "$(readlink -f "$0")")"
  if [ -x "$here/zig" ]; then
    exec "$here/zig" "$@"
  fi
  zigbin="$(command -v zig || true)"
  if [ -n "$zigbin" ]; then
    exec "$zigbin" "$@"
  fi
  local py
  for py in /home/user/csgo/.venv-tc/bin/python python3; do
    if "$py" -c "import ziglang" >/dev/null 2>&1; then
      exec "$py" -m ziglang "$@"
    fi
  done
  echo "zig-wrapper: no zig found (pip install ziglang==0.17.1 into a venv, or set SKEET_ZIG)" >&2
  exit 1
}

case "$mode" in
  cc-host)
    # Host (Linux) 32-bit static compiler for LuaJIT host tools.
    run_zig cc -target x86-linux-musl -static "$@"
    ;;
  cc|c++)
    # Normalize CMake's -target/--target <triple> (i686-w64-windows-gnu) to
    # zig's triple (x86-windows-gnu); zig does not know the 'w64' vendor part.
    args=()
    skip_next=0
    for a in "$@"; do
      if [ "$skip_next" = 1 ]; then skip_next=0; continue; fi
      case "$a" in
        -target|--target) skip_next=1 ;;
        -target=*|--target=*) : ;;   # drop it, ours is injected
        *) args+=("$a") ;;
      esac
    done
    run_zig "$mode" -target x86-windows-gnu ${args[@]+"${args[@]}"}
    ;;
  ar|ranlib|rc)
    run_zig "$mode" "$@"
    ;;
  *)
    echo "zig-wrapper: unknown mode $mode" >&2; exit 1
    ;;
esac

#!/usr/bin/env bash
# Cross-build skeet.dll (Windows x86) on Linux with zig cc.
# See BUILD-LINUX.md for the rationale and the deviations from build.ps1.
#
# Incremental: objects and LuaJIT survive between runs. A translation unit is
# recompiled only when its object or a dependency recorded in its .d file is
# missing or older than the object; the link is skipped when nothing changed.
# Editing only .cpp files therefore does not recompile the other translation
# units. Compiler/flag changes invalidate the cache; CLEAN=1 forces a full build.
#
# Usage:  bash skeet/build-linux.sh [-j N]
# Env:    ZIG=/path/to/zig        use an existing zig (>= 0.14) instead of
#                                 downloading one into .toolchain/
#         JOBS=N                  parallel compilations (default: nproc)
#         CLEAN=1                 wipe the build directory first
set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"   # this directory is the repo root
BUILD="$SRC/build"                 # git-ignored artefacts
TOOLCHAIN="$SRC/.toolchain"        # git-ignored zig install
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 2)}"

while getopts "j:" opt; do
  case "$opt" in
    j) JOBS="$OPTARG" ;;
    *) echo "usage: $0 [-j N]" >&2; exit 2 ;;
  esac
done

[ "$(uname -s)" = "Linux" ] || { echo "this script targets a Linux build host" >&2; exit 1; }
[ "$(uname -m)" = "x86_64" ] || { echo "requires an x86_64 build host" >&2; exit 1; }

log() { printf '\033[1;36m==> %s\033[0m\n' "$*"; }

# ---------------------------------------------------------------- toolchain --
if [ -z "${ZIG:-}" ]; then
  if [ -x "$TOOLCHAIN/zig-install/zig" ]; then
    ZIG="$TOOLCHAIN/zig-install/zig"
  else
    log "fetching zig (pinned) into $TOOLCHAIN"
    mkdir -p "$TOOLCHAIN"
    ZIG_VERSION=0.14.1
    url="https://ziglang.org/download/$ZIG_VERSION/zig-linux-x86_64-$ZIG_VERSION.tar.xz"
    tmp="$(mktemp -d)"
    # Bound every attempt so a stalled download cannot hang a CI job; the PyPI
    # fallback below takes over instead of waiting on ziglang.org indefinitely.
    if ! curl -fsSL --max-time 180 --retry 2 "$url" -o "$tmp/zig.tar.xz"; then
      # ziglang.org may be unreachable; codeload is not needed, pip is allowed.
      log "ziglang.org unreachable, using the ziglang wheel from PyPI"
      python3 -m pip download --no-deps --only-binary=:all: \
        --platform manylinux2014_x86_64 --python-version 311 \
        --implementation py --abi none --timeout 60 --retries 2 \
        -d "$tmp" "ziglang==$ZIG_VERSION" >/dev/null
      python3 - "$tmp" "$TOOLCHAIN/zig-install" <<'PY'
import sys, zipfile, pathlib, glob, shutil, os
tmp, dest = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
whl = glob.glob(str(tmp / "ziglang-*.whl"))[0]
with zipfile.ZipFile(whl) as z:
    z.extractall(tmp / "wheel")
# the wheel root holds the whole zig distribution (lib/, doc/, zig)
root = pathlib.Path(glob.glob(str(tmp / "wheel/ziglang*"))[0])
if dest.exists():
    shutil.rmtree(dest)
shutil.copytree(root, dest)
os.chmod(dest / "zig", 0o755)
PY
      ZIG="$TOOLCHAIN/zig-install/zig"
    else
      tar -xJf "$tmp/zig.tar.xz" -C "$tmp"
      rm -rf "$TOOLCHAIN/zig-install"
      mv "$tmp"/zig-linux-x86_64-* "$TOOLCHAIN/zig-install"
      ZIG="$TOOLCHAIN/zig-install/zig"
      rm -rf "$tmp"
    fi
  fi
fi
"$ZIG" version >/dev/null || { echo "zig at $ZIG is not usable" >&2; exit 1; }
log "zig $("$ZIG" version) at $ZIG"

mkdir -p "$BUILD/obj" "$BUILD/bin" "$BUILD/luajit"

if [ "${CLEAN:-0}" = "1" ]; then
  log "CLEAN=1: wiping objects and LuaJIT"
  rm -rf "$BUILD/obj" "$BUILD/luajit"
  mkdir -p "$BUILD/obj" "$BUILD/luajit"
fi

# ------------------------------------------------------------------ LuaJIT ---
# third_party/luajit/build_x86.py is Windows-hosted; replicate its steps with a
# Linux host tool. HOST_SYS must be Linux, TARGET_SYS Windows (PE/COFF VM).
LJ_PIN="$SRC/third_party/luajit/pinned_sources.json"
LJ_OUT="$BUILD/luajit"
if [ ! -f "$LJ_OUT/src/libluajit.a" ]; then
  log "LuaJIT: staging pinned sources"
  mkdir -p "$LJ_OUT"
  python3 - "$SRC/third_party/luajit" "$LJ_OUT" <<'PY'
import hashlib, json, pathlib, shutil, sys
src, out = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2]).resolve()
manifest = json.loads((src / "pinned_sources.json").read_text(encoding="utf-8"))
for name, expected in manifest["files"].items():
    data = (src / name).read_bytes()
    if hashlib.sha256(data).hexdigest() != expected:
        raise SystemExit(f"pinned LuaJIT input changed: {name}")
    target = out / name
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
print(f"    {len(manifest['files'])} pinned files, sha256 verified")
PY
  cat > "$BUILD/zigcc-x86" <<EOF
#!/bin/sh
exec "$ZIG" cc -target x86-windows-gnu -m32 "\$@"
EOF
  cat > "$BUILD/hostcc" <<EOF
#!/bin/sh
exec "$ZIG" cc -target x86-linux-musl -O2 "\$@"
EOF
  chmod +x "$BUILD/zigcc-x86" "$BUILD/hostcc"

  log "LuaJIT: building the x86 VM (host: linux 32-bit generator)"
  ( cd "$LJ_OUT/src" && : > luajit_relver.txt && \
    make -j"$JOBS" BUILDMODE=static \
      CC="$BUILD/zigcc-x86" HOST_CC="$BUILD/hostcc" \
      HOST_SYS=Linux TARGET_SYS=Windows "TARGET_AR=ar rcs" \
      GIT_DEP= GIT_RELVER=true \
      "XCFLAGS=-DLUAJIT_ENABLE_LUA52COMPAT -DLUAJIT_UNWIND_INTERNAL" \
      libluajit.a >"$BUILD/luajit.log" 2>&1 ) || {
        echo "LuaJIT build failed, see $BUILD/luajit.log" >&2; exit 1; }

  log "LuaJIT: appending the client layout object"
  "$BUILD/zigcc-x86" -std=c11 -O2 -m32 -msse2 \
    -DLUAJIT_ENABLE_LUA52COMPAT -DLUAJIT_UNWIND_INTERNAL -Wall -Wextra -Werror \
    -I "$LJ_OUT/src" -c "$SRC/third_party/luajit/skeet_layout.c" -o "$LJ_OUT/skeet_layout.o"
  ar rcs "$LJ_OUT/src/libluajit.a" "$LJ_OUT/skeet_layout.o"
fi

# ------------------------------------------------------------ client core ----
CXXFLAGS=(
  -target x86-windows-gnu -std=c++20 -m32
  -msse2 -mfpmath=sse -ffp-contract=off -fno-fast-math -fms-extensions -O2
  -I"$SRC/include" -I"$SRC/src" -I"$LJ_OUT/src"
  # sources are MSVC-/W4-clean; these are clang-only diagnostics
  -Wno-cast-function-type-mismatch -Wno-invalid-offsetof -Wno-unknown-pragmas
  -Wno-unused-private-field -Wno-microsoft-enum-forward-reference
  -Wno-deprecated-declarations -Wno-parentheses-equality -Wno-microsoft-cast
  -Wno-c++11-narrowing
)

# The authoritative translation-unit list and order live in
# cmake/client-sources.cmake (skeet_core) + the source_dll.cpp target.
mapfile -t TU < <(sed -n '/target_sources(skeet_core/,/^)/p' "$SRC/cmake/client-sources.cmake" \
                  | grep -oE '(src|third_party)/[A-Za-z0-9_./-]+\.(cpp|c)' | sort -u)
TU+=("src/client/source_dll.cpp")
log "${#TU[@]} translation units"

export ZIG SRC BUILD LJ_OUT
export CXXFLAGS_STR="${CXXFLAGS[*]}"
compile_one() {
  local rel="$1" out dep
  out="$BUILD/obj/$(printf '%s' "$rel" | tr '/' '_' | sed 's/\.c\(pp\)\?$/.o/')"
  dep="$out.d"
  read -r -a flags <<< "$CXXFLAGS_STR"
  cd "$SRC" || exit 1
  # -MMD records the real prerequisites so the freshness scan below can skip
  # this TU until the source or any included header actually changes.
  case "$rel" in
    *.c) "$ZIG" cc -target x86-windows-gnu -m32 -O2 \
           -DMINIZ_NO_STDIO -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES \
           -Wno-unused-function -MMD -MF "$dep" -MT "$out" \
           -c "$rel" -o "$out" >"$out.log" 2>&1 ;;
    src/client/source_dll.cpp) "$ZIG" c++ "${flags[@]}" -DSKEET_SOURCE_DLL_BUILD \
           -MMD -MF "$dep" -MT "$out" \
           -c "$rel" -o "$out" >"$out.log" 2>&1 ;;
    *) "$ZIG" c++ "${flags[@]}" -MMD -MF "$dep" -MT "$out" \
           -c "$rel" -o "$out" >"$out.log" 2>&1 ;;
  esac
  local rc=$?
  if [ $rc -eq 0 ]; then rm -f "$out.log"
  else rm -f "$out" "$dep"; echo "FAILED: $rel ($out.log)"; fi
  return $rc
}
export -f compile_one

# Older full-build caches have .o files but no .d files. Index those files with
# the preprocessor instead of throwing away valid objects and compiling all TUs
# again. A newer source is left for compile_one, which will write its depfile.
index_one() {
  local rel="$1" out dep
  out="$BUILD/obj/$(printf '%s' "$rel" | tr '/' '_' | sed 's/\.c\(pp\)\?$/.o/')"
  dep="$out.d"
  [ -f "$out" ] && [ ! -f "$dep" ] && [ ! "$SRC/$rel" -nt "$out" ] || return 0
  read -r -a flags <<< "$CXXFLAGS_STR"
  cd "$SRC" || exit 1
  case "$rel" in
    *.c) "$ZIG" cc -target x86-windows-gnu -m32 -O2 \
           -DMINIZ_NO_STDIO -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES \
           -Wno-unused-function -MMD -MF "$dep" -MT "$out" \
           -E "$rel" -o /dev/null >"$dep.log" 2>&1 ;;
    src/client/source_dll.cpp) "$ZIG" c++ "${flags[@]}" -DSKEET_SOURCE_DLL_BUILD \
           -MMD -MF "$dep" -MT "$out" -E "$rel" -o /dev/null >"$dep.log" 2>&1 ;;
    *) "$ZIG" c++ "${flags[@]}" -MMD -MF "$dep" -MT "$out" \
           -E "$rel" -o /dev/null >"$dep.log" 2>&1 ;;
  esac
  local rc=$?
  if [ $rc -eq 0 ]; then rm -f "$dep.log"
  else rm -f "$dep"; echo "DEPENDENCY INDEX FAILED: $rel ($dep.log)"; fi
  return $rc
}
export -f index_one

# ------------------------------------------- incremental freshness scan -----
# Rebuild only the TUs whose object/dep state is stale. The stamp ties the
# object cache to compiler version and flags, so those changes force a rebuild.
STAMP="$BUILD/.build-stamp"
# Do not hash the script itself: changing only the incremental driver must not
# throw away every valid object. Bump this config value if compilation semantics
# change; compiler version and flags still invalidate automatically.
stamp_content="config=incremental-v2
zig=$("$ZIG" version)
flags=$CXXFLAGS_STR"
if [ -f "$STAMP" ] && [ "$(cat "$STAMP")" != "$stamp_content" ]; then
  log "build script, toolchain or flags changed: invalidating objects"
  rm -f "$BUILD"/obj/*.o "$BUILD"/obj/*.d
fi
printf '%s\n' "$stamp_content" > "$STAMP"

# Adopt objects produced by the older non-incremental driver. This is only
# preprocessing (-E), not another code-generation pass over all 900 files.
mapfile -t LEGACY < <(python3 - "$SRC" "$BUILD" "${TU[@]}" <<'PY'
import pathlib, sys
src, build = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
for rel in sys.argv[3:]:
    name = rel.replace('/', '_')
    name = name[:-4] + '.o' if name.endswith('.cpp') else name[:-2] + '.o'
    obj = build / 'obj' / name
    dep = pathlib.Path(str(obj) + '.d')
    source = src / rel
    if obj.is_file() and not dep.is_file() and source.is_file():
        try:
            if source.stat().st_mtime <= obj.stat().st_mtime:
                print(rel)
        except OSError:
            pass
PY
)
if [ "${#LEGACY[@]}" -gt 0 ]; then
  log "indexing dependencies for ${#LEGACY[@]} existing objects (no recompilation)"
  if ! printf '%s\n' "${LEGACY[@]}" | xargs -P "$JOBS" -n 1 bash -c 'index_one "$1"' _; then
    echo "dependency indexing failed; see $BUILD/obj/*.d.log" >&2
    exit 1
  fi
fi

printf '%s\n' "${TU[@]}" > "$BUILD/.tu"
scan_report="$(python3 - "$SRC" "$BUILD" <<'PY'
import pathlib, sys
src, build = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
obj_dir = build / 'obj'

def obj_name(rel):
    name = rel.replace('/', '_')
    return name[:-4] + '.o' if name.endswith('.cpp') else name[:-2] + '.o'

def parse_deps(path):
    # make-style depfile: "target: prereq1 prereq2 \\" with continuations
    text = path.read_text(errors='replace').replace('\\\n', ' ')
    _, sep, rest = text.partition(':')
    return rest.split() if sep else None

tu = [line for line in (build / '.tu').read_text().splitlines() if line]
expected = {obj_name(rel) for rel in tu}

# translation units that left cmake/client-sources.cmake must leave too
removed = 0
for obj in sorted(obj_dir.glob('*.o')):
    if obj.name in expected:
        continue
    obj.unlink()
    dep = pathlib.Path(str(obj) + '.d')
    if dep.exists():
        dep.unlink()
    removed += 1
for dep in sorted(obj_dir.glob('*.o.d')):
    if not (obj_dir / dep.name[:-2]).exists():
        dep.unlink()

need = []
for rel in tu:
    obj = obj_dir / obj_name(rel)
    dep = pathlib.Path(str(obj) + '.d')
    if not obj.is_file() or not dep.is_file():
        need.append(rel)                      # never built, or built pre-.d
        continue
    prereqs = parse_deps(dep)
    if prereqs is None:
        need.append(rel)
        continue
    obj_mtime = obj.stat().st_mtime
    for prereq in prereqs:
        path = pathlib.Path(prereq)
        if not path.is_absolute():
            path = src / prereq               # sources are compiled from $SRC
        try:
            fresh = path.stat().st_mtime <= obj_mtime
        except OSError:
            fresh = False                     # a dependency disappeared
        if not fresh:
            need.append(rel)
            break
(build / '.needed').write_text('\n'.join(need) + ('\n' if need else ''))
report = f'{len(need)} of {len(tu)} translation units need compiling'
if removed:
    report += f'; {removed} orphan object(s) removed'
print(report)
PY
)" || { echo "freshness scan failed" >&2; exit 1; }
log "$scan_report"
mapfile -t NEED < "$BUILD/.needed"

if [ "${#NEED[@]}" -gt 0 ]; then
  log "compiling (jobs=$JOBS)"
  printf '%s\n' "${NEED[@]}" | xargs -P "$JOBS" -n 1 bash -c 'compile_one "$1"' _
  if compgen -G "$BUILD/obj/*.log" >/dev/null; then
    echo "compilation failed:" >&2
    for f in "$BUILD"/obj/*.log; do echo "--- $f" >&2; head -20 "$f" >&2; done
    exit 1
  fi
fi

# ------------------------------------------------------------------- link ----
dll="$BUILD/bin/skeet.dll"
if [ "${#NEED[@]}" -eq 0 ] && [ -f "$dll" ] && [ -f "$LJ_OUT/src/libluajit.a" ] && \
   [ -z "$(find "$BUILD/obj" -maxdepth 1 -name '*.o' -newer "$dll" -print -quit)" ] && \
   [ -z "$(find "$LJ_OUT/src/libluajit.a" -newer "$dll" -print -quit)" ]; then
  log "up to date: $dll (nothing to recompile or relink)"
  exit 0
fi

log "linking skeet.dll"
"$ZIG" c++ -target x86-windows-gnu -m32 -shared \
  -o "$BUILD/bin/skeet.dll" \
  "$BUILD"/obj/*.o "$LJ_OUT/src/libluajit.a" \
  -luser32 -lgdi32 -lntdll -lshell32 -lole32 -ladvapi32
rm -f "$BUILD/bin/miniz.lib"   # zig emits a stray import lib next to the DLL

python3 - "$BUILD/bin/skeet.dll" <<'PY'
import struct, sys
d = open(sys.argv[1], "rb").read()
e = struct.unpack_from("<I", d, 0x3c)[0]
machine = struct.unpack_from("<H", d, e + 4)[0]
optsz = struct.unpack_from("<H", d, e + 20)[0]
magic = struct.unpack_from("<H", d, e + 24)[0]
assert d[e:e + 4] == b"PE\0\0", "not a PE image"
assert machine == 0x14C, f"wrong machine {machine:#x}, expected i386"
assert magic == 0x10B, f"not PE32 ({magic:#x})"
print(f"OK  PE32 i386, {len(d):,} bytes")
PY
log "done: $BUILD/bin/skeet.dll"

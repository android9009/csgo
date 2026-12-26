# Skeet-hook-source -> skeet.dll (Linux cross-build)

Builds the Windows **x86 (32-bit)** client DLL of
[`makavtoJJ1/Skeet-hook-source`](https://github.com/makavtoJJ1/Skeet-hook-source)
on a plain Linux box, without MSVC and without LLVM-MinGW.

The upstream `build.ps1` / `CMakeLists.txt` pipeline expects Windows + Ninja +
LLVM-MinGW (`i686-w64-mingw32-clang`). Here every compiler role is played by
[`zig cc`](https://ziglang.org) (`-target x86-windows-gnu`), which ships an
LLVM 19 clang plus the mingw-w64 headers, d3d9, libc++ and the
`api-ms-win-crt-*` import libraries.

## Output

```
build/bin/skeet.dll            PE32, machine 0x14c (i386), DLL
build/bin/skeet.pdb            CodeView debug info
```

Exports (same two read-only entry points as upstream):

| export | meaning |
| --- | --- |
| `SkeetGetStatus` | `1` initializing, `2` ready, `3` init failed, `4` cleanup failed, `5` stopping, `6` stopped |
| `SkeetCopyStartupError` | copies the human-readable startup error into a caller buffer |

`DllMain` only spawns the worker thread; engine discovery, offsets, hooks and
the menu run after the loader lock is released, exactly as upstream.

## Requirements

* Linux x86_64 (tested on Debian 12)
* `curl`, `tar`, `xz`, `make`, `python3`
* CMake is **not** needed: `cmake/client-sources.cmake` is parsed directly for
  the authoritative source order.
* Network access — the script first tries `ziglang.org`, then falls back to
  the `ziglang` wheel on `pypi.org` (both sandbox-allowlisted here). Zig is
  installed into `skeet/.toolchain/` (git-ignored). To use an existing zig, set
  `ZIG=/path/to/zig`.

## Build

```sh
bash build-linux.sh          # run from this directory
```

The build is **incremental**: `build/obj/`, the LuaJIT archive and the DLL
survive between runs. Only translation units whose source or recorded header
dependencies (`-MMD` depfiles) are stale are recompiled, and an unchanged DLL
is not relinked:

```sh
bash build-linux.sh          # e.g. "1 of 906 translation units need compiling"
```

Objects from the older full-build driver are adopted without recompiling them:
the script generates their missing depfiles with the preprocessor (`-E`).
Compiler/flag changes invalidate the cache; editing only the build driver does
not. `CLEAN=1 bash build-linux.sh` explicitly wipes objects and LuaJIT for a
full rebuild. `JOBS=N` controls parallel work (the default is the CPU count).

Everything heavy lands outside git:

```
build/                  objects, dll, pdb          (.gitignore'd)
.toolchain/             zig install                (.gitignore'd)
```

## Toolchain notes / deviations from upstream

1. **Compiler**: `zig c++ -target x86-windows-gnu -m32` instead of
   `i686-w64-mingw32-clang++`. Flags mirror
   `cmake/llvm-mingw-x86.cmake`:
   `-msse2 -mfpmath=sse -ffp-contract=off -fno-fast-math -fms-extensions`.
   `/W4 /WX` is dropped because the sources are MSVC-`/W4`-clean only; the
   handful of clang-only warnings (`-Wcast-function-type-mismatch` on
   `GetProcAddress` casts, …) are silenced instead of patching call sites.
2. **LuaJIT**: `third_party/luajit/build_x86.py` drives the vendored Makefile
   with Windows-hosted tools. Under Linux the VM is generated 1:1 with the
   same invocations but a *Linux* host tool:

   ```sh
   make -C src libluajit.a BUILDMODE=static \
        CC="zig cc -target x86-windows-gnu -m32" \
        HOST_CC="zig cc -target x86-linux-musl" \
        HOST_SYS=Linux TARGET_SYS=Windows "TARGET_AR=ar rcs" \
        GIT_DEP= GIT_RELVER=true \
        "XCFLAGS=-DLUAJIT_ENABLE_LUA52COMPAT -DLUAJIT_UNWIND_INTERNAL"
   ```

   `HOST_SYS` must be **Linux**, otherwise the Makefile calls
   `host\minilua` / `host\buildvm` (Windows path separators) and cannot run
   them; `TARGET_SYS=Windows` still produces a PE/COFF `lj_vm.o`. The host
   buildvm must be 32-bit (`x86-linux-musl`), because LuaJIT aborts with
   `pointer size mismatch in cross-build` when the generator is 64-bit.
   `libluajit.a` is indexed with GNU `ar rcs` (the .a is a plain archive,
   consumed by zig's linker). Finally `skeet_layout.c` is compiled and
   appended exactly as the upstream Python script does.
3. **MSVC runtime**: the DLL imports `api-ms-win-crt-*.dll` (ucrt) from
   zig's mingw-w64 rather than `msvcrt.dll`. Any supported Windows 10/11 has
   the API-set DLLs; `_WIN32_WINNT` is 0x0A00.
4. **Two source edits** (both commented in the tree):
   * `src/skins/agent_receive.cpp` — clang 19 crashes the frontend
     (`exit 133`) on i386 for a `std::bit_cast` of a function pointer inside
     `bind_agent_model_receiver`; replaced with an equivalent `static_cast`
     producing the same 32-bit pattern.
   * the `constexpr AgentModelReceiveDescriptor` in the same file is declared
     static at namespace scope (the anonymous-namespace form triggers the same
     clang bug in some inlining contexts).
5. **Linker**: `zig c++ -shared` (lld). mingw-ld-only flags
   (`--exclude-all-symbols`, `--no-insert-timestamp`) are dropped; instead
   only the two intended exports are visible, and `--dynamicbase`/`--nxcompat`
   are on by default for the PE target.

## Verified

* 902 translation units from `cmake/client-sources.cmake` +
  `third_party/miniz/miniz.c` + `src/client/source_dll.cpp`
* final image: `PE32`, `IMAGE_FILE_MACHINE_I386`, 9 sections, exports
  `SkeetGetStatus` / `SkeetCopyStartupError`, imports `USER32`, `GDI32`,
  `ntdll`, `SHELL32`, `ole32`, `ADVAPI32`, `KERNEL32`, `api-ms-win-crt-*`
* **not** verified: runtime behaviour against a live CS:GO client — this
  environment is Linux-only and cannot launch the game.

## GitHub Actions artifacts

The repository workflow runs the same x86 cross-build and also compiles
`injector/build-linux.sh`. Its `skeet-windows-x86` artifact contains
`skeet.dll`, `skeet.pdb`, `skeet-loader.exe` and SHA-256 files for both
executables. A manual `publish_binaries` run can replace the committed files
in `skeet/binaries/`; ordinary pushes only produce the artifact.

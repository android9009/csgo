# Build instructions

## Requirements

- Visual Studio Build Tools 2026 with the v145 MSVC toolset
- Windows 10 SDK
- Rust 1.88.0 or newer

The C++ project must be built as **Release | x86**.

If you are using Visual Studio, make sure the selected configuration is **Release | x86**.

Add the 32-bit Rust target once (the DLL is x86):

```powershell
rustup target add i686-pc-windows-msvc
```

## Building

The server is embedded in the DLL: `server\rust-server` is a `staticlib`
(`neverlose_server.lib`) that the DLL links against, so the DLL no longer needs a
separate `neverlose-server.exe` running next to it. MSBuild invokes Cargo itself
through the `BuildRustServerLibrary` target, before the link step.

```powershell
msbuild neverlose.sln `
  /p:Configuration=Release `
  /p:Platform=x86 `
  /p:PlatformToolset=v145 `
  /m
```

Expected outputs:

```text
Release\neverlose.dll          (contains the HTTP + WSS backend)
server\rust-server\target\i686-pc-windows-msvc\release\neverlose_server.lib
```

The injector is not part of the solution any more: it is the GUI loader in
`loader/`, built with CMake (see below). Run the injector and the target
normally under the same Windows account, without elevation.

The loader is built **32-bit (Win32)** on purpose: `csgo.exe` and
`neverlose.dll` are 32-bit, and a 64-bit process cannot start a remote thread on
a 32-bit `kernel32!LoadLibraryW`. Both `loader/CMakePresets.json` and
`loader/src/Inject.cpp` enforce that, so a mismatched build refuses with a clear
message instead of patching the wrong bytes.

## Published files (`build/`)

The published download layout is the `build` folder of this branch, exactly as
`build.ps1` assembles it:

```text
build\injector.exe                      GUI loader
build\versions.json                     version catalog the loader and the cloud read
build\SHA256SUMS                        sha256 of both binaries
build\versions\current\neverlose.dll   the cheat DLL with the embedded server
build\versions\current\BUILD.txt       id, build time, source dll, sha256
```

Download `build\injector.exe` plus the `build\versions` folder, keep them
together, and run `injector.exe`. `build/` is a build output and stays in
`.gitignore`; the CI stages those five paths with `git add -f` after a green
build, so a local `pwsh -File build.ps1` produces the same folder without
publishing anything. Add a `-VersionId <id>` run to get another
`build\versions\<id>\` next to the published one.

## Embedded server

On injection the DLL maps its image, then calls `embedded_server::Start()`
(`neverlose/embedded_server.cpp`), which:

1. pins the DLL for the process lifetime (`GetModuleHandleExW` + `PIN`),
2. resolves the CS:GO install folder (Steam registry + `libraryfolders.vdf`, `NL_GAME_DIR` override) and uses `<CS:GO install>\nl` as the storage root,
3. calls `nl_server_start_loopback()` and waits for both listeners to bind.

Once it returns `true`, the same process serves:

- `http://127.0.0.1:30031` — the HTTP API the menu and `Requestor.cpp` use,
- `wss://127.0.0.1:30030` — the WebSocket endpoint `nl.bin`'s websocketpp client reaches through the `getaddrinfo` redirect.

TLS certificates are generated next to the DLL under `certs\` on first start, so
that folder must be writable (point `TLS_CERT` / `TLS_KEY` elsewhere otherwise).
The embedded variant has no idle timeout (`NL_IDLE_TIMEOUT_SECS=0` default), so it
stays up while the game finishes loading. Override with `NL_IDLE_TIMEOUT_SECS=<seconds>`,
`NL_CLOUD_PATH`, `TLS_CERT`, `TLS_KEY` if needed.

Failure handling: if the backend cannot bind (port taken by the standalone
`neverlose-server.exe`, missing `i686-pc-windows-msvc` target, storage error),
`MainThread` logs the Rust-side reason, releases the mapped image and shows a
message box instead of continuing into `fix_dump()`.

Shutdown: `on_process_exit()` calls `embedded_server::Stop()`, which only flags the
Rust runtime. Never wait for the runtime from `DllMain`. A host that needs to wait
can call the exported `nl_server_wait_stopped(timeout_ms)` from a normal thread.

The standalone binary still builds (`cargo run` in `server\rust-server`) and is
useful for editing configs without the game; it binds the same ports, so do not
run both at once.

## Loader (`injector.exe`)

`loader/` is the GUI loader (Win32 + D3D11 + Dear ImGui). It downloads the DLL
from the configured git ref, verifies it, starts CS:GO if needed and injects.
The old console `injector/` project was removed; `loader/` replaced it.

One-shot build:

```powershell
pwsh -File build.ps1
```

It runs MSBuild (DLL, which itself runs Cargo for the embedded server), CMake
(loader, output renamed to `injector.exe`) and assembles:

```text
build\injector.exe
build\versions.json
build\versions\current\neverlose.dll
build\versions\current\BUILD.txt      # id, label, build time, source dll, sha256
```

Every build gets its own folder under `build\versions\`; `injector.exe` finds
them next to itself and lists them as selectable branches in the product card.
`build\SHA256SUMS` pins `versions\<id>\neverlose.dll` and `injector.exe`.

If a `neverlose.dll` also sits directly next to `injector.exe` and its sha256
matches the catalog entry, the loader uses that copy and skips the download.

### Version catalog

`versions.json` (bundled in `loader/data/`, published as `build/versions.json`)
is the only place that decides what can be downloaded:

```json
{
  "repo": "android9009/csgo",
  "default_ref": "arena/0a43ddaf-csgo",
  "manifest_url": "https://github.com/android9009/csgo/raw/arena/0a43ddaf-csgo/build/versions.json",
  "injector": { "path": "injector.exe", "sha256": "…64 hex…" },
  "versions": [
    {
      "id": "current",
      "name": "Current branch",
      "ref": "arena/0a43ddaf-csgo",
      "path": "build/versions/current/neverlose.dll",
      "sha256": "…64 hex…",
      "build_date": "2026-12-25",
      "notes": "- what changed"
    }
  ]
}
```

- `id` is the folder name under `versions\` and the key the loader persists the
  selection against. `[A-Za-z0-9._-]` only.
- `ref` + `path` build the download URL
  `https://github.com/<repo>/raw/<ref>/<path>`. Missing either one marks the
  entry local-only; it still shows up if `versions\<id>\neverlose.dll` exists.
- `sha256` is optional. With it, a mismatch deletes the file and fails the
  launch; without it, the loader says the build is unverified instead of
  pretending otherwise.
- `notes` are shown in the changelog area of the product card.
- the top-level `injector` block records the published `injector.exe` and its
  hash; the loader ignores it for now, it exists so a self-update can verify
  what it fetched.

The loader reads the bundled `versions.json` first, then merges a remote refresh
(same file, fetched in the background) and re-scans `versions\` for local builds.

### Launch pipeline

1. resolve the selected version: local `versions\<id>\neverlose.dll`, else
   `neverlose.dll` next to `injector.exe` when its hash matches the entry, else
   download from the catalog URL (progress shown in the panel),
2. verify `sha256` when the manifest publishes one (only a file this run
   downloaded is deleted on mismatch; a hand-placed DLL stays),
3. locate CS:GO (registry → `libraryfolders.vdf` → `steamapps\common` scan →
   `NL_GAME_DIR` override),
4. write `<CS:GO install>\nl\loader.txt` with version/ref/url/target, so the
   folder itself records what was loaded and from where,
5. start `csgo.exe -steam -insecure` when the game is not running yet,
6. inject `LoadLibraryW` (with `ntdll!NtOpenFile` restored in the target first).

Failures stay on screen with the exact reason (404, hash mismatch, game folder
not found, injection error); nothing is silently retried.

Cloud storage moved: it is `<CS:GO install>\nl`
(`steamapps\common\Counter-Strike Global Offensive\nl`). `NL_CLOUD_PATH`
overrides it for both the DLL and the loader.

## Official releases

Official release binaries are built by GitHub Actions from the public source repository.

Each GitHub release includes `build/SHA256SUMS` with the hashes of the
CI-produced artifacts (`versions/current/neverlose.dll` and `injector.exe`).

Local builds are useful for auditing, modifying, or running your own copy of the project. They are not currently guaranteed to be byte-for-byte identical to the official GitHub Actions release artifacts.

## Menu resizing

Drag the sidebar's right divider to adjust its width, or the bottom-right grip
to resize the whole menu. The sidebar can narrow to 128 px at 100% UI scale.
Right-click either grip to smoothly restore the default width or menu size,
respectively.
Both handles brighten in the current theme on hover and drag; the cursor stays
a normal arrow. Close the menu to save its sizes with its position in the
server profile's type 7 state. The layout is shared across named configs;
right-click resets are saved as defaults.

## Server notes

All Neverlose configs, scripts, styles, and language files are stored in `nl` inside the CS:GO install folder (`steamapps\common\Counter-Strike Global Offensive\nl`). Override with `NL_CLOUD_PATH`; the standalone backend falls back to `nl` next to `neverlose-server.exe`.

You do not need a PostgreSQL database.

## Notes

This project, especially the server, has been a massive pain to get working properly.

Me and spiny nuggie have probably lost a few years of our lives fixing this thing, but it is finally in a usable state.

https://gs.femboy.tw  
https://gitlab.com/luvettee/femboylose

Thanks for helping us hit a peak of **5k users** ❤️

Refer to the `LICENSE` file for the license disclaimer.

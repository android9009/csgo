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
Release\injector.exe
server\rust-server\target\i686-pc-windows-msvc\release\neverlose_server.lib
```

Place `neverlose.dll` and `injector.exe` in the same folder before running.
Run the injector and target normally under the same Windows account, without elevation.

## Embedded server

On injection the DLL maps its image, then calls `embedded_server::Start()`
(`neverlose/embedded_server.cpp`), which:

1. pins the DLL for the process lifetime (`GetModuleHandleExW` + `PIN`),
2. resolves `<folder of neverlose.dll>\nl_cloud` as the storage root,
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

## Official releases

Official release binaries are built by GitHub Actions from the public source repository.

Each GitHub release includes `SHA256SUMS.txt` with the exact source commit and the hashes of the CI-produced artifacts.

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

All Neverlose configs, scripts, styles, and language files are stored in the `nl_cloud` folder next to `neverlose.dll` (or next to `neverlose-server.exe` when the standalone backend is used).

You do not need a PostgreSQL database.

## Notes

This project, especially the server, has been a massive pain to get working properly.

Me and spiny nuggie have probably lost a few years of our lives fixing this thing, but it is finally in a usable state.

https://gs.femboy.tw  
https://gitlab.com/luvettee/femboylose

Thanks for helping us hit a peak of **5k users** ❤️

Refer to the `LICENSE` file for the license disclaimer.

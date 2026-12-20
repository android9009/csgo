# Build instructions

## Requirements

- Visual Studio Build Tools 2026 with the v145 MSVC toolset
- Windows 10 SDK
- Rust 1.88.0 or newer with the `i686-pc-windows-msvc` target

Install the Rust target once before building:

```powershell
rustup target add i686-pc-windows-msvc
```

The C++ project must be built as **Release | x86**. The Rust backend is built as a 32-bit MSVC static library and linked into the DLL. MSBuild invokes Cargo automatically; no separate server executable is needed. Run the build from Visual Studio or a Visual Studio Developer PowerShell/Command Prompt so Cargo can find the matching MSVC tools.

If you are using Visual Studio, make sure the selected configuration is **Release | x86**.

## Building

Build the C++ solution:

```powershell
msbuild neverlose.sln `
  /p:Configuration=Release `
  /p:Platform=x86 `
  /p:PlatformToolset=v145 `
  /m
```

To build just the Rust static library manually:

```powershell
cd server\rust-server
cargo build --lib --release --locked --target i686-pc-windows-msvc
cd ..\..
```

Expected outputs:

```text
Release\neverlose.dll
Release\injector.exe
server\rust-server\target\i686-pc-windows-msvc\release\neverlose_server.lib (link-time input; do not deploy separately)
```

Place `neverlose.dll` and `injector.exe` in the same folder before running. The DLL starts the backend itself and creates `nl_cloud` beside the DLL as needed.
Run the injector and target normally under the same Windows account, without elevation.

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

The Rust backend is statically linked into `neverlose.dll` and starts from the DLL's worker thread before the client hooks are installed. It keeps the existing loopback endpoints: WSS on `127.0.0.1:30030` and HTTP on `127.0.0.1:30031`. Both ports must be available; a bind failure is reported during startup. The DLL is pinned until the target process exits so its Rust worker code cannot be unloaded while active.

Configs, scripts, styles, language files, settings, and avatar data are stored in `nl_cloud` beside `neverlose.dll`. Generated TLS certificate files are stored in `certs` beside the DLL. No separate `neverlose-server.exe` or PostgreSQL database is required.

## Notes

This project, especially the server, has been a massive pain to get working properly.

Me and spiny nuggie have probably lost a few years of our lives fixing this thing, but it is finally in a usable state.

https://gs.femboy.tw  
https://gitlab.com/luvettee/femboylose

Thanks for helping us hit a peak of **5k users** ❤️

Refer to the `LICENSE` file for the license disclaimer.

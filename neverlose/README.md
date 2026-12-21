# Build instructions

The Rust backend is linked into `neverlose.dll` as an x86 static library. The DLL starts a loopback-only backend before loading the module; no separate server executable is required. Data is stored in `nl_cloud` beside the DLL. Ports 30030 and 30031 must be available.

## Requirements

- Visual Studio Build Tools 2026, MSVC v145, Windows 10 SDK
- Rust 1.88+ and the `i686-pc-windows-msvc` target

```powershell
rustup target add i686-pc-windows-msvc
msbuild neverlose.sln /m /p:Configuration=Release /p:Platform=x86 /p:PlatformToolset=v145
```

Expected files: `Release\neverlose.dll` and `Release\injector.exe`. Keep them together. Run the injector and target under the same Windows account. Build failures include missing Rust target, unavailable ports at runtime, and missing dependencies; see build output or the server startup error.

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

All Neverlose configs, scripts, styles, and language files are stored next to `neverlose-server.exe` in the `nl_cloud` folder.

You do not need a PostgreSQL database.

## Notes

This project, especially the server, has been a massive pain to get working properly.

Me and spiny nuggie have probably lost a few years of our lives fixing this thing, but it is finally in a usable state.

https://gs.femboy.tw  
https://gitlab.com/luvettee/femboylose

Thanks for helping us hit a peak of **5k users** ❤️

Refer to the `LICENSE` file for the license disclaimer.

# Build instructions

## Requirements

- Visual Studio 2022 (17.x) with the v143 MSVC toolset (Desktop C++ workload)
- Windows 10 SDK
- Rust 1.88.0 or newer

The C++ project must be built as **Release | x86**.

PostBuild сам собирает Rust-сервер (`cargo build --release --locked`) и кладёт
`nl_server.exe` рядом с DLL, если `cargo` есть в `PATH`; без Rust сборка DLL
проходит, сервер потом скачает инжектор.

If you are using Visual Studio, make sure the selected configuration is **Release | x86**.

## Building

## Как это работает у пользователя

Rust-сервер (`nl_server.exe`) лежит в релизе `nightly` этого репозитория, а DLL
и инжектор собираются локально. Если рядом с DLL/инжектором сервера нет, инжектор
сам тянет его из релиза (`releases/latest/download/nl_server.exe`) в
`%LOCALAPPDATA%\neverlose`, запускает скрыто — и только потом инжектит DLL.
Если сервер уже лежит рядом с DLL (его кладёт PostBuild локальной сборки),
ничего не качается.

## Готовая сборка из CI

Каждый push собирается на `windows-latest` (MSVC v143, Release x86). Готовые
`neverlose.dll`, `injector.exe`, `nl_server.exe` (Rust-сервер, запускается
инжектором автоматически) и `nl_cloud/libraries` лежат в артефакте
**neverlose-release** последнего прогона: вкладка *Actions* → нужный прогон →
раздел *Artifacts*. Локально MSVC не нужен.

Релиз `nightly` содержит только `nl_server.exe` — остальное собирается из
репозитория (в артефакте CI лежит полный комплект).

## Локальная сборка

Build the C++ project:

```powershell
msbuild neverlose.sln `
  /p:Configuration=Release `
  /p:Platform=x86 `
  /p:PlatformToolset=v143 `
  /m
```

Build the Rust server:

```powershell
cd server\rust-server
cargo build --release --locked
cd ..\..
```

Expected outputs:

```text
Release\neverlose.dll
Release\injector.exe
server\rust-server\target\release\neverlose-server.exe
```

Place all three files in the same folder before running.

## Official releases

Official release binaries are built by GitHub Actions from the public source repository.

Each GitHub release lists the exact source commit used for the build and includes `SHA256SUMS.txt` so you can verify that the downloaded files match the CI-produced artifacts.

Local builds are useful for auditing, modifying, or running your own copy of the project. They are not currently guaranteed to be byte-for-byte identical to the official GitHub Actions release artifacts.

## Server notes

All Neverlose configs, scripts, styles, and language files are stored next to `neverlose-server.exe` in the `nl_cloud` folder.

You do not need a PostgreSQL database.

## Notes

This project, especially the server, has been a massive pain to get working properly.

Me and spiny nuggie have probably lost a few years of our lives fixing this thing, but it is finally in a usable state.

https://gs.femboy.tw  
https://git.femboy.tw/users/root/

Thanks for helping us hit a peak of **5k users** ❤️

Refer to the `LICENSE` file for the license disclaimer.
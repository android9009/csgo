# neverlose — клиент Neverlose x86 с встроенным Rust-сервером

Репозиторий содержит исходники и сборку Windows-клиента **neverlose.dll**
(32-бит) с встроенным Rust-бэкендом. Прежнее содержимое других проектов
(`skeet/`, `fatality/`, `rust/`) удалено — остался только Neverlose.

## Структура

| Путь | Что это |
|---|---|
| `neverlose/neverlose.sln` | решение MSBuild (Release x86, MSVC v145) |
| `neverlose/neverlose/` | исходники клиента |
| `neverlose/server/` | Rust-сервер, линкуется в DLL как x86-статическая библиотека |
| `neverlose/injector/` | исходники инжектора (`injector.exe`) |
| `neverlose/detours/`, `neverlose/phnt/`, `neverlose/libraries/` | вендоренные библиотеки |
| `neverlose/dist/` | собранные `neverlose.dll`, `injector.exe`, `SHA256SUMS` |
| `neverlose/tools/` | вспомогательные скрипты |
| `.github/workflows/neverlose-build.yml` | сборка на Windows-раннере GitHub Actions |

## Сборка

Требования: Visual Studio Build Tools 2026 (MSVC v145, Windows 10 SDK),
Rust 1.88+ с целью `i686-pc-windows-msvc`.

```powershell
rustup target add i686-pc-windows-msvc
msbuild neverlose/neverlose.sln /m /p:Configuration=Release /p:Platform=x86 /p:PlatformToolset=v145
```

Ожидаемые файлы: `Release\neverlose.dll` и `Release\injector.exe` — держать
вместе, запускать под одним Windows-аккаунтом.

## Как это работает

- Rust-бэкенд встроен в `neverlose.dll` статической библиотикой; перед
  загрузкой модуля DLL поднимает loopback-only сервер (нужны порты 30030
  и 30031), отдельный серверный exe не требуется.
- Данные хранятся в папке `nl_cloud` рядом с DLL (PostgreSQL не нужен):
  конфиги, скрипты, стили, языковые файлы.
- CI собирает релиз из исходников и кладёт в ветку артефакты с
  `SHA256SUMS.txt` (хеш + исходный коммит).

Подробнее — в `neverlose/README.md` и `neverlose/BINARY-NOTE.md`.

> Сборка и тесты выполняются без игры; локальные сборки не гарантируют
> байт-в-байт совпадение с официальными артефактами GitHub Actions.

# skeet — восстановленный клиент Skeet для CS:GO (x86)

Репозиторий содержит исходники и сборку Windows-клиента **skeet.dll** (32-битная
CS:GO). Всё остальное содержимое прежней ветки (Lua-скрипты CS2, `cs2 file/`,
иконки, отчёты по сигнатурам) удалено.

## Структура

| Путь | Что это |
|---|---|
| `skeet/include/`, `skeet/src/` | исходники клиента (C++20, 904 TU) |
| `skeet/third_party/` | вендоренные LuaJIT и miniz |
| `skeet/cmake/` | `client-sources.cmake` (порядок TU), конфиги тулчейнов |
| `skeet/CMakeLists.txt`, `CMakePresets.json` | сборка под Windows (MSVC / LLVM-MinGW) |
| `skeet/build.ps1` | Windows-скрипт сборки |
| `skeet/build-linux.sh` | кросс-сборка на Linux через `zig cc -target x86-windows-gnu -m32` |
| `skeet/binaries/` | собранные `skeet.dll`, `skeet-loader.exe`, sha256 |
| `skeet/injector/` | исходники лоадера и его проверки |
| `skeet/tools/` | `check_pe.py` и тесты (`tools/tests/`) |
| `skeet/assets/` | иконки категорий меню |
| `skeet/docs/`, `*.md` | описания сборки, портирования и оптимизаций |
| `skeet/visuals-preview/` | браузерный превью VISUALS/MISC (не участвует в сборке) |
| `.github/workflows/build.yml` | сборка DLL на Linux-раннере через `build-linux.sh` |

## Сборка

Linux (то, что гоняют в CI):

```sh
cd skeet
bash build-linux.sh            # результат: build/bin/skeet.dll + skeet.pdb
python3 tools/check_pe.py build/bin/skeet.dll
```

Сборка инкрементальная: повторный запуск пересобирает только изменённые
`.cpp` и зависимости по `-MMD`, а без изменений пропускает и компиляцию, и
линковку. Старые объекты без dep-файлов индексируются через препроцессор, без
повторной компиляции; `CLEAN=1` — явная полная пересборка. Лоадер собирается
тем же Zig:

```sh
ZIG="$PWD/.toolchain/zig-install/zig" \
  bash injector/build-linux.sh build/bin/skeet-loader.exe
```

Подробнее — в `skeet/BUILD-LINUX.md`.

Windows:

```powershell
cd skeet
./build.ps1
```

Подробности — в `skeet/BUILD-LINUX.md`, `skeet/PORTING.md`,
`skeet/injector/README.md`.

> DLL в игре не проверялась: сборка и тесты выполняются без CS:GO.

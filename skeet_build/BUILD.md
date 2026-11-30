# Сборка skeet_client.dll из исходников — рецепт для агента

Результат: Windows x86 32-битная DLL `skeet_client.dll` (base `0x10000000`,
экспорты `SkeetCopyStartupError` + `SkeetGetStatus`). Сборка **детерминирована**:
одинаковые флаги → одинаковые байты (проверено повторными сборками, эталон —
коммит с DLL в истории ветки).

## Что исходник

- `skeet_build/fixed-source/` в этом репо = `makavtoJJ1/Skeet-hook-source` @ `972cbaf`
  + применённый патч `skeet_build/source_build_patch.txt` (3 rage-фикса + тулчейн-фиксы).
- Работаем с `fixed-source/` как есть. Если хочется пересобрать патч —
  `git clone https://github.com/makavtoJJ1/Skeet-hook-source` (_checkout на `972cbaf`)
  и `git apply source_build_patch.txt`.

## Среда

Linux x86_64, Python 3.10+. Нужен доступ к pypi.org.

```bash
python3 -m venv /home/user/csgo/.venv-tc
/home/user/csgo/.venv-tc/bin/pip install ziglang==0.17.1 cmake ninja
```

zig 0.17.1 заменяет LLVM-MinGW: это clang 22 + lld, умеет кросс на Windows и
линковаться статически. В venv появляется `python-zig` (= `python -m ziglang`),
`cmake`, `ninja`. **Никакого настоящего mingw ставить не нужно.**

## Тулчейн в /tmp/tc

Копируем buildkit из репо (обёртки-эмуляторы LLVM-MinGW поверх zig):

```bash
mkdir -p /tmp/tc
cp -a skeet_build/buildkit/. /tmp/tc/
chmod +x /tmp/tc/bin/*
```

`/tmp/tc/bin/`:
| файл | что делает |
|---|---|
| `i686-w64-mingw32-clang.exe` | `zig cc -target x86-windows-gnu` |
| `i686-w64-mingw32-clang++.exe` | `zig c++ -target x86-windows-gnu` |
| `i686-w64-mingw32-windres.exe` | `zig rc` |
| `llvm-ar.exe`, `llvm-ranlib.exe` | `zig ar` / `zig ranlib` (**без** `--target`) |
| `host-cc` | `zig cc -target x86-linux-musl -static` — хост-тулзы LuaJIT (32-бит musl) |
| `mingw32-make.exe` | любой GNU make (`/usr/bin/make`) |

Важные детали (запечены в `zig-wrapper.sh`, но знать надо):

- zig принимает `-target` (ОДНО дефисом), а не `--target`.
- Тройка для 32-битного x86 в zig — **`x86-windows-gnu`**. Zig НЕ знает
  вендор `w64`, поэтому CMake-овский `-target i686-w64-windows-gnu` обёртка
  **выбрасывает** и подставляет свою. Имя `i686` в zig тоже не валидно (арх = `x86`).
- `HOST_CC=/tmp/tc/bin/host-cc` захардкожен в `third_party/luajit/build_x86.py`
  (часть патча) — **тулчейн должен лежать именно в /tmp/tc** (или править строку).

## Конфигурация

```bash
export PATH=/home/user/csgo/.venv-tc/bin:$PATH
cmake -S <SRC> -B /tmp/skeet-build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=<SRC>/cmake/llvm-mingw-x86.cmake \
  -DSKEET_LLVM_MINGW_ROOT=/tmp/tc \
  -DCMAKE_BUILD_TYPE=Release \
  -DSKEET_COMPILE_JOBS=2 -DSKEET_LINK_THREADS=2 \
  -DCMAKE_CXX_FLAGS="-m32 -msse2 -mfpmath=sse -ffp-contract=off -fno-fast-math -fomit-frame-pointer -static"
```

`<SRC>` = `skeet_build/fixed-source` (или свой клон с патчем).

Пояснения:
- `CMAKE_BUILD_TYPE=Release` → `-O3` (как в эталоне).
- `-fomit-frame-pointer` — **обязателен**: zig по умолчанию даёт
  `-fno-omit-frame-pointer`, а загрузчик требует upstream-овую форму экспортов.
- `-static` передаётся через `CMAKE_CXX_FLAGS` (НЕ через target_link_options):
  драйвер zig lld требует `-static` ДО `-shared`, а CMake вешает target-опции
  после `-shared`.
- C-файлы получают флаги из `CMAKE_C_FLAGS_INIT` самого toolchain-файла
  (`-m32 -msse2 -mfpmath=sse -ffp-contract=off -fno-fast-math`) — `-DCMAKE_C_FLAGS`
  НЕ передавать (в эталоне не передавали).
- `SKEET_COMPILE_JOBS=2` — job pool ninja: максимум 2 параллельных компиляции.
  Это намеренно (память), сборка ~25 мин — так и задумано.
- Конфигурация занимает ~2 мин (try-compile под zig медленный) — это нормально.

## Сборка

```bash
ninja -C /tmp/skeet-build skeet_client
```

- ninja буферизует вывод; живость проверять так:
  `find /tmp/skeet-build -name '*.obj' | wc -l` (растёт до ~900).
- Если процесс убили по таймауту — просто перезапустить ту же команду ninja
  (кэш obj цел, продолжит с места).

## Результат и проверка

```bash
ls -la /tmp/skeet-build/bin/skeet_client.dll
```

- PE32, machine `0x14c` (i386), ImageBase `0x10000000`.
- Экспорты: `SkeetCopyStartupError`, `SkeetGetStatus`.
- Размер эталона (коммит `75d8c35`): **5 736 960 байт**; при совпадении флагов
  байты должны совпасть побайтово (сравнивать: `sha256sum` против
  `git cat-file blob <sha-of-DLL>` из ветки).

## Частые ошибки

| симптом | причина / лечение |
|---|---|
| `error: unknown architecture: 'i686'` | тройка не нормализована; должен стоять `x86-windows-gnu` |
| `info: available architectures: ...` | zig не распознал `-target <value>` — см. выше |
| `error: the -ta option is unsupported` | `--target` (два дефиса) засветился в `zig rc`; обёртка не должна пропускать его |
| PEP 668 `externally-managed-environment` при pip | ставить в venv, не в system python |
| `CMake was unable to find ... Ninja` | venv-бинарники не в PATH (нужен `export PATH=<venv>/bin:$PATH`) |
| LuaJIT: `HOST_CC ... not found` | тулчейн не в `/tmp/tc` (путь захардкожен в build_x86.py) |
| линк: ошибка порядка `-shared`/`-static` | `-static` должен быть в CMAKE_CXX_FLAGS, не в link options |
| `failed to rename ... FileNotFound` при `-fsyntax-only` | zig баг; делать реальный `-c`, а не `-fsyntax-only` |

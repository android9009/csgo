# fatality injector (Fast-style)

Инжектор в стиле [Fast-Injector](https://github.com/slipptech-tech/Fast-Injector)
(выбор процесса, выбор dll, кнопка Inject), но на чистом Win32 без
DX11/ImGui — ноль зависимостей, один exe.

Ядро — классика, как у Fast:
`OpenProcess → VirtualAllocEx → WriteProcessMemory(путь) →
CreateRemoteThread(LoadLibraryW) → WaitForSingleObject → отчёт`.

Плюсы к базе:

- `SeDebugPrivilege` включается автоматически (запускать от админа);
- проверка разрядности dll ↔ процесса (x86↔x64 не полетит молча);
- список процессов обновляется каждые3 с (выбор сохраняется);
- каждый инжект пишется в `injector.log` рядом с exe;
- двойной клик по процессу = инжект.

## Сборка

```bat
cmake -G "Visual Studio 17 2022" -A x64 -B build
build\fatality_injector.sln   :: Release | x64
```

Или одной командой (как здесь собирается):

```sh
python3 -m ziglang c++ -std=c++17 -O2 -target x86_64-windows-gnu \
    -lcomdlg32 -ladvapi32 -lgdi32 -Wl,--subsystem,windows \
    -o fatality/dist/fastinjector.exe fatality/injector/src/main.cpp
```

## Использование

1. Запустить **от админа**, запустить игру.
2. Выбрать процесс (cs2.exe) в списке.
3. **Browse…** → `fatality_loader.dll`.
4. **Inject** → статус `OK: dll загружена в pid ...`, дальше смотреть
   `mapper.log` (его пишет сам лоадер).

## Честно

- это LoadLibrary-инжект: если игра/антивирус его отсекает — статус покажет
  `LoadLibrary вернул NULL`, тогда нужен manual map (у тебя уже есть
  `rust/injector`);
- инжект в онлайн-игру = риск бана на тебе; обход античита здесь не делается.

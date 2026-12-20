# fatality

Маппер: юзерский UNPK-дамп (`.bin`) → запускаемый `.dll`. Основной тул —
C++-проект `mapper/` (исходники, сборка через Visual Studio/CMake), плюс
Python-референс `tools/map_bin.py` (вывод байт-в-байт совпадает).

## Структура

| Путь | Что |
|---|---|
| `mapper/` | исходники маппера-тула (C++17): `src/`, `CMakeLists.txt`, README со сборкой через `mapper.sln` |
| `src/` | **лоадер-DLL** (`loader.cpp`): вшитый payload маппится при загрузке, лог → `mapper.log` |
| `build.sh` | пайплайн: `dumps.rar` → `map_bin.py` → `.incbin` → `dist/fatality_loader.dll` |
| `tools/map_bin.py` | референс-версия маппера на Python — тот же байтовый выход |
| `dumps.rar` | юзерский дамп (tracked); распаковывается в `payload/` |
| `dist/` | `mapper.exe`, `fatality.dll` (регион 5), `fatality_loader.dll` (со вшитым payload, ~103 МБ — в git не идёт) |
| `payload/` | промежуточные бинарники (в git не идут) |

## Использование

```sh
# --list: таблица регионов UNPK
python3 tools/map_bin.py cs2_658397.bin --list

# авто-выбор региона fatality → dll
python3 tools/map_bin.py cs2_658397.bin -o dist/fatality.dll

# ребейс на чистый базис (перенос указателей + .reloc)
python3 tools/map_bin.py cs2_658397.bin --base 0x180000000 -o dist/fatality_rb.dll
```

То же самое делает `dist/mapper.exe` (те же флаги); свой экземпляр —
см. `mapper/README.md`:

```bat
cmake -G "Visual Studio 17 2022" -A x64 -B build
build\mapper.sln   &:: открыть в VS, собрать Release|x64
```

## Что делает с бинарником

1. парсит контейнер **UNPK** (заголовок + таблица регионов в хвосте файла);
2. находит регион Fatality (строка `fatality.win` — регион 5, 103 МБ);
3. чинит PE: `CheckSum=0`, DLL-флаги, `.dump` → `.text` RWX,
   entry `0x1000`, ImageBase `0x1f3841ff000` (оригинальный);
4. при `--base` — переносит внутренние u64-указатели и собирает `.reloc`;
5. пишет `.dll` (контент — байт-в-байт память из дампа).

Без `-o` результат — `region<N>.dll` в текущем каталоге; `--all` + `-d`
извлекает все регионы.

## Лоадер-DLL («маппер в длл»)

```sh
./build.sh     # dumps.rar → map_bin.py → .incbin → dist/fatality_loader.dll
```

`src/loader.cpp` — DLL со **вшитым** payload (самодаточен, как `discord.dll`
для `rust/injector`). При загрузке, в отдельном потоке:

1. `VirtualAlloc` → копия заголовков и секций;
2. фиксап внутренних u64-указателей, если база не совпала с `0x1f3841ff000`;
3. протекты по секциям (`.text` → RWX) + `FlushInstructionCache`;
4. вызов `entry(image, DLL_PROCESS_ATTACH, NULL)`.

Каждый шаг — строка в `mapper.log` рядом с DLL (тег `[MAP]`).
Выход ~103 МБ: в git/на GitHub (лимит 25 МБ) не идёт — собирается локально.

## Честно

- дамп — состояние «в памяти»: релоки применены, IAT разведена — чинится,
  но anti-dump/integrity платного чита может не дать стартовать;
- dll сам в игру не загружается — его должен замапить загрузчик
  (инжектор отдельно, по договорённости его здесь нет);
- в игре здесь не протестируешь — тест на твоей стороне, дальше по логу;
- чужой платный продукт: рип = юридические и ban-риски на тебе.

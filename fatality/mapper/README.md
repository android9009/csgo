# mapper — UNPK-дамп (.bin) → запускаемый .dll

Исходники маппера (C++17, без зависимостей). Тот же функционал, что и
`tools/map_bin.py`, только в виде нормального проекта со сборкой.

## Сборка через Visual Studio (sln)

```bat
cmake -G "Visual Studio 17 2022" -A x64 -B build
build\mapper.sln        :: открыть в VS, собрать Release|x64
```

Либо просто в Visual Studio: **File → Open Folder** → папка `fatality/mapper`
(VS сам подхватит CMakeLists.txt и даст кнопку сборки).

## Линукс / проверка

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Использование

```bat
mapper.exe dumps\cs2_658397.bin --list                :: таблица регионов
mapper.exe dumps\cs2_658397.bin -o fatality.dll       :: авто-выбор региона fatality
mapper.exe dumps\cs2_658397.bin --region 5 -o out.dll :: конкретный регион
mapper.exe dumps\cs2_658397.bin --base 0x180000000 -o out.dll :: ребейс + .reloc
```

Без `-o` пишет `region<N>.dll` в текущий каталог; `--all` + `-d dir`
извлекает все регионы в каталог.

Что делает с бинарником:

1. парсит контейнер **UNPK** (заголовок + таблица регионов в хвосте);
2. находит регион Fatality (строка `fatality.win`) или берёт `--region N`;
3. чистит PE-заголовок: `CheckSum=0`, DLL-флаги, секция `.dump` → `.text` RWX;
4. при `--base` — переносит все внутренние u64-указатели на новый
   ImageBase и собирает `.reloc`-таблицу (образ становится волевым);
5. пишет готовый `.dll`.

Python-референс `tools/map_bin.py` выдаёт байт-в-байт то же самое.

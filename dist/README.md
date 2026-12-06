# skeet.dll (prebuilt)

Готовая сборка из ветки `arena/6416c848-csgo` (путь в репозитории — `dist/`).

```
skeet.dll          PE32, machine 0x14c (i386), 5 331 968 байт
skeet-loader.exe   PE32, machine 0x14c (i386),   226 304 байт
cs2_collect.exe    PE32+, machine 0x8664 (x64),  274 944 байт
```
Экспорты: `SkeetGetStatus`, `SkeetCopyStartupError`. Инжектится в `csgo.exe`
(32-бит) как обычная клиентская DLL.

## cs2_collect.bat — то же самое без exe

Обычный батник: двойной клик, ничего компилировать и разрешать не надо.
По умолчанию копирует **только те 25 файлов, что нужны для чита**, — лишнее из
`game\bin\win64` не тащит.

Берёт файлы из `game\bin\win64` — это папка CS2, легаси CS:GO (`csgo.exe`,
`bin\`, `csgo\bin\`) туда не попадает по определению, поэтому 32-битные файлы
не подмешиваются.

```bat
cs2_collect.bat                       :: только 25 нужных файлов (по умолчанию)
cs2_collect.bat --all                 :: всё из game\bin\win64, кроме редистрибутивов
cs2_collect.bat "<папка игры>"
cs2_collect.bat "<папка игры>" "D:\cs2 files"
```

Можно перетащить папку игры на файл. Если путь по умолчанию не найден — сам
перебирает диски (`SteamLibrary`, `Program Files (x86)\Steam`, `Steam`).

Что копируется по умолчанию (ядро): `client.dll`, `engine2.dll`,
`schemasystem.dll`, `tier0.dll`, `animationsystem.dll`, `networksystem.dll`,
`vphysics2.dll`, `materialsystem2.dll`, `shaderapidx11.dll`, `scenesystem.dll`,
`rendersystemdx11.dll`, `panorama.dll`, `panoramauiclient.dll`,
`resourcesystem.dll`, `filesystem_stdio.dll`, `soundsystem.dll`, `particles.dll`,
`meshsystem.dll`, `pulse_system.dll`, `matchmaking.dll`, `server.dll`, `host.dll`,
`steamnetworkingsockets.dll`, `libsteam_api64.dll`, `cs2.exe`. Плюс индексы
`game\csgo\pak01_dir.vpk` и `game\core\pak01_dir.vpk` (для схем) и
`report.txt` со списком и источником. С ключом `--all` копируется всё из
`game\bin\win64`, кроме редистрибутивов (`d3dcompiler_47`, `vcruntime140*`,
`msvcp140*`, `concrt140`, `ucrtbase`, `steam_api64`, `d3dx9_43`, `xinput1_3`).

Отличие от `.exe`: батник различает клиенты **по папке**, а не по PE-заголовку.
Проверять `Machine 0x8664` умеет только `cs2_collect.exe`; если нужна
гарантия, что файл действительно 64-битный PE32+, запускай exe с `--core`.


## cs2_collect.exe — файлы CS2 для реверса

В папке установки `Counter-Strike Global Offensive` лежат сразу два клиента:
легаси CS:GO (`csgo.exe`, `bin\*.dll`, `csgo\bin\*.dll`, всё 32-битное) и CS2
(`game\bin\win64\*.dll`, `game\bin\win64\cs2.exe`, всё 64-битное). Инструмент
отличает их по PE-заголовку (`Machine 0x8664` против `0x014C`), поэтому в
выгрузку попадает только CS2.

```sh
# по умолчанию: E:\SteamLibrary\...\Counter-Strike Global Offensive -> C:\Users\pc\Desktop\cs2 file
cs2_collect.exe

# только файлы, нужные для чита (25 штук), без лишних библиотек
cs2_collect.exe --core

# свои пути
cs2_collect.exe "D:\SteamLibrary\steamapps\common\Counter-Strike Global Offensive" "D:\cs2 files"
```

Можно просто перетащить папку игры на exe. Если указанного пути нет, инструмент
сам перебирает диски (`SteamLibrary`, `Program Files (x86)\Steam`, `Steam`).

Что делает:

- обходит дерево игры, читает PE-заголовки каждого `*.dll`/`*.exe`;
- **копирует только x64** (CS2) — с сохранением проверки: `Machine 0x8664` и
  `Magic 0x20B`, то есть настоящий PE32+, а не переименованный файл;
- без флагов копирует все x64-файлы CS2, **кроме редистрибутивов**
  (`d3dcompiler_47`, `vcruntime140*`, `msvcp140*`, `concrt140`, `ucrtbase`,
  `steam_api64`, `d3dx9_43`, `xinput1_3` — они к реверсу игры отношения не
  имеют); с флагом `--core` — только 25 файлов из списка ядра ниже;
- x86-файлы легаси CS:GO считает и показывает примерами, но не копирует;
- дополнительно копирует индексы VPK `game\csgo\pak01_dir.vpk` и
  `game\core\pak01_dir.vpk` — по ним потом достаются схемы (классы и поля);
- пишет `report.txt`: файл, размер, machine, SizeOfImage, TimeDateStamp, признак
  «ядро», исходный путь, список пропущенного CS:GO и чего из ядра не нашлось;
- в конце печатает, все ли файлы ядра на месте.

Список «ядра» (что нужно, чтобы писать чит под CS2): `client.dll`, `engine2.dll`,
`schemasystem.dll`, `tier0.dll`, `animationsystem.dll`, `networksystem.dll`,
`vphysics2.dll`, `materialsystem2.dll`, `shaderapidx11.dll`, `scenesystem.dll`,
`rendersystemdx11.dll`, `panorama.dll`, `panoramauiclient.dll`,
`resourcesystem.dll`, `filesystem_stdio.dll`, `soundsystem.dll`, `particles.dll`,
`meshsystem.dll`, `pulse_system.dll`, `matchmaking.dll`, `server.dll`, `host.dll`,
`steamnetworkingsockets.dll`, `libsteam_api64.dll`, `cs2.exe`.

Кода возврата: `0` — скопировал, `1` — не нашёл папку игры, `2` — нет x64-файлов
(установлен только легаси CS:GO), `3` — не смог создать папку вывода.

Сборка: `bash tools/build-cs2-collect.sh dist/cs2_collect.exe` (zig,
`x86_64-windows-gnu`, консольная подсистема, `-municode` для путей с кириллицей).

## Lua API: бинды снова на своих местах в ссылках строки

`ui.reference` больше **не сортирует** найденные ссылки по типу контрола —
порядок ровно такой, как в строке меню (главный контрол → его горячая
клавиша → значения). Искусственный порядок
(`3,4,6,5,12,13,9,…`, где `9` = hotkey) ставил бинд **последним**, из-за чего:

- `ui.reference('Rage','Aimbot','Double tap')[2]` был не биндом, а комбобоксом
  `Offensive/Defensive` — cullinan читал строку и падал на арифметике:
  `cullinan:5303: attempt to perform arithmetic on local 'new' (a string value)`
  (это `motion.interp` для индикаторов);
- то же для `AA/Fake lag/Enabled[2]` (там `ui.get(...)` возвращал `'Dynamic'`
  вместо режима бинда) и `Misc/Ping spike[2]`.

Индикаторы cullinan и `software.is_double_tap_active()` теперь получают
boolean + режим бинда, как в gamesense.

## Lua API: алиасы старых строк (cullinan, outlaw)

- `Category::add_script_stub(name, kind, has_value, identities, target)` — теперь
  умеет **алиас**: строка невидима в меню, но `ui.get`/`ui.set` читают и пишут
  настоящую настройку (`script_target`), а не нейтральное значение;
- добавлены алиасы `RAGE → Other`: `Log misses due to spread`,
  `Maximum FOV`, `Reduce aim step`, `Reduce aim step limit`, `Quick stop`
  (ссылка на клавишу быстрой остановки). Из-за отсутствия первой строки
  cullinan падал с `not found` на 8569;
- `Duck peek assist` отдаёт одну ссылку (см. ниже) — из-за массива падали
  строки 5739/7250 outlaw.

## Lua API: старые ссылки меню сохранены (меню при этом прежнее, красивое)

RAGE-меню вернулось к переработанному виду (`Target selection` без подписи,
`Minimum damage` сразу после hit chance, `Double tap` со своими значениями,
`Delay shot` в Aimbot) — совместимость со скриптами сделана невидимым слоем:

- `Widget::script_name` — старое имя строки для скриптов; `ui.reference`
  ищет сначала по нему, потом по подписи в меню;
- `Widget::script_stub` + `Category::add_script_stub` — строка-«прототип»:
  она есть в списке элементов категории (скрипт её находит), но не рисуется,
  не кликается и не занимает места. Так `RAGE → Other → Delay shot` и
  `MISC → Override FOV / zoom FOV / Free look` существуют для скриптов, хотя
  сами настройки переехали;
- `ui.get`/`ui.set` для прототипа возвращают нейтральное значение и ничего не
  пишут — луашка не падает на `nil`;
- найденные ссылки строки упорядочиваются по старому порядку gamesense
  (`3,4,6,5,12,13,9,10,11,8,…`), поэтому перестановка строк в меню больше не
  сдвигает `ref[1]`, `ref[2]`;
- `ui.get_name(ref)` отдаёт старое имя строки для проверки совместимости.

## Lua API: что ещё сохранено

Меню выглядит как переработанное, но поиск строк для скриптов остался прежним:

- у каждого контрола появилось отдельное «скриптовое» имя (`script_name`);
  если его нет, `ui.reference` ищет по подписи, как раньше;
- поиск идёт **сначала** по старому имени gamesense, и только потом по новой
  подписи, поэтому переименование строки в меню больше не ломает луашки;
- `script_skip` в начале строки означает «для скриптов это только подпись»:
  `Duck peek assist` (в меню чекбокс + клавиша) отдаёт ровно одну ссылку — на
  клавишу, как старый `Label` + hotkey; раньше возвращался массив, из-за чего
  луашка падала на `.get` (строки 5739/7250);
- порядок ссылок RAGE Aimbot/Other совпадает с оригиналом:
  `Minimum hit chance → Minimum damage → override (+ключ, +слайдер) → … →
  Double tap → Automatic scope`, `Delay shot` снова в **RAGE → Other**,
  `Double tap quick stop` снова существует, лишние строки
  (`Minimum hit chance override`, `Log misses due to spread`) переехали в
  отдельные скрытые виджеты и ссылок не сдвигают;
- `client.system_time()` не тронут: в оригинале он тоже отдаёт четыре значения.

## VISUALS — откат

Полоска `Category`, страницы настроек, шестерёнки Effects и перенос
Override FOV / zoom FOV / Free look обратно в MISC — всё это откачено:
VISUALS выглядит и ведёт себя ровно как до этих правок
(Player ESP | Colored models / Other ESP | Effects), поэтому меню снова
стартует без окна «initialization failed».

## Что в этой сборке

- **RAGE → Aimbot**: `Minimum hit chance override` (чекбокс + бин + свой
  слайдер) сразу под `Minimum hit chance`. Базовый слайдер не перезаписывается:
  пока бин зажат и чекбокс включён — используется значение оверрайда, иначе
  обычное (с приоритетом double tap).
- Настройки хранятся **по каждой группе оружия** (группы = ConfigBlob категории
  `rage`/`aimbot`), т.е. у Scout/AWP/Rifle… свои значения.
- **VISUALS → Other ESP → Feature indicators**: новый пункт `Hitchance override`
  (бит 512) рисует индикатор `HC` — и в обычном, и в live-пути HUD.
- Меню Aimbot: без подписей у селектора цели, `Target hitbox`, `Multi-point` и
  `Multi-point scale`.
- Aimbot: `Quick stop` — чекбокс, под ним его бин и комбо политик; всё видно
  только при включённом чекбоксе.
- Aimbot: `Double tap` — теперь **по каждой группе оружия**, вместе с ним его
  бин, режим (`Offensive` / `Defensive`), два слайдера и последним — комбо
  quick stop для double tap без подписи (`Early` / `Move between shots`);
  всё ниже чекбокса видно только при включённом `Double tap`.
- Меню Other: `Double tap` больше нет (переехал в Aimbot), `Duck peek assist`
  теперь чекбокс + бин. Удалены: `Reduce aim step`, `Maximum FOV`,
  `Log misses due to spread` (FOV всегда 180°, лог всегда включён).
- `Delay shot` переехал в Aimbot — теперь у каждой группы оружия своё значение,
  а под чекбоксом появился его бин (`Delay shot key`, по умолчанию `[-]`,
  hold): строка работает только при зажатом бине и включённом чекбоксе.
- `Duck peek assist` — сверху чекбокс-включение, под ним бин: пока чекбокс
  выключен, бин не читается вообще (все пути движения/индикаторов получают
  отключённый биндинг), поэтому нажатие бина без галочки ничего не делает.
- `Multi-point scale` виден всегда; слайдеры `Minimum hit chance override` и
  `Minimum damage override` появляются только при включённом чекбоксе.
- `Prefer body aim` виден всегда, независимо от выбранных хитбоксов; значение
  больше не сбрасывается.

## Лоадер

`dist/skeet-loader.exe` — «одна кнопка»: сам скачивает свежую DLL с GitHub,
сам запускает CS:GO и сам её инжектит. Подробности — `loader/README.md`.

- Двойной клик, ничего указывать не нужно. Работает молча: без консоли, без
  окон и без лог-файлов — успех виден по меню чита в игре. Кэш обитает в
  `%LOCALAPPDATA%\skeet-loader` (`skeet.dll` + `version.txt`).
- Версия = sha последнего коммита ветки; новый пуш → лоадер сам перекачает DLL.
- Запускать лучше от администратора (иначе инжект в чужой процесс запрещён).
- Если антивирус удаляет сам лоадер — добавь папку в исключения; он инжектор,
  ложные срабатывания ожидаемы.

```powershell
.\skeet-loader.exe
```

### sha256

```
skeet.dll          22828b086aa91da420cc56c2bca1e23197994acd66d7f971e8507df25818bee9
skeet-loader.exe   fef6ecbe6a8087c539d2594f591b70604ce8fac57161f305504c0c732e457bab
```

## Сборка

```sh
bash build-linux.sh          # из каталога skeet/, zig cc, 903 TU (+ лоадер)
sha256sum dist/skeet.dll dist/skeet-loader.exe
```

Проверить без запуска игры: `python3 -c "import struct;d=open('dist/skeet.dll','rb').read();e=struct.unpack_from('<I',d,0x3c)[0];print(hex(struct.unpack_from('<H',d,e+4)[0]))"`
→ `0x14c`.

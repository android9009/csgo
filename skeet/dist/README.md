# skeet.dll (prebuilt)

Готовая сборка из ветки `arena/cccfb477-csgo`.

```
skeet.dll          PE32, machine 0x14c (i386), 5 339 136 байт
skeet-loader.exe   PE32, machine 0x14c (i386),   226 304 байт
```
Экспорты: `SkeetGetStatus`, `SkeetCopyStartupError`. Инжектится в `csgo.exe`
(32-бит) как обычная клиентская DLL.

## Что нового в этой сборке (VISUALS)

### Страницы Category — это разные наборы настроек

Четыре иконки сверху — не «просто раскладка». Каждая страница задаёт
`scope_bits`, и строки с чужой маской не рисуются, не кликаются и не занимают
место в раскладке:

1. **Enemies** — `Player ESP` (полный список) + `Colored models` (Player /
   Player behind wall / Disable model occlusion) + `Other ESP` сверху.
2. **Teammates** — `Colored models` (Teammate / Teammate behind wall) +
   `Other ESP`.
3. **Local** — `Other ESP` (Dropped weapons, Grenades, bomb, trajectory…) +
   `Colored models` (Local player, transparency, fake, on shot, hands,
   viewmodel, weapons).
4. **Misc** — `Effects` + `Other ESP` (общие строки: watermark, aimbot logs,
   radar, spectators, индикаторы, оверлеи).


- **VISUALS → полоска `Category` с иконками** (как в референсе): четыре
  страницы, каждая переставляет категории и включает свою пару.
  1. `Player ESP | Colored models / Other ESP`
  2. `Colored models | Other ESP`
  3. `Effects | Other ESP`
  4. `Effects | Other ESP`
  Иконки нарисованы геометрией (в рендерере нет UI-текстур), активная
  подсвечивается акцентом.
- **Effects**: порядок строк как в референсе — Remove flashbang effects →
  Remove smoke grenades → Remove fog → Remove skybox → Transparent walls →
  Transparent props → Brightness adjustment → Disable post processing →
  Disable rendering of teammates → Disable rendering of ragdolls →
  Bullet tracers → Bullet impacts → Modulate harmless molotovs, затем
  Override FOV → Override zoom FOV → Visual recoil adjustment →
  Force third person (+бин) → Force third person (dead) → Free look.
- **Шестерёнки (⚙) у строк**: `Override FOV` открывает попап с
  `Override aspect ratio`, `Override scoped view`, `Override viewmodel`;
  выбранная страница показывает свой слайдер под строкой. `Force third person`
  тоже получил шестерёнку. Шестерёнка рисуется поверх категории (не обрезается
  прокруткой), клик по иконке открывает/закрывает попап.
- Override FOV / Override zoom FOV / Free look переехали из **MISC** в
  **VISUALS → Effects** (в MISC их больше нет).

## Что нового в этой сборке (RAGE)

- Порядок порогов как в референсе: `Minimum damage` → `Minimum damage override`
  (чекбокс) → его бин → его слайдер → `Minimum hit chance` →
  `Minimum hit chance override` (чекбокс) → её бин → её слайдер. Оба
  оверрайда идут подряд, каждый сразу после своего базового значения.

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
skeet.dll          311acaf33e609aa09220aecb29f2f8ebfe42a225dc56c631799b9a55c7a5384d
skeet-loader.exe   311acaf33e609aa09220aecb29f2f8ebfe42a225dc56c631799b9a55c7a5384d
```

## Сборка

```sh
bash build-linux.sh          # из каталога skeet/, zig cc, 903 TU (+ лоадер)
sha256sum dist/skeet.dll dist/skeet-loader.exe
```

Проверить без запуска игры: `python3 -c "import struct;d=open('dist/skeet.dll','rb').read();e=struct.unpack_from('<I',d,0x3c)[0];print(hex(struct.unpack_from('<H',d,e+4)[0]))"`
→ `0x14c`.

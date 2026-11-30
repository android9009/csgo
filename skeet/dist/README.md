# skeet.dll (prebuilt)

Готовая сборка из ветки `arena/cccfb477-csgo`.

```
skeet.dll          PE32, machine 0x14c (i386), 5 331 456 байт
skeet-loader.exe   PE32, machine 0x14c (i386),   226 304 байт
```
Экспорты: `SkeetGetStatus`, `SkeetCopyStartupError`. Инжектится в `csgo.exe`
(32-бит) как обычная клиентская DLL.

## Lua API: старые ссылки меню сохранены

Меню выглядит как переработанное, но поиск строк для скриптов остался прежним:

- у каждого контрола появилось отдельное «скриптовое» имя (`script_name`);
  если его нет, `ui.reference` ищет по подписи, как раньше;
- поиск идёт **сначала** по старому имени gamesense, и только потом по новой
  подписи, поэтому переименование строки в меню больше не ломает луашки;
- строки, которые в старой раскладке были подписью + клавишей
  (`Duck peek assist`), отдают ровно одну ссылку — на клавишу; служебные
  виджеты помечены `script_skip` и не попадают в нумерацию;
- порядок ссылок RAGE Aimbot/Other совпадает с оригиналом:
  `Minimum hit chance → Minimum damage → override (+ключ, +слайдер) → … →
  Double tap → Automatic scope`, `Delay shot` снова в **RAGE → Other**,
  `Double tap quick stop` снова существует, лишние строки
  (`Minimum hit chance override`, `Log misses due to spread`) переехали в
  отдельные скрытые виджеты и ссылок не сдвигают;
- `client.system_time()` теперь возвращает пять значений, как в оригинале
  (часы, минуты, секунды, миллисекунды, день года).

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
skeet.dll          9f8a21d3d4b30d2c387d994697cc17e41f050bc6e8a5e27b6f94fc141051f147
skeet-loader.exe   fef6ecbe6a8087c539d2594f591b70604ce8fac57161f305504c0c732e457bab
```

## Сборка

```sh
bash build-linux.sh          # из каталога skeet/, zig cc, 903 TU (+ лоадер)
sha256sum dist/skeet.dll dist/skeet-loader.exe
```

Проверить без запуска игры: `python3 -c "import struct;d=open('dist/skeet.dll','rb').read();e=struct.unpack_from('<I',d,0x3c)[0];print(hex(struct.unpack_from('<H',d,e+4)[0]))"`
→ `0x14c`.

# skeet.dll (prebuilt)

Готовая сборка из ветки `arena/cccfb477-csgo`.

```
skeet.dll          PE32, machine 0x14c (i386), 5 322 240 байт
```
Экспорты: `SkeetGetStatus`, `SkeetCopyStartupError`. Инжектится в `csgo.exe`
(32-бит) как обычная клиентская DLL.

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

## Сборка

```sh
bash build-linux.sh          # из каталога skeet/, zig cc, 903 TU
sha256sum dist/skeet.dll
```

`sha256 = 8f34af537bdca040af7765985468612992eeadd92367ded4f1f7bfe46d083cf8`

Проверить без запуска игры: `python3 -c "import struct;d=open('dist/skeet.dll','rb').read();e=struct.unpack_from('<I',d,0x3c)[0];print(hex(struct.unpack_from('<H',d,e+4)[0]))"`
→ `0x14c`.

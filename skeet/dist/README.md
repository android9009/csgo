# skeet.dll (prebuilt)

Готовая сборка из ветки `arena/cccfb477-csgo`.

```
skeet.dll          PE32, machine 0x14c (i386), 5 325 312 байт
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
  `Multi-point scale`; Double tap в этой вкладке больше нет.
- Меню Other: `Double tap` (ключ, режим, значения) стоит под `Remove recoil`;
  `Duck peek assist` теперь чекбокс + бин. Удалены: `Reduce aim step`,
  `Maximum FOV`, `Log misses due to spread` (FOV всегда 180°, лог всегда
  включён).
- Aimbot: `Quick stop` — чекбокс, под ним его бин, комбо политик и второй комбо
  quick stop для double tap (`Early` / `Move between shots`); всё видно только
  при включённом чекбоксе.
- `Delay shot` переехал в Aimbot — теперь у каждой группы оружия своё значение.
- `Multi-point scale` виден всегда; слайдеры `Minimum hit chance override` и
  `Minimum damage override` появляются только при включённом чекбоксе.
- `Prefer body aim` показывается, когда селектор хитбоксов это допускает
  (голова + группа кроме головы), значение сохраняется.

## Сборка

```sh
bash build-linux.sh          # из каталога skeet/, zig cc, 903 TU
sha256sum dist/skeet.dll
```

`sha256 = fd0678921961fb1e9efe202d9d964ef5d36077e930c47a62b99a08018521322a`

Проверить без запуска игры: `python3 -c "import struct;d=open('dist/skeet.dll','rb').read();e=struct.unpack_from('<I',d,0x3c)[0];print(hex(struct.unpack_from('<H',d,e+4)[0]))"`
→ `0x14c`.

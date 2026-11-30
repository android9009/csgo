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
  `Reduce aim step` остался, `Maximum FOV` и `Log misses due to spread` удалены —
  FOV всегда 180°, лог спред-миссов включён всегда.
- `Prefer body aim` показывается, когда селектор хитбоксов это допускает
  (голова + группа кроме головы), значение сохраняется.

## Сборка

```sh
bash build-linux.sh          # из каталога skeet/, zig cc, 903 TU
sha256sum dist/skeet.dll
```

`sha256 = 60f458c748d2839e204335c36c0d7a02f2184198cbbaeaa37f7a720afa6cdcae`

Проверить без запуска игры: `python3 -c "import struct;d=open('dist/skeet.dll','rb').read();e=struct.unpack_from('<I',d,0x3c)[0];print(hex(struct.unpack_from('<H',d,e+4)[0]))"`
→ `0x14c`.

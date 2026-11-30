# skeet_client.dll (prebuilt)

Готовая сборка из ветки `arena/cccfb477-csgo`.

```
skeet_client.dll   PE32, machine 0x14c (i386), 5 327 360 байт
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
- Меню: у селектора цели убрана подпись; в `Other` пункт `Double tap` (с ключом,
  режимом и значениями) перенесён под `Remove recoil`, `Delay shot` — в Aimbot.

## Сборка

```sh
bash build-linux.sh          # из каталога skeet/, zig cc, 903 TU
sha256sum dist/skeet_client.dll
```

`sha256 = d55eda3d3f8286a3d31dfc2a62ca517792f19e1e77e0eae2b229112310ddd82e`

Проверить без запуска игры: `python3 -c "import struct;d=open('dist/skeet_client.dll','rb').read();e=struct.unpack_from('<I',d,0x3c)[0];print(hex(struct.unpack_from('<H',d,e+4)[0]))"`
→ `0x14c`.

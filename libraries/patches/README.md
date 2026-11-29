# Lua-патчи для Neverlose (KALOLOSE)

Скрипты кладутся туда, откуда NL читает Lua — в папку `nl_cloud` рядом с `neverlose-server.exe`
(обычно `nl_cloud/luas`). Включаются/выключаются галочкой в меню NL, при выключении и на shutdown
возвращают оригинальные байты. Постбилд проекта копирует `libraries/patches/*.lua` в
`Release/nl_cloud/luas` автоматически.

| Скрипт | Что делает | Куда лезет |
|---|---|---|
| `kalolose_panel.lua` | **Основная панель**: своя категория `Patch` в сайдбаре NL со всеми переключателями (lag record, окно бэктрака, дефенсив) | 7 сайтов, см. таблицу ниже |
| `backtrack_window_020.lua` | Форсит окно бэктрака `0.200s` (≈ +1 тик к заявленному) | NOP на `0x414B430F` (`subss xmm1,xmm0`) и `0x414B43B3` (`subss xmm2,[eax+20]`) |

> `kalolose_panel.lua` и `backtrack_window_020.lua` правят одни и те же два сайта окна.
> Держи включённым что-то одно — панель уже содержит этот переключатель.

## `kalolose_panel.lua`

Своя категория `Patch` → табы `Lag record`, `Backtrack`, `Defensive`. Скрипт сам правит байты
через `ffi`/`VirtualProtect`, **перед каждой записью сверяет байты сайта**: если сборка NL не
совпала, ничего не пишется, галочка возвращается и в консоль NL уходит причина.

Адреса — смещения от фиксированной базы образа NL `0x412A0000`:

| Переключатель | Сайт (VA) | Что делаем |
|---|---|---|
| Preserve valid | `0x4148F52E` | `jne +0F` → `nop nop` (валидные записи не выбрасываются) |
| Skip break distance | `0x4148F441`, `0x4148F7AB` | `call lagrecord_within_break_distance` → `mov al,0; nop×3` |
| Force 0.200s window | `0x414B430F`, `0x414B43B3` | NOP двух `subss` перед сборкой окна |
| Early activate | `0x4148EF1D` | `dec edi` → `nop` (дефенсив на тик раньше) |
| On backtrack | `0x4148EE5C` | `je` → `jmp` в пещеру: `mov byte [esi+1Ah],1` + возврат на `site+6` |

Источник тех же патчей в C++: `neverlose/lag_record.cpp`, `neverlose/defensive_fix.cpp`,
`neverlose/backtrack_fix.cpp`. Чтобы DLL и скрипт не спорили за байты, в
`neverlose/femboylose_config.h` эти патчи по умолчанию выключены
(`FBL_LAG_RECORD_PRESERVE 0`, `FBL_LAG_RECORD_SKIP_BREAK 0`, `FBL_DEFENSIVE_BT 0`,
`FBL_DEFENSIVE_EARLY 0`, `FBL_BT_WINDOW_FIX 0`) — владелец байтов теперь Lua-панель.

## Важно про бэктрак

Тот же патч есть в лоадере: `neverlose/backtrack_fix.cpp`, вызов в `fix_dump()` под
`#if FBL_BT_WINDOW_FIX` — по умолчанию **выключен**, байты ставит `kalolose_panel.lua`.
Если включить C++-вариант, он **проверяет байты** на обоих сайтах и на несовпавшей сборке
не пишет ничего; тогда Lua-панель просто покажет галочку включённой (состояние `patched`).

## Безопасность

- Адреса привязаны к конкретному билду NL (`0x41xxxxxx` — фиксированная база). После обновления NL
  скрипт честно определит `unknown` и откажется патчить вместо порчи кода.
- Все записи идут через `VirtualProtect` → запись → возврат старой защиты → `FlushInstructionCache`.
- `_G.__fbl_backtrack_restore()` — ручной откат; он же вызывается при повторной загрузке скрипта
  и на `events.shutdown`.

## Нативные аналоги в лоадере

| Модуль | Управляется | По умолчанию |
|---|---|---|
| `neverlose/backtrack_fix.cpp` | всегда включён, байты проверяются | окно `0.200s` |
| `neverlose/clantag_fix.cpp` | `FBL_CLANTAG` в `neverlose/femboylose_config.h` | `nullptr` → **оригинальный NL** |

Клантег задаётся **только в коде** — Lua-варианта с полем ввода в меню больше нет
(`clantag_frames.lua` удалён). По умолчанию модуль выключен и NL крутит свою анимацию;
чтобы включить свою, меняешь одну строку и пересобираешь:

```cpp
#define FBL_CLANTAG  "kalolose"   // было: nullptr
```

Название чита тоже живёт в коде (`FBL_MENU_TITLE` / `FBL_ABOUT_TITLE` / `FBL_WATERMARK`),
панель переименования в меню выключена флагом `FBL_IN_GAME_EDITOR 0`.

## Авторство

Оригиналы — **Quit (sweephvh)** из `#nl-decompiles`, декомпил бэктрака — там же (spiny nuggie и др.).
Здесь версии с брендингом KALOLOSE и хуками отката под это репо.

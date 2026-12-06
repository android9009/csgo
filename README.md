# metason — луашки на Aimware под CS2 + файлы самой игры

Репозиторий собран из [android9009/metason](https://github.com/android9009/metason).
Старое содержимое ветки (чит skit / лоадер / сборщик файлов) удалено.

## Луа для Aimware

| Файл | Размер | Что это |
|---|---|---|
| `osnova_aa.lua` | 145 159 Б | основной скрипт: aimbot/AA-настройки, конфиг, меню |
| `osnova_gh` | 166 886 Б | Grenade Helper (файл без расширения — переименуй в `.lua`, если грузишь вручную) |
| `osnova_signatures.lua` | 58 824 Б | база сигнатур/оффсетов CS2 |
| `osnova_skin.lua` | 204 388 Б | скины, модели, патчи |
| `osnova_wb.lua` | 29 051 Б | вспомогательный модуль |

Синтаксис всех пяти проверен парсером (`luaparser`) — ошибок нет.

## `cs2 file/` — файлы CS2

Папка приведена в порядок: разбросанные по корню репозитория DLL перенесены сюда,
а из `Архив WinRAR.rar` вытащены `client.dll` и `server.dll`.

Итого **22 DLL** (все PE32+, Machine `0x8664`, то есть x64 — это CS2, не CS:GO):

```
animationsystem.dll        materialsystem2.dll      rendersystemdx11.dll
client.dll                 meshsystem.dll           resourcesystem.dll
engine2.dll                networksystem.dll        scenesystem.dll
filesystem_stdio.dll       panorama.dll             schemasystem.dll
host.dll                   panoramauiclient.dll     server.dll
matchmaking.dll            particles.dll            soundsystem.dll
                           pulse_system.dll         steamnetworkingsockets.dll
                                                    tier0.dll
                                                    vphysics2.dll
```

Дозалитые zip-архивы распакованы и удалены — внутри были те же `client.dll` и `server.dll`,
содержимое совпало с уже лежащими байт-в-байт (sha256 сверен).
`Архив WinRAR.rar` пока оставлен как исходник (внутри ровно те два DLL).

### Про «недостающие» файлы

Список собран, ничего докидывать не нужно.

* `shaderapidx11.dll` в CS2 нет — рендер DX11 сидит внутри `rendersystemdx11.dll`.
* `libsteam_api64.dll` — это линуксовое имя; в Windows-версии библиотека называется
  `steam_api64.dll` и лежит в `game\bin\win64`, но это стандартный стим-редист,
  для луа/меню он не нужен.
* `cs2.exe` намеренно не включён: это сам клиент игры, смысла копировать его в набор нет.

Прочие редисты (`vcruntime140*.dll`, `msvcp140*.dll`, `ucrtbase.dll`, `d3dcompiler_47.dll`,
`steam_api64.dll`, `xinput1_3.dll` и т.п.) не копировались — они системные.

## Сигнатуры и оффсеты (`osnova_signatures.lua`) — обновлено 18.11.2026

База паттернов пересчитана под **текущий билд клиента** — тот `client.dll`, что лежит
в `cs2 file/` (он совпадает с билдом из [a2x/cs2-dumper](https://github.com/a2x/cs2-dumper)
от 2026-11-25, проверено по 10 глобалам: `dwEntityList`, `dwViewMatrix`, `dwGameRules`,
`dwGlobalVars`, `dwGlowManager`, `dwLocalPlayerController`, `dwPrediction`, `dwViewRender`,
`dwWeaponC4` — адреса совпали байт-в-байт).

* 193 записи — rva пересчитан (паттерн жив, функция сдвинулась);
* 11 записей — паттерн пересобран заново под новый билд;
* 25 записей — помечены `ambiguous = true` (паттерн неуникален);
* 67 записей — помечены `stale = true` (паттерн мёртв; у трёх глобалов оффсет взят из дампера).

Что добавилось в API:

```lua
SIG.BUILD                                   -- под какой билд обновлена база
SIG.global("pViewMatrix")                   -- RVA глобала из a2x/cs2-dumper offsets.json
SIG.resolve_global("pPlantedC4s")           -- глобал: сначала дампер, потом паттерн
SIG.resolve("OverrideView")                 -- универсальный резолв по kind
SIG.dumper_offset("m_iHealth", "C_BaseEntity")  -- netvar из client_dll.json
```

`resolve_*` для записей со `stale = true` теперь возвращают `nil` и текст ошибки
вместо мусорного адреса.

Правки в самих скриптах: в `osnova_aa.lua` пересняты RVA двух функций пинга в
`steamnetworkingsockets.dll` (и теперь адрес берётся из vtable интерфейса + проверка
пролога перед патчем), в `osnova_skin.lua` поправлены fallback-оффсеты
`m_szWorldModel` (48 → 40) и `m_modelState` (336 → 320). Подробности —
в [SIGNATURES.md](SIGNATURES.md).

## `icon/`

43 png с иконками оружия (`weapon_*.png`) — для меню/визуалов.

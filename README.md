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

## `icon/`

43 png с иконками оружия (`weapon_*.png`) — для меню/визуалов.

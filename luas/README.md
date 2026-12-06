# luas/

Скрипты для Lua-рантайма чита (`client`, `ui`, `cvar`, `database`, `globals`).

- `console_filter.lua` — фильтр консоли CS:GO: после запуска сразу вычищает
  игровую шелуху (`con_filter_enable 1` + метка в `con_filter_text`), метка
  правится в MISC → Miscellaneous, прежние `con_filter_*` возвращаются при
  выключении и выгрузке скрипта. Подробности — в шапке файла.
- `kamidere_plus.lua` — основной пакет правок (резольвер/AA/логи и т.д.).

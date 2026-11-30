# skeet-loader.exe

Лоадер-«одна кнопка»: двойной клик — дальше он всё делает сам.

1. Берёт у GitHub sha последнего коммита ветки `arena/cccfb477-csgo` — это версия.
2. Сравнивает её с `%LOCALAPPDATA%\skeet-loader\version.txt`.
3. Если версия другая (или `skeet.dll` в кэше нет/битая) — качает
   `skeet/dist/skeet.dll` этой ревизии и перезаписывает кэш.
   Источники: сначала `raw.githubusercontent.com`, если он недоступен —
   `api.github.com` (raw-эндпоинт с `Accept: application/vnd.github.raw`).
4. Если игра не запущена — ищет `csgo.exe` так:
   `C:\..\Z:\SteamLibrary`, `\Steam`, `\Games\SteamLibrary`,
   `\Steam\steamapps` на всех дисках, затем библиотеки из
   `libraryfolders.vdf` (обе ветки реестра Steam), затем путь по умолчанию.
   Нашёл `...\Counter-Strike Global Offensive\csgo.exe` — запускает именно его.
5. Проверяет Steam: если `steam.exe` не в процессах или в нём ещё нет
   `steamclient.dll`, поднимает Steam (`steam.exe` того же клиента, иначе
   `steam://open/main`) и ждёт загрузку до 2 минут.
6. Пишет `steam_appid.txt` (730) в папку игры, выставляет `SteamAppId`/
   `SteamGameId`, запускает `csgo.exe -steam -insecure` с рабочей папкой =
   папка игры. Без appid и `-steam` игра падает с «Failed to connect with local
   Steam Client process».
7. Ждёт загрузку `client.dll` в процессе игры (до 3 минут) и инжектит DLL по
   PID (`LoadLibraryW` в удалённом потоке), затем убирает `steam_appid.txt`.
   Если `csgo.exe` уже был запущен — только ждёт `client.dll` и инжектит.
8. Молча закрывается.

## Что важно знать

- Лоадер полностью тихий: без консоли, без окон, без лог-файлов. Успех виден
  только по меню чита в игре; при неудаче процесс просто завершается с кодом 1.
- Рядом с exe ничего не пишется: кэш в `%LOCALAPPDATA%\skeet-loader`
  (`skeet.dll` + `version.txt`), поэтому обновление версии — просто новый пуш в
  ветку, лоадер сам перекачает DLL при следующем запуске.
- Если GitHub недоступен, но DLL уже в кэше — инжектится кэш.
- Запускать лучше от администратора. Ещё вариант — «Запуск от имени
  администратора» в свойствах exe; никаких UAC-окон сам лоадер не показывает.
- Запускать лучше от администратора: CS:GO часто висит с повышенными правами,
  иначе `OpenProcess`/`CreateRemoteThread` вернут отказ.
- Антивирус может ругаться на сам лоадер (инжектор) — это ожидаемо.

## Сборка

```sh
bash loader/build-loader.sh            # из каталога skeet/, кладёт в dist/
bash build-linux.sh                    # полная сборка: DLL + лоадер в build/bin/
```

Тот же zig, что и для DLL (`x86-windows-gnu`, `-m32`, `-Wl,--subsystem,windows`),
линкуется с `winhttp`, `advapi32`, `user32`, `shell32` (список процессов и
модулей — через `CreateToolhelp32Snapshot`, отдельная библиотека не нужна).

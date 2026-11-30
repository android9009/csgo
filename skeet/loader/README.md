# skeet-loader.exe

Лоадер-«одна кнопка»: двойной клик — дальше он всё делает сам.

1. Берёт у GitHub sha последнего коммита ветки `arena/cccfb477-csgo` — это версия.
2. Сравнивает её с `%LOCALAPPDATA%\skeet-loader\version.txt`.
3. Если версия другая (или `skeet.dll` в кэше нет/битая) — качает
   `skeet/dist/skeet.dll` этой ревизии и перезаписывает кэш.
   Источники: сначала `raw.githubusercontent.com`, если он недоступен —
   `api.github.com` (raw-эндпоинт с `Accept: application/vnd.github.raw`).
4. Если игра не запущена — находит `csgo.exe` в библиотеках Steam и запускает
   (иначе `steam://rungameid/730`), затем ждёт окно `Valve001` до 3 минут.
5. Инжектит DLL (`LoadLibraryW` в удалённом потоке) и показывает «skeet загружен».

## Что важно знать

- Ничего не пишется рядом с exe: кэш в `%LOCALAPPDATA%\skeet-loader`
  (`skeet.dll` + `version.txt`), поэтому обновление версии — просто новый пуш в
  ветку, лоадер сам перекачает DLL при следующем запуске.
- Если GitHub недоступен, но DLL уже в кэше — инжектится кэш.
- Запускать лучше от администратора: CS:GO часто висит с повышенными правами,
  иначе `OpenProcess`/`CreateRemoteThread` вернут отказ.
- Антивирус может ругаться на сам лоадер (инжектор) — это ожидаемо.

## Сборка

```sh
bash loader/build-loader.sh            # из каталога skeet/, кладёт в dist/
bash build-linux.sh                    # полная сборка: DLL + лоадер в build/bin/
```

Тот же zig, что и для DLL (`x86-windows-gnu`, `-m32`, `-Wl,--subsystem,windows`),
линкуется с `winhttp`, `advapi32`, `user32`, `shell32`.

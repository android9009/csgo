SKEET (reconstructed source) — что это и как запустить
=======================================================

В папке build/native-core-x86/bin/skeet_client.dll лежит DLL, собранная из
исходника makavtoJJ1/Skeet-hook-source (C++20, x86, 32-бит, base 0x10000000).

ОТЛИЧИЕ ОТ ТВОЕЙ СТАРОЙ skeet.dll:
  В этой версии Lua-скрипты ищутся БЕЗ хардкода пути:
    1) в рабочей папке процесса (для csgo.exe — папка установки игры)
       как <папка_игры>\*.lua
    2) в подпапке <папка_игры>\lua\*.lua
  Имя скрипта = имя файла без ".lua" (grenade.lua -> "grenade").
  Скрипты, отмеченные в настройках как "loaded at startup", загружаются
  при старте. Никакого C:\Gamesense.xyz\Lua здесь нет.

КАК ЗАПУСТИТЬ
=============
1. Поставь lua-скрипт(s) в папку игры (где csgo.exe) ИЛИ в папку <папка_игры>\lua\.
   Твой grenade.txt лежит здесь в lua/grenade.lua (уже переименован) — скопируй
   его, например, в <папка_игры>\lua\.

2. Запусти CS:GO через Steam (должен быть запущен csgo.exe).

3. Один раз установи зависимости загрузчика:
       python -m pip install -r tools\requirements-loader.txt
   (нужны pefile + capstone; сам инжект идёт через ctypes)

4. Запусти инжект (двойной клик или из cmd в этой папке):
       inject.cmd
   Либо вручную:
       powershell -NoProfile -ExecutionPolicy Bypass -File inject.ps1 -Check
       powershell -NoProfile -ExecutionPolicy Bypass -File inject.ps1
   Если запускается несколько csgo.exe — выбери нужный:
       .\inject.ps1 -ProcessId <PID>

   inject.ps1 ищет DLL по умолчанию в build\native-core-x86\bin\skeet_client.dll
   относительно себя — именно там она и лежит, менять ничего не нужно.

5. После инжекта открой консоль игры и посмотри статус:
       status  (или через меню, если оно поднимется)
   Экспорт SkeetGetStatus возвращает состояние:
     0 = ready (всё ок), 1 = initializing, 2 = initialization failed,
     3 = cleanup failed, 4 = stopping, 5 = stopped
   При ошибке SkeetCopyStartupError отдаёт текст (его видно в OutputDebugStr
   через DebugView и в MessageBox, если загрузка не удалась).

ПРОВЕРКА БЕЗ ИГРЫ
=================
  powershell -NoProfile -ExecutionPolicy Bypass -File inject.ps1 -Check
— валидирует DLL (архитектура, экспорты, диагностические RVAs) без процесса.

ОБЫЧНЫЕ ПРОБЛЕМЫ
================
- "already loaded DLL is inspected, never loaded a second time" — если DLL уже
  была инжектнута в этот процесс, повторная инжекция намеренно не делается.
  Выгнать: выход из игры (или unload, если меню это умеет).
- Anticheat: это legacy CS:GO-билд, как и исходная skeet.dll.
- Если меню/скрипты не поднимаются, но статус = ready — проверь, что .lua
  лежит именно в папке игры (а не в Documents и т.п.).

СОСТАВ ПАКЕТА
=============
  build/native-core-x86/bin/skeet_client.dll  — сама DLL
  inject.cmd / inject.ps1                     — инжектор (из исходника)
  tools/load_source_dll.py                    — загрузчик (ctypes/LoadLibraryW)
  tools/requirements-loader.txt               — pip-зависимости загрузчика
  lua/grenade.lua                             — твой старый скрипт (grenade.txt)
  README.txt                                  — этот файл

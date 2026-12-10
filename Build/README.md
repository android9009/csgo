# Build

CI-сборка `Andromeda-CS2-Base` (Release x64), собранная GitHub Actions workflow'ом
[`.github/workflows/build.yml`](../.github/workflows/build.yml) на `windows-latest`.

- `Andromeda-CS2-Base.dll` — сама база (инжектится в `cs2.exe`).
- `Andromeda-CS2-Base.exe` — инжектор (BlackBone manual map).

## Важно про имена

Инжектор в `CInjector::Init()` вычисляет путь к DLL из пути собственной .exe,
заменив последние три символа расширения (`exe` -> `dll`). Поэтому:

1. Оба файла обязаны лежать **в одной папке**.
2. Имена обязаны совпадать по основе: `Andromeda-CS2-Base.exe` ищет
   ровно `Andromeda-CS2-Base.dll`. Переименование exe ломает поиск dll.
3. Запускать exe нужно от администратора (в манифесте `RequireAdministrator`,
   инжектору нужен `SeDebugPrivilege`).

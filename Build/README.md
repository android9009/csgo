# Build

CI-сборка `Andromeda-CS2-Base` (Release x64), собранная GitHub Actions workflow'ом
[`.github/workflows/build.yml`](../.github/workflows/build.yml) на `windows-latest`.

- `Andromeda-CS2-Base.dll` — сама база (инжектится в `cs2.exe`).
- `Andromeda-CS2-Base.exe` — инжектор (BlackBone manual map).
- `Andromeda-CS2-Base.version` — версия и sha256 текущей длл, файл нужен
  апдейтеру внутри инжектора (менять руками не нужно, CI перезаписывает).

## Самообновление инжектора

Инжектор при старте ищет длл рядом с собой и сверяет её sha256 с
`Andromeda-CS2-Base.version` из этого же `Build/` в репозитории
(`raw.githubusercontent.com`, репозиторий должен быть публичным):

- длл нет — скачивает;
- sha256 не сходится — скачивает новую и заменяет (через `.new` + `MoveFileEx`);
- сходится — работает как есть;
- сеть недоступна — использует локальную длл, если она есть.

## Важно про имена

Инжектор в `CInjector::Init()` вычисляет путь к DLL из пути собственной .exe,
заменив последние три символа расширения (`exe` -> `dll`). Поэтому:

1. Оба файла обязаны лежать **в одной папке**.
2. Имена обязаны совпадать по основе: `Andromeda-CS2-Base.exe` ищет
   ровно `Andromeda-CS2-Base.dll`. Переименование exe ломает поиск dll.
3. Запускать exe нужно от администратора (в манифесте `RequireAdministrator`,
   инжектору нужен `SeDebugPrivilege`).

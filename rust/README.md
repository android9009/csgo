# rust/ — база под игру Rust (Facepunch)

Скит (C++, `skeet/`) не тронут — лежит как есть. Эта папка — точка старта
для чита под **игру Rust** (не под язык Rust).

## База: `rust/base`

Взято из [MmAllocateIndependentPages/rust-external](https://github.com/MmAllocateIndependentPages/rust-external)
(последний коммит **11.12.2026** — свежая, оффсеты под текущую игру).
External-чит на **C++**: прозрачный DX11-оверлей с imgui, чтение памяти
процесса syscall'ами.

### Фичи из коробки

- **aimbot** — smoothing, FOV-круг, выбор костей, предсказание, recoil
  control, приоритет видимых целей;
- **ESP** — box, имя, хп (бар и текст), скелет, дистанция, свои цвета;
- **world ESP** — руда, лут (едента/компоненты), stash, tool cupboard;
- **оверлей** — fullscreen borderless с per-pixel alpha, click-through,
  пока меню закрыто; Insert — вкл/выкл меню; stream-proof (по умолчанию
  скрыт от захвата экрана, есть capture-mode);
- **конфиги** — сохранение/загрузка нескольких `.ini`;
- **производительность** — кэш сущностей (имена классов), batch-чтение,
  frame limiter.

### Структура

- `src/app/main.cpp` — точка входа, attach к процессу, главный цикл;
- `src/core/memory.*` + `rax.asm` — память процесса (syscall RPM);
- `src/features/` — `aim.cpp`, `cache.cpp`, `world.cpp`,
  `visuals/{box,health,name}.h` — всё по фичам;
- `src/menu/` — imgui (вендорнутый) + бэкенды `imgui_impl_dx11/win32`,
  `components.h` — виджеты меню;
- `mmallocate.sln` — сборка в Visual Studio.

### Отличия от апстрима

- удалена вложенная `.git` — проект живёт в этом репозитории;
- больше ничего не менялось (исходники как есть).

### Сборка (Windows)

1. Visual Studio 2022+ (Desktop development with C++).
2. Открыть `rust/base/mmallocate.sln` → **Release x64** → Build.
3. Артефакт: `build/mmallocate.exe`.

В песочнице Arena нет ни MSVC, ни cargo — здесь проект не собирается;
собирается на твоей машине.

### Важно

- **Лицензии у апстрима нет** (все права у автора) — база взята под
  обучение/референс, не под публичную редистрибуцию. Если понадобится
  лицензируемая — смотри `Master-Dream404/Cidia-Rust-Cheat` (GPL-2.0,
  тоже external под эту игру, но с драйвером).
- **EAC не обходится само по себе**: чтение — обычный RPM (без драйвера),
  в апстриме драйвера нет; для «UD» нужен свой. Это база для разработки,
  а не готовый невидимый чит.

### Прежняя база

ProExt (external-чит на **CS2**, MIT) был здесь до этого и удалён как
не относящийся к игре Rust; вернуть: `git show 5064d7e --stat` (коммит
`5064d7e`, файлы в истории).

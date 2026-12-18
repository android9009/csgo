# rust/ — новое направление на Rust

Скит (C++, `skeet/`) не тронут — лежит как есть. Эта папка — точка старта
для нового кода на Rust.

## База: `rust/proext`

Взято из [snipcola/ProExt](https://github.com/snipcola/ProExt) — MIT,
★121, последний коммит 30.12.2025. Open-source **external-чит на CS2**:
ESP, aimbot, RCS, triggerbot, radar, bomb timer, spectator list; меню на
imgui в прозрачном оверлей-окне поверх игры; чтение памяти процесса через
Win32 (`windows` crate), конфиги в TOML.

### Структура

- `src/cheat/classes/` — модель игры (entity, bone, game, view)
- `src/cheat/features/` — фичи: `esp.rs`, `aimbot.rs`, `rcs.rs`, `radar.rs`, …
- `src/cheat/thread.rs` — основной цикл чита (~27 КБ)
- `src/ui/` — меню на imgui + glutin/glow (оверлей-окно)
- `src/utils/cheat/` — `process.rs` (поиск процесса, память), конфиги, апдейтер
- `src/config.rs` — все константы: цели, ссылки, задержки
- `scripts/deploy.ps1` — сборка `x86_64-pc-windows-msvc` → `bin/`

### Отличия от апстрима (сделано при переносе)

- удалена вложенная `.git` — проект живёт в этом репозитории;
- удалена предсборка `bin/proext.exe` — в базе только исходники;
- `src/config.rs`: `Update::Enabled = false` — автоапдейтер, который тянул
  бы exe с чужого сервера (`code.snipcola.st`), выключен.

### Сборка

В песочнице Arena нет `cargo`/`rustc`, а сеть ограничена (crates.io
недоступен) — здесь проект не собирается. На твоей машине (Windows):

1. [rustup](https://rustup.rs) + Visual Studio Build Tools (MSVC).
2. `cd rust/proext && cargo build --release`
   или `./scripts/deploy.ps1` (кладёт `proext.exe` в `bin/`).

Проект чисто Windows-целевой (Win32 API, glutin-оверлей, MSVC-таргет).

### Статус и следующий шаг

База как есть, без адаптации: написана под **CS2** (поиск адресов по
паттернам в `game.rs`/`functions.rs` под конкретную версию игры).
Дальше — решить, под что её двигать (своя игра/фичи), и уже там править
`config.rs` и адресные сканы.

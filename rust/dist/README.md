# rust/dist — готовые бинари

| файл | что это |
|---|---|
| `discord.exe` | внешний чит (rust/base): DX11-овлей, ESP/aim, TOD — x64 |
| `injector.exe` | инжектор с **встроенной** `discord.dll` (интернал-база): GUI, кнопка INJECT, цель `RustClient.exe` (или `injector.exe <имя>.exe`) |
| `discord.dll` | интернал-DLL (rust/internal): DX11-хук + ImGui-меню, без игровой логики; ключ меню — INSERT |
| `yandex.exe` | лоадер MyRustDrv: `yandex install\|start\|probe\|stop\|delete` (админ) |
| `MyRustDrv.sys` | ядерный read/write (только RustClient.exe) |
| `SHA256SUMS` | контрольные суммы |

Сборка: `bash rust/base/build-linux.sh` (внешний exe), `bash rust/internal/build.sh`
(DLL), `bash rust/injector/build.sh` (инжектор со встроенной DLL), `bash rust/driver/build.sh`
(.sys + лоадер), либо MSVC+WDK (`mmallocate.sln`, `driver.vcxproj`).
CI (`rust-build.yml`) собирает внешний exe и кладёт в артефакты ранов (DLL/инжектор — локально скриптами выше).
Про подпись драйвера и EAC — `../driver/README.md`.

Инжектор — обычный `CreateRemoteThread + LoadLibraryA`, **без обхода защит**:
на живом сервере с EAC загрузка будет блокироваться/детектиться; база
предназначена для локальной разработки.

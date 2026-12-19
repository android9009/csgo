# rust/dist — готовые бинари

| файл | что это |
|---|---|
| `discord.exe` | чит (rust/base): DX11-овлей, ESP/aim, TOD — x64 |
| `yandex.exe` | лоадер MyRustDrv: `yandex install\|start\|probe\|stop\|delete` (админ) |
| `MyRustDrv.sys` | ядерный read/write (только RustClient.exe) |
| `SHA256SUMS` | контрольные суммы |

Сборка: `bash rust/base/build-linux.sh` (exe) и `bash rust/driver/build.sh`
(.sys + лоадер), либо MSVC+WDK (`mmallocate.sln`, `driver.vcxproj`).
CI (`rust-build.yml`) собирает то же самое и кладёт в артефакты ранов.
Про подпись драйвера и EAC — `../driver/README.md`.

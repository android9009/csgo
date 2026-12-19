# MyRustDrv — ядерный read/write для mmallocate

Минимальный WDM-драйвер: чтение/запись памяти **только RustClient.exe** и
поиск базы модуля (PEB→Ldr обход) **без открытого handle'а процесса**
(внешний чит в драйверном режиме держит лишь хэндл устройства —
`\\.\MyRustDrv`).

## Состав

| файл | назначение |
|---|---|
| `driver.c` | сам драйвер (WDM, без пула, копия через `MmCopyVirtualMemory`) |
| `ioctl_shared.h` | общий протокол IOCTL (ядро ↔ usermode) |
| `loader.cpp` → `loader.exe` | установка/запуск/выгрузка/очистка службы + `probe` |
| `build.sh` | сборка на Linux/CI: zig cc + mingw-w64 ddk (без WDK) |
| `driver.vcxproj` | сборка на Windows: VS2022 + WDK (Release x64) |
| `ntoskrnl.def` | список экспортов ntoskrnl для импорт-либы (путь build.sh) |

## IOCTL

| код | вход | выход |
|---|---|---|
| `READ` 0x800 | `{Address, Pid, Size}` | Size байт в тот же буфер |
| `WRITE` 0x801 | `{Address, Pid, Size}` + данные | — |
| `BASE` 0x802 | `{Pid, Name[64]}` | `{Address}` — база модуля |
| `STATUS` 0x803 | `{Pid}` | `{Pid, ImageOk}` — цель разрешена |

Все запросы ограничены: образ = `RustClient.exe`, адрес ≥0x10000,
Size ≤ 1 МБ.

## Сборка

**Linux / CI (воспроизводимо, проверено):**
```bash
pip install --user ziglang==0.14.1   # zig 0.14.x
bash rust/driver/build.sh
# → rust/driver/build/MyRustDrv.sys  (PE32+ x64, subsystem=native)
# → rust/driver/build/loader.exe     (PE32+ x64, console)
```
Заголовки ядра (mingw-w64 ddk, лицензия zlib/png) скрипттянет один раз
в `.winddk/` (в git не входит).

**Windows:** `driver.vcxproj` → VS2022 + WDK → Release x64.

## Установка / эксплуатация (от админа)

```text
loader install   # служба MyRustDrv → MyRustDrv.sys (рядом с exe)
loader start     # запуск
loader probe     # сквозной тест: pid → ImageOk → база GameAssembly.dll → чтение MZ
loader stop
loader delete    # stop + DeleteService — самоочистка службы
```

Чит (`mmallocate.exe`) сам подхватывает драйвер при attach: если
`\\.\MyRustDrv` открывается — read/write и база идут через IOCTL, иначе
классический путь (хэндл + прямые syscall'и). Переключение прозрачно.

## Про обход античита (честно)

- Драйвер убирает **один** вектор детекта: хэндл с `PROCESS_VM_READ` на
  игровой процесс. Больше ничего «невидимым» не делает.
- **Подпись.** x64-драйвер грузится только подписанным (или с
  включённым testsigning — на системах с EAC testsigning, как правило,
  выключен, и сам факт test-подписи детектится). Легальная цепочка —
  EV-сертификат + attestation-подпись Microsoft; украденные сертификаты и
  «списки уязвимых подписанных драйверов» (BYOVD) — это уже зона
  юридических рисков и активного блок-листинга со стороны EAC.
- **Поведение.** EAC видит загрузку драйвера, IOCTL-трафик и обращения к
  своей памяти — собственный драйвер не даёт иммунитета, это
  кошачья-мышиная игра, а не «UD».
- Область применения драйвера жёстко ограничена `RustClient.exe` —
  чужие процессы он не читает.

См. также `../base/VERIFY-240.md` (сквозной probe — пункт 1).

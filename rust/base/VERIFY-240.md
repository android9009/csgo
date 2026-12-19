# MyRust240 — рантайм-верификация (остаток плана 10в)

Статически подтверждено (метадата + fieldOffsets `int32**` по RVA 0x2C593F0,
usage-слоты klass-var 7/7, синтаксис и **полная сборка** zig-скриптом):
offsets.h, entity-цепочка, TOD, collectible/ore, input::pitch/yaw.

Осталось проверить на живой игре (RustClient.exe, build 240). Порядок:
запустить чит → смотреть статусы в оверлее (`cache::snapshot::status`).

## 1. Цепочка сущностей (критично — без неё ничего не работает)
- [ ] `resolve_entity_list`: `statics+0 → EntityRealm+0x10 → ListDictionary`
      `vals@+0x28` (fallback `keys@+0x20`) → `BufferList count@+0x10,
      buffer@+0x18` → `arr.data@+0x20`.
- [ ] Элементы буфера — прямые указатели на объекты (klass@+0 читается,
      `class_name_of` даёт имена). Если элементы — обёртки/ключи (int),
      перебор vals/keys уже в коде; payload уточнить по первому валидному.
- [ ] Позиции игроков: кости (`bone arr count@0x18/data@0x20`, индексы
      head=0x35/pelvis=0x00 VERIFY — сверить с `Model.boneNames`);
      handle@+0x88 в240 мёртв (broadcastProtocol) — позиция идёт через кости.

## 2. Камера / aim
- [ ] `MainCamera statics+0 → m_CachedPtr+0x10` → натив Unity 2019.4:
      view/proj `+0x2FC`, позиция `+0x444`, fov `+0x170` (ESP-матрица и eye).
- [ ] pitch/yaw: `PlayerInput.bodyAngles` x@0x3C/y@0x40 (диапазон
      [-90..90]/|yaw|≤360, иначе — запасной headAngles 0x58/0x5C).
- [ ] silent: кандидат `bodyRotation` 0x44 (в `body_rotation_candidates`)
      — авто-скан должен его выбрать.

## 3. World
- [ ] TOD: `instances@statics+0` (список), `Cycle@sky+0x38`,
      `Hour@cycle+0x10` — time_on меняет время (ручного флага в240 нет,
      пишем каждый кадр).
- [ ] thick: cat="Projectile" в entity-буфере, `write(thickness@0x2C)`;
      счётчик written > 0 при включённом thick.
- [ ] ore: `_prefabName@+0x60` → `classify_ore_prefab` (подстроки
      ore_metal/ore_stone/ore_sulfur/ore_hqm/wood-pile/stone-pile) — если
      kind=unknown_node, сверить реальные имена префабов (`_prefabName`).
- [ ] collectible: `itemList@+0x150` → shortname@+0x20 (классификация
      лута: wood/stones/metal.fragments/…).

## 4. Данные игрока
- [ ] HP/флаги: lifestate@0x204, health@0x20C, playerFlags@0x5F8,
      displayName@0x658 — имена/хп в ESP.
- [ ] LocalPlayer: `statics+0` = Entity (не wrapper) — локальный игрок
      определяется (`is_local`), eye читается.

## 5. Драйвер MyRustDrv (сквозной тест)
- [ ] `bash rust/driver/build.sh` → `loader install && loader start`
      (от админа) → `loader probe`: pid → ImageOk → база
      GameAssembly.dll → чтение `MZ`.
- [ ] `mmallocate.exe` в драйверном режиме: в статусах/логах нет
      `OpenProcess`-фолбэка, ESP/aim работают (read/write через IOCTL).
- [ ] `loader delete` — служба и файл-драйвер выгружены (самоочистка).

## 6. EAC-пайплайн (после верификации)
инжект `mmallocate.exe` → выгрузка/статусы → самоочистка.
Сборка: `bash rust/base/build-linux.sh` (exe) и
`bash rust/driver/build.sh` (.sys + loader) — Linux/CI; либо MSVC
Release x64 + WDK `driver.vcxproj` — Windows.
Подпись драйвера и поведенческие детекты EAC — см. `../../driver/README.md`.

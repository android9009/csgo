# Что сделано с сигнатурами и оффсетами (18.11.2026)

Обновлял под **текущий билд клиента** — тот `client.dll`, что лежит в папке `cs2 file/`
(39 173 272 Б, x64). Это тот же билд, что и в [a2x/cs2-dumper](https://github.com/a2x/cs2-dumper)
на 2026-11-25, поэтому свежие оффсеты оттуда применимы к твоим файлам напрямую.

## Откуда брались «свежие оффсеты»

* `output/client_dll.json` — netvar-поля (использовались и раньше, `SIG.dumper_offset`).
* `output/offsets.json` — **глобалы** (`dwEntityList`, `dwViewMatrix`, `dwGameRules`,
  `dwLocalPlayerController`, `dwGlowManager`, `dwLocalPlayerPawn`, `dwPlantedC4`, `dwSensitivity`, …).
  Теперь в `osnova_signatures.lua` есть `SIG.global(name)` / `SIG.resolve_global(name)`:
  сначала берут значение из этого дампа (всегда свежее), и только если дампер недоступен —
  работают по паттерну.

## Как обновлялись паттерны (реверс твоих DLL)

1. Все 298 паттернов из `osnova_signatures.lua` прогнаны по `client.dll` из `cs2 file/`
   (сканер на Python: разбор PE-секций, RVA↔файловый оффсет, маски `?`, разрешение
   `rel32`/`riprel` с автоопределением длины инструкции).
2. Паттерн нашёлся ровно один раз → **rva пересчитан** под новый билд (сам паттерн не трогал).
3. Паттерн не нашёлся → попытка **пересобрать его заново**: ищем похожий код в окне
   ±0x3000 от предсказанного адреса (предсказание — локальная медиана сдвигов соседних
   функций), требуем совпадение ≥85 % фиксированных байт, выравнивание пролога на 16 и
   уникальность получившегося паттерна.
4. Глобал, у которого паттерн умер, но оффсет есть в `offsets.json` → берём оффсет из дампера.
5. Остальное помечено в базе флагом `stale = true`, чтобы `SIG.resolve_*` вернул `nil`
   и понятную ошибку, а не мусорный адрес.

### Проверка, что база соответствует билду

10 глобалов, разрешённых **через паттерны**, совпали с `offsets.json` байт-в-байт по адресу:

| имя в базе | паттерн дал | a2x/cs2-dumper |
|---|---|---|
| `pEntityList` / `pGameEntitySystem` | `0x27145B0` | `dwEntityList` = `0x27145B0` |
| `pGameRules` | `0x255E3F8` | `dwGameRules` = `0x255E3F8` |
| `pGlobalVariables` | `0x222AAD0` | `dwGlobalVars` = `0x222AAD0` |
| `pGlowManager` | `0x255B110` | `dwGlowManager` = `0x255B110` |
| `pLocalPlayerController` | `0x2536300` | `dwLocalPlayerController` = `0x2536300` |
| `pPrediction` | `0x255E9C0` | `dwPrediction` = `0x255E9C0` |
| `pViewMatrix` / `pWorldToProjectionMatrix` | `0x25643D0` | `dwViewMatrix` = `0x25643D0` |
| `pViewRender` | `0x2564D98` | `dwViewRender` = `0x2564D98` |
| `pWeaponC4` | `0x24C2C00` | `dwWeaponC4` = `0x24C2C00` |

Плюс в `osnova_skin.lua` паттерн `dwNetworkGameClient` разрешился в `0x9AFB70`,
а `dwEntityList` в `0x27145B0` — тоже точно как в дампере.

## Итог по 298 записям (296 уникальных имён)

| состояние | сколько |
|---|---|
| rva пересчитан, паттерн жив | 206 |
| пересобран паттерн под новый билд | 11 |
| паттерн мёртв, оффсет взят из cs2-dumper | 2 (`pPlantedC4s`, `pSensitivity`) |
| неуникальный паттерн (флаг `ambiguous`) | 25 |
| устарел (флаг `stale`) | 65 |

(18.11.2026, вторая волна: из `stale` вышли `GetViewModelOffsets` и `CalcViewmodel` —
паттерн пересобран по разобранному `client.dll`, см. раздел про viewmodel ниже.)

### Пересобранные паттерны (функция опознана по коду)

| имя | было | стало |
|---|---|---|
| `C_BaseEntity_ProcessInterpolatedList` | `0xa6ebb0` | `0xb00950` |
| `MovementServices_CheckJumpButton` | `0xad2290` | `0xb64170` |
| `ConCommand_firstperson` | `0xacd130` | `0xb5e850` |
| `ConCommand_thirdperson` | `0xacd210` | `0xb5e930` |
| `CreateBaseTypeCache` | `0x1523b60` | `0x1628340` |
| `IsLocalPlayerWatchingOwnDemo` | `0xf07600` | `0xfd3d50` |
| `ModernSubtickJumpCheck` | `0x848380` | `0x8c36e0` |
| `Spawner_PerTickOrchestrator` | `0xbc7940` | `0xc633f0` |
| `ThirdPersonOffHandler` | `0xacd130` | `0xb5e850` |
| `ThirdPersonOnHandler` | `0xacd210` | `0xb5e930` |
| `TraceCreate` | `0x8074d0` | `0x883380` |

### Неуникальные паттерны (`ambiguous = true`)

Паттерн находится в нескольких местах; `mem.FindPattern` вернёт первое. Если функция
важна — паттерн надо удлинить вручную.

| `ApplyEconCustomization` |
| `AutowallInit` |
| `AutowallTracePos` |
| `CEconItemCreateInstance` |
| `CInputPtrGlobal` |
| `Constructor` |
| `DispatchEffect` |
| `FrameStageNotify` |
| `GetRemovedAimpunch` |
| `HasOngoingMatch` |
| `IsOverwatch` |
| `LevelShutdown` |
| `NoClipOnChange` |
| `ParticleCollection` |
| `PhysicsRunThink_Pawn` |
| `PostProcessQuery` |
| `SOCreated` |
| `SetAttribute` |
| `SetDynamicAttributeValue` |
| `SetDynamicAttributeValue_raw` |
| `SetTraceInit` |
| `ThinkReturn` |
| `TraceToExit` |
| `pMainMenuPanel` |
| `pVPhys2World` |

### Устаревшие (`stale = true`) — паттерн в новом client.dll не находится

Эти функции надо искать заново. Быстро сделать это без старого `client.dll`
(чтобы сделать дифф) нельзя: код либо переписан, либо паттерн был слишком коротким.
Практический путь — взять старый дамп сигнатур/старую DLL и сопоставить.

| `AutowallTraceData` |
| `BuildTemplateMaterialFromFile` |
| `BulkRegenIterator` |
| `C_EconEntity_BuildModernWeaponSkinMaterial` |
| `CalcSpread` |
| `CalcViewmodelTransform_v2` |
| `ConvarGet` |
| `CreateMove` |
| `DamageFeedbackEmitter` |
| `DrawLegs` |
| `DrawSmokeArray` |
| `FX_FireBullets` |
| `FirstPersonLegs` |
| `ForceButtonsDown` |
| `GameEventManager_AddListener` |
| `GameTraceLine` |
| `GetClientSystem` |
| `GetEconItemSystem` |
| `GetInventoryManager` |
| `GetPlayerModel` |
| `GetTraceInfo_v2` |
| `GetTransformsForHitboxList` |
| `GetWeaponInAccuracyRecoveryTime` |
| `GlobalLightUpdateState` |
| `GloveApply_PerTick` |
| `HandleEntityList` |
| `OnBodyGroupChoiceChanged` |
| `OnVoteResult` |
| `OverrideView` |
| `PerformBatchedInvalidatePhysicsRecursive` |
| `ProcessForceSubtickMoves` |
| `QueueForceSubtickMove` |
| `QueuePostDataUpdates` |
| `RegenerateWeaponSkin` |
| `RegenerateWeaponSkin_v2` |
| `RemoveLegs` |
| `RenderDecals` |
| `SetBodyGroup` |
| `SetBodygroup` |
| `SetMaterialGroup` |
| `SetSceneObjectAttributeFloat4` |
| `SetTraceData` |
| `SetTypeKV3` |
| `ShouldShowHudElements` |
| `Shutdown` |
| `StartDefuse` |
| `TakeDamageOld` |
| `ThirdPersonReset` |
| `TraceGetInfo` |
| `TracePlayerBBox` |
| `TraceShape` |
| `TraceShape_Client` |
| `Update` |
| `UpdatePostProcessing` |
| `UpdateTurningInAccuracy` |
| `ValidateDirectChallengeCode` |
| `ViewModelHideZoomed` |
| `pPlantedC4s` |
| `pSensitivity` |

### Паттерн находится, но `rel32`/`riprel` не разрешается в валидный адрес

| `GetBombsiteBCenter` |
| `SetItemItemIdFunction` |
| `TransformTranslate3dVMT` |
| `pCvar` |
| `pUiEngine` |
| `pViewToProjectionMatrix` |

## Что не обновлено

* `osnova_skin.lua` — 7 из 8 встроенных паттернов рабочие (`dwEntityList`,
  `dwLocalPlayerController`, `dwNetworkGameClient`, `set_model`, `update_subclass`,
  `set_mesh_mask`, `regen_skins`). Мёртвый один: `SBG_SIG`
  (`85 D2 0F 88 ? ? ? ? 55 53 56 41 56 48 8B EC 48 83 EC 78`, SetBodyGroup) —
  соответствующая запись в базе тоже `stale`, функция переписана. Пока она не найдена,
  фича bodygroup в скине просто не включится (код проверяет `if a then`), краша не будет.
* `SIG.STRUCT.c_view_setup` (`m_fov = 0x4D8` и т.д.) — это layout C++-структуры,
  дамперы его не публикуют, проверить по DLL без дизассемблера `OverrideView` нельзя.
  Оставлено как есть; `OverrideView` к тому же попал в `stale`.
* Туда же попало: настоящие значения `netvar`-полей по-прежнему тянутся из
  `client_dll.json` на старте скрипта — они не хардкодятся и обновляются сами.

## Правки в самих луашках (не только в базе сигнатур)

### `osnova_aa.lua` — region changer (пинг-фильтр POP)

Там были **захардкожены два RVA в `steamnetworkingsockets.dll`**, и оба уже неверные:

| функция | было | стало |
|---|---|---|
| `GetPingToDataCenter` | `0x13F050` | `0x13D640` |
| `GetDirectPingToPOP` | `0x13EBB0` | `0x13D1E0` |

Как нашёл: у `steamnetworkingsockets.dll` разобрал таблицу экспортов, взял
`SteamNetworkingUtils_LibV4` → она возвращает синглтон из конструктора `0x88AA0` →
в нём `lea rax, [rip+0x27DA69]` = vtable `0x306530` в `.rdata` → прочитал указатели.
Индексы совпадают с порядком методов из Steamworks SDK:
`[8] GetPingToDataCenter`, `[9] GetDirectPingToPOP`, `[10] GetPOPCount`, `[11] GetPOPList`
(луа и раньше брала `vtbl[10]`/`vtbl[11]` как count/list — сходится).

Дополнительно код стал устойчивее к следующему патчу игры:

* адрес берётся **из vtable по индексу** (`vtbl[8]`, `vtbl[9]`) — это не зависит от того,
  куда компилятор положил функцию; `rva` остался запасным путём;
* перед патчем проверяется **пролог** функции (`check = "48 89 5C 24 18 ..."`). Не совпал —
  хук не ставится вообще, чтобы не записать `jmp` в середину инструкции;
* `steal` (сколько байт забираем под `jmp`) сверен по границам инструкций (capstone):
  для `GetPingToDataCenter` — 17 байт, ровно до `call`; внутри нет ничего
  rip-relative, трамплин безопасен. Для `GetDirectPingToPOP` — 15 байт, и единственная
  относительная инструкция внутри (`E8` на смещении +10) переносится в трамплин
  параметром `call = 10`, как и было задумано.

### `osnova_skin.lua` — оффсеты полей

Все 32 поля, которые тянутся из `client_dll.json`, сверил с текущим дампером —
**расхождений ноль** (проверял и «умный» поиск по классу-контексту, которым пользуется
сам скрипт, и точный обход JSON). Правил только статические fallback-значения:

| поле | было | стало | дампер |
|---|---|---|---|
| `off.m_szWorldModel` | `48` | `40` | `CBasePlayerWeaponVData::m_szWorldModel` |
| `off.m_modelState` | `336` | `320` | `CSkeletonInstance::m_modelState` |
| `off.m_hModel` | `160` | `160` (верно) | `CModelState::m_hModel` |

`m_szWorldModel` теперь не хардкод, а поле в таблице `FIELDS` — тянется из дампера
как остальные, `40` осталось только fallback'ом.

Математика сущностей (`elist + 8 * (idx >> 9) + 16`, `chunk + 112 * (idx & 0x1FF)`,
маска `0x7FFF`) в `osnova_skin.lua`, `osnova_wb.lua`, `osnova_gh`, `osnova_aa.lua`
соответствует текущему layout — не трогал.

### `osnova_skin.lua` — паттерны

7 из 8 встроенных паттернов живые (см. выше). Мёртвый — `SBG_SIG`
(`CBodyComponent::SetBodyGroup`): тело функции переписано, прежней раскладки параметров
(`45 8B F0 8B DA 48 8B F1`) в `client.dll` больше нет нигде, поэтому паттерн не
восстановить без старого `client.dll`. В коде теперь об этом прямо написано:
`fn.set_body_group` останется `nil`, фича выключится, краша не будет.

### `osnova_aa.lua` — кастомный viewmodel (починен 18.11.2026)

Раньше фича была заглушкой (`function VM.set() end`) — «no-op, пока не найдётся
верифицированный call-site». Теперь она работает, и хуки ей вообще не нужны.

Что выяснилось по `client.dll` из `cs2 file`:

* три конвара `viewmodel_offset_x/y/z` регистрируются в самом `client.dll`
  (строки `viewmodel_offset_*`, статические конструкторы вокруг `0x0B3060`), объекты
  `ConVarRef` лежат в `.data` подряд с шагом `0x10`: **`0x252B9A0` / `0x252B9B0` / `0x252B9C0`**;
* `ConVarRef::GetFloat` = `mov rax,[rcx+8]; movss xmm0,[rax+0x58]; ret`
  (две копии в бинаре: `0x160870` и `0x8CEFE0`) ⇒ `[ref+8]` — это `ConVar*`,
  а `ConVar + 0x58` — `m_fValue`;
* функция **`GetViewModelOffsets` = `0x8CEFF0`** каждый кадр читает эти три конвара
  через `GetFloat` и складывает их в `vec3` + `fov` (`out[0..2]`, `out_fov`), который
  затем смещает вьюмодель. Внутри неё три подряд `48 8D 0D` (`lea rcx,[rip+ref]`) —
  ровно наши три `ConVarRef`;
* старый паттерн `40 55 53 56 41 56 41 57 48 8B EC ...` в текущем билде отсутствует
  (пролог переписан) — пересобран новый, уникальный:
  `48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 49 8B E8 48 8B F2 48 8B F9 E8`.

Как это сделано в скрипте (блок `VM` в начале `osnova_aa.lua`):

1. `mem.FindPattern("client.dll", <новый паттерн>)` → адрес `GetViewModelOffsets`;
2. из её тела берутся три `lea rcx,[rip+ref]` → адреса `ConVarRef` (с проверкой,
   что они идут с шагом `0x10`; если нет — fallback на константы `.data`);
3. `ConVar* = *(ref + 8)`, значение пишется прямо в `*(float*)(ConVar + 0x58)`
   как `игровое значение + slider * 0.1` (слайдеры ±30 ⇒ ±3, игровой диапазон ~±2.5);
4. пишем мимо `SetValue`, поэтому `FCVAR_ARCHIVE` не сохраняет наши значения в конфиг,
   а `0/0/0` в слайдерах = «вернуть игровые значения и не трогать конвар вообще»;
5. `VM.uninstall()` возвращает базовые значения (вызывается из `Unload`).

Проверено эмуляцией: блок `VM` вырезан из `osnova_aa.lua` и прогнан под LuaJIT
с настоящим образом `client.dll` (секции разложены по RVA, `ConVarRef`/`ConVar`
подставлены): паттерн находится ровно один раз, ref-ы резолвятся в
`0x252B9A0/B0/C0`, запись/восстановление/кламп работают, fallback-путь тоже.

-- osnova_signatures.lua
-- Централизованная база ПАТТЕРНОВ/СИГНАТУР (эта Lua) для всех остальных
-- скриптов (osnova_aa.lua, osnova_skin.lua, no_visual_duck.lua и т.д.).
--
-- Разделение ответственности:
--   * ОФФСЕТЫ NETVAR-ПОЛЕЙ и ГЛОБАЛОВ (m_iHealth, dwEntityList, dwViewMatrix и т.п.)
--     тянутся динамически с a2x/cs2-dumper (client_dll.json / offsets.json) - они
--     обновляются дампером при каждом патче игры и не должны хардкодиться тут.
--     Для глобалов это основной путь (SIG.resolve_global / SIG.global), паттерн -
--     запасной вариант.
--   * БАЙТОВЫЕ ПАТТЕРНЫ ФУНКЦИЙ (mem.FindPattern) берутся ИЗ ЭТОГО файла -
--     это то, что не публикует cs2-dumper (он даёт только оффсеты, не паттерны).
--
-- ОБНОВЛЕНО 2026-11-18 под текущий билд клиента (client.dll из папки "cs2 file";
-- это тот же билд, что в a2x/cs2-dumper на 2026-11-25):
--   * 193 записи - паттерн жив, rva пересчитан (функция сдвинулась из-за нового билда);
--   * 11 записей - паттерн пересобран заново под новый билд (опознан по совпадению
--                 >=85% байт + локальному сдвигу адресов + уникальности нового паттерна);
--   * 25 записей - паттерн неуникален (несколько совпадений), помечены ambiguous = true:
--                 mem.FindPattern вернёт ПЕРВОЕ совпадение, при необходимости уточняй вручную;
--   * 67 записей - помечены stale = true: под текущий билд запись не работает
--                 (паттерн не находится либо rel32/riprel не разрешается в валидный адрес).
--                 Из них у pPlantedC4s, pSensitivity и pViewToProjectionMatrix оффсет
--                 проставлен прямо из a2x/cs2-dumper offsets.json - их достаёт SIG.resolve_global,
--                 паттерн у них мёртв и работает только как историческая справка;
--                 полный список устаревших - в SIGNATURES.md.
--
-- Проверка корректности обновления: глобалы, разрешённые через паттерны
-- (pEntityList/pGameEntitySystem, pViewMatrix/pWorldToProjectionMatrix, pGameRules,
-- pGlobalVariables, pGlowManager, pLocalPlayerController, pPrediction, pViewRender,
-- pWeaponC4), совпали по адресу с offsets.json из a2x/cs2-dumper - значит база
-- соответствует текущему билду игры.
--
-- kind:
--   raw    - паттерн указывает прямо на начало функции
--   rel32  - паттерн указывает на E8-call, адрес функции нужно разрешить
--            через rel32 (адрес_call + 5 + rel32_значение)
--   riprel - паттерн указывает на инструкцию с RIP-relative адресацией к
--            ГЛОБАЛЬНОЙ ПЕРЕМЕННОЙ/УКАЗАТЕЛЮ (не функции), напр. pGameEntitySystem,
--            pViewMatrix, pWeaponC4 - разрешается так же через rel32, но результат
--            это адрес переменной, а не код
-- флаги:
--   stale = true     - паттерн устарел, mem.FindPattern его не найдёт; resolve_* вернут
--                      nil и текст ошибки вместо мусорного адреса
--   ambiguous = true - паттерн находится в нескольких местах, берётся первое совпадение
--
-- Использование из другого скрипта (пример):
--   local SIG = loadstring(http.Get("<raw-url-до-этого-файла>"))()
--   local addr = SIG.resolve_raw("OverrideView")           -- kind=raw, адрес сразу
--   local addr2 = SIG.resolve_rel32("SomeName", 1)          -- kind=rel32, offset call'а
--   local rva  = SIG.resolve_global("pViewMatrix")          -- глобал: дампер -> паттерн
--   local addr3 = SIG.resolve("GetTickBase")                -- универсально, по kind
--   local off  = SIG.dumper_offset("m_iHealth", "C_BaseEntity") -- netvar из client_dll.json

local SIG = {}

-- Информация о билде, под который обновлена база (для диагностики в скриптах).
SIG.BUILD = {
	updated      = "2026-11-18",
	dumper_build = "a2x/cs2-dumper 2026-11-25",
	entries      = 296,   -- уникальных имён (в файле было 298 строк: SetMeshGroupMask трижды)
	stale        = 67,    -- из них 59 - паттерн в текущем билде не находится вовсе,
	                      -- 8 - находится, но rva/цель не сходятся (6 старых + GetAbsOrigin,
	                      -- GetBombsiteACenter); resolve_* для всех 67 вернут nil
	ambiguous    = 25,
	-- Верификация базы против client.dll/engine2.dll/... из "cs2 file" (18.11.2026):
	verified_ok  = 205,   -- паттерн в правильном месте и (для rel32/riprel) сходится цель
	shifted      = 32,    -- паттерн находится, но по другому адресу (26 с флагом ambiguous,
	                      -- 6 stale) - использовать как есть нельзя
	dead         = 59,    -- паттерн отсутствует в билде (все помечены stale)
}

SIG.DB = {
	["AddNametagEntity"] = { module = "client.dll", rva = 0x800C30, pattern = "40 55 53 56 48 8D AC 24 ? ? ? ? 48 81 EC ? ? ? ? 48 8B DA", kind = "raw" },
	["AddStattrakEntity"] = { module = "client.dll", rva = 0xAE1200, pattern = "48 8B C4 48 89 58 08 48 89 70 10 57 48 83 EC 50 33 F6 8B FA 48 8B D1", kind = "raw" },
	["AnimGraphRebuild"] = { module = "client.dll", rva = 0x934AC0, pattern = "40 55 56 48 83 EC 28 4C 89 74 24 58 48 8B F1 80 FA FF 75 04 0F B6 51 18", kind = "raw" },
	["ApplyEconCustomization"] = { module = "client.dll", rva = 0x7AA6D0, pattern = "48 89 5C 24 ? 57 48 83 EC ? 8B FA 48 8B D9 E8 ? ? ? ? 48 8B CB E8 ? ? ? ? 48 85 C0 74", kind = "raw", ambiguous = true },
	["AutowallInit"] = { module = "client.dll", rva = 0x8E47F0, pattern = "40 53 48 83 EC ? 48 8B D9 48 81 C1 ? ? ? ? E8 ? ? ? ?", kind = "raw", ambiguous = true },
	["AutowallTraceData"] = { module = "client.dll", rva = 0x9912D0, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8B 09", kind = "raw", stale = true },
	["AutowallTracePos"] = { module = "client.dll", rva = 0x80A330, pattern = "40 55 56 41 54 41 55 41 57 48 8B EC", kind = "raw", ambiguous = true },
	["BulkRegenIterator"] = { module = "client.dll", rva = 0x7900E1, pattern = "57 48 83 EC 40 0F B6 F9 E8 ? ? ? ? 48 85 C0 0F 84", kind = "raw", stale = true },
	["C_BaseEntity_ProcessInterpolatedList"] = { module = "client.dll", rva = 0xB00950, pattern = "4C 8B DC 49 89 5B 10 49 89 6B 18 49 89 73 20 57 41 54 41 57 48 83 EC 60 49 C7 43 B0 EF 07 00 00", kind = "raw" },
	["C_BaseEntity_RestoreData"] = { module = "client.dll", rva = 0xB05970, pattern = "40 55 53 56 41 54 41 57 48 8D AC 24 20 FF FF FF 48 81 EC E0 01 00 00 48 8B D9 45 8B E1 48 8B 89", kind = "raw" },
	["C_BaseEntity_SaveData"] = { module = "client.dll", rva = 0xB05B80, pattern = "48 8B C4 55 56 57 41 56 41 57 48 8D A8 E8 FD FF FF 48 81 EC F0 02 00 00 48 83 B9 A0 05 00 00 00", kind = "raw" },
	["C_BaseEntity_StartParticleSystem"] = { module = "client.dll", rva = 0xE5F910, pattern = "48 89 5C 24 08 55 48 8B EC 48 83 EC 40 E8 ? ? ? ? 48 8D 05 ? ? ? ? 33 DB 48 8D 15", kind = "raw" },
	["C_CSWeaponBase_GetEconWpnData"] = { module = "client.dll", rva = 0x80B270, pattern = "40 53 48 83 EC 40 48 8B D9 E8 ? ? ? ? 48 8B C8 E8 ? ? ? ? 48 85 C0 75 ? 48 8B 43 10", kind = "raw" },
	["C_EconEntity_BuildModernWeaponSkinMaterial"] = { module = "client.dll", rva = 0xD8AA10, pattern = "48 85 C9 0F 84 ? ? 00 00 48 8B C4 48 89 50 10 48 89 48 08 55 41 54 41 56 41 57 48 8D A8 B8 FA", kind = "raw", stale = true },
	["CacheParticleEffect"] = { module = "client.dll", rva = 0x7C8210, pattern = "4C 8B DC 53 48 81 EC ? ? ? ? F2 0F 10 05", kind = "raw" },
	["CalcSpread"] = { module = "client.dll", rva = 0xC826B0, pattern = "48 8B C4 48 89 58 ? 48 89 68 ? 48 89 70 ? 57 41 54 41 55 41 56 41 57 48 81 EC ? ? ? ? 4C 63 EA", kind = "raw", stale = true },
	["CalculateInterpolation"] = { module = "client.dll", rva = 0x15E0F40, pattern = "E8 ? ? ? ? 8B 45 ? 3B 45 60 75 04 32 D2 EB 09 BA 01 00 00 00 41 0F 4C D5 C0 EA 07 84 D2 0F 85 87", kind = "rel32" },
	["CalculateWorldSpaceBones"] = { module = "client.dll", rva = 0xA9ABC0, pattern = "48 89 4C 24 ? 55 53 56 57 41 54 41 55 41 56 41 57 B8 ? ? ? ? E8 ? ? ? ? 48 2B E0 48 8D 6C 24 ? 48 8B 81", kind = "raw" },
	-- viewmodel: CalcViewmodel и GetViewModelOffsets в прежней базе указывали на один и тот же
	-- rva (0x851940), т.е. это одна и та же функция. В текущем билде старый пролог
	-- ("40 55 53 56 ...") в бинаре отсутствует - функция найдена по новому паттерну
	-- (0x8CEFF0 в client.dll из "cs2 file"), см. SIGNATURES.md -> "viewmodel offsets".
	["CalcViewmodel"] = { module = "client.dll", rva = 0x8CEFF0, pattern = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 49 8B E8 48 8B F2 48 8B F9 E8", kind = "raw" },
	["CalcViewmodelTransform_v2"] = { module = "client.dll", rva = 0x7A4130, pattern = "48 89 5C 24 20 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 80 48 81 EC 80 01 00 00 48 8B FA", kind = "raw", stale = true },
	["CalcViewmodelView"] = { module = "client.dll", rva = 0xD0C890, pattern = "40 53 48 83 EC 60 48 8B 41 08 49 8B D8 8B 48 30 48 C1 E9 0C F6 C1 01 0F 85 48 01 00 00 41 B8 07", kind = "raw" },
	["ThinkReturn"] = { module = "client.dll", rva = 0x31AA4F, pattern = "BA 04 00 00 00 FF 15 ? ? ? ? 84 C0 0F 84", kind = "raw", ambiguous = true },
	["CAttributeStringFill"] = { module = "client.dll", rva = 0xF767A0, pattern = "E8 ? ? ? ? 41 83 CF 08", kind = "rel32" },
	["CAttributeStringInit"] = { module = "client.dll", rva = 0x5E6DE0, pattern = "E8 ? ? ? ? 48 8D 05 ? ? ? ? 48 89 7D ? 48 89 45 ? 49 8D 4F", kind = "rel32" },
	["ChangeModel"] = { module = "client.dll", rva = 0x964650, pattern = "40 53 48 83 EC ? 48 8B D9 4C 8B C2 48 8B 0D ? ? ? ? 48 8D 54 24", kind = "raw" },
	["TakeDamageOld"] = { module = "client.dll", rva = 0x224270, pattern = "40 55 53 56 57 41 54 48 8D 6C 24 E0 48 81 EC 20 01 00 00 4D 8B E0 48 8B FA 48 8B F1 E8", kind = "raw", stale = true },
	["SetBodygroup"] = { module = "client.dll", rva = 0x8DC780, pattern = "85 D2 0F 88 CB 01 00 00 55 53 56 41 56 48 8B EC 48 83 EC 78 45 8B F0 8B DA 48 8B F1 E8 ? ? ?", kind = "raw", stale = true },
	["SetBodyGroup"] = { module = "client.dll", rva = 0x8DC780, pattern = "85 D2 0F 88 ? ? ? ? 55 53 56 41 56 48 8B EC 48 83 EC 78", kind = "raw", stale = true },
	["CBufferStringInit"] = { module = "client.dll", rva = 0x197E020, pattern = "48 89 5C 24 ? 57 48 83 EC ? 8B 41 ? 48 8D 79", kind = "raw" },
	["HudChat_OnSayText2"] = { module = "client.dll", rva = 0x11AA290, pattern = "48 89 5C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 70 F3 FF FF 48 81 EC 90 0D 00 00 81 A5 DC 0C 00 00 FF FF 0F FF 33 F6 8B 5A 6C 48 8B", kind = "raw" },
	["OnVoteResult"] = { module = "client.dll", rva = 0xE19860, pattern = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 56 41 57 48 81 EC 90 01 00 00 65 48 8B 04 25 58 00 00 00 49 8B E8 44 8B 15 ? ? ? ? 8B FA", kind = "raw", stale = true },
	["EquipItemInLoadout"] = { module = "client.dll", rva = 0x83A9B0, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 89 54 24 ? 57 41 54 41 55 41 56 41 57 48 83 EC ? 0F B7 FA", kind = "raw" },
	["MovementServices_CheckJumpButton"] = { module = "client.dll", rva = 0xB64170, pattern = "4C 89 44 24 18 55 56 41 56 48 8D AC 24 70 ED FF FF B8 90 13 00 00", kind = "raw" },
	["ProcessForceSubtickMoves"] = { module = "client.dll", rva = 0x9D8D80, pattern = "40 55 53 48 8D AC 24 68 FF FF FF 48 81 EC 98 01 00 00 8B 15 ? ? ? ? 48 8B D9 65 48 8B 04 25 58 00 00 00 B9 98 00 00 00 48 8B 04 D0 8B 04 01 39 05 ? ? ? ? 0F 8F B6 07 00 00", kind = "raw", stale = true },
	["QueueForceSubtickMove"] = { module = "client.dll", rva = 0x9CA720, pattern = "48 83 EC 28 8B 0D ? ? ? ? 65 48 8B 04 25 58 00 00 00 BA 98 00 00 00 48 8B 04 C8 8B 04 02 39 05 ? ? ? ? 0F 8F F4 11 00 00", kind = "raw", stale = true },
	["RunCommand_Context"] = { module = "client.dll", rva = 0xA725D0, pattern = "48 8B C4 48 81 EC C8 00 00 00 48 89 58 10 48 89 68 18 48 8B EA 48 89 70 20 48 8B F1 48 89 78 F8", kind = "raw" },
	["ThirdPersonReset"] = { module = "client.dll", rva = 0xACB5E0, pattern = "48 8B 40 08 44 38 ? 75 10 44 88 ? 01", kind = "raw", stale = true },
	["GetItemInLoadout"] = { module = "client.dll", rva = 0x83C780, pattern = "40 55 48 83 EC ? 49 63 E8", kind = "raw" },
	["GetInaccuracy"] = { module = "client.dll", rva = 0x80BEB0, pattern = "48 89 5C 24 ? 55 56 57 48 81 EC ? ? ? ? 44", kind = "raw" },
	["NoSpread1"] = { module = "client.dll", rva = 0xD20E30, pattern = "48 89 5C 24 08 57 48 81 EC F0 00", kind = "raw" },
	["CEconItemCreateInstance"] = { module = "client.dll", rva = 0x1008D90, pattern = "48 83 EC 28 B9 48 00 00 00 E8", kind = "raw", ambiguous = true },
	["GetAttributeDefinitionByName"] = { module = "client.dll", rva = 0x1130910, pattern = "48 89 5C 24 10 48 89 6C 24 18 57 41 56 41 57 48 83 EC 60 48 8D 05", kind = "raw" },
	["GetCustomPaintKitIndex"] = { module = "client.dll", rva = 0x118ECF0, pattern = "48 89 5C 24 ? 57 48 83 EC ? 8B 15 ? ? ? ? 48 8B F9 65 48 8B 04 25 ? ? ? ? B9 ? ? ? ? 48 8B 04 D0 8B 04 01 39 05 ? ? ? ? 0F 8F ? ? ? ? E8 ? ? ? ? 8B 58 ? 39 1D ? ? ? ? 74 ? E8 ? ? ? ? 48 8B 15 ? ? ? ? 48 8B C8 E8 ? ? ? ? 48 89 05 ? ? ? ? 89 1D ? ? ? ? EB ? 48 8B 05 ? ? ? ? 48 85 C0 74", kind = "raw" },
	["QueuePostDataUpdates"] = { module = "client.dll", rva = 0x14C0B20, pattern = "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 40 80 B9 DA 0B 00 00 00 49 8B D8 8B FA 48 8B F1 74 61", kind = "raw", stale = true },
	["BuildBoneMergeWork"] = { module = "client.dll", rva = 0x9CF160, pattern = "40 55 56 57 41 54 41 55 41 56 41 57 48 83 EC 50 48 8D 6C 24 50 80 A1 06 01 00 00 FB 4C 8B F9 80", kind = "raw" },
	["PerformBatchedInvalidatePhysicsRecursive"] = { module = "client.dll", rva = 0x940F40, pattern = "40 57 48 81 EC 90 00 00 00 84 C9 74 4D BF 01 00 00 00 F0 0F C1 3D ? ? ? ? FF C7 83 FF 01 0F 85 63 05 00 00 48 8D 0D ? ? ? ? 48 8D 15", kind = "raw", stale = true },
	["StartHierarchicalAttachment"] = { module = "client.dll", rva = 0xA16C80, pattern = "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 41 54 41 55 41 56 41 57 48 83 EC 30 48 8B F9 8B", kind = "raw" },
	["TraceShape_Client"] = { module = "client.dll", rva = 0x9913B0, pattern = "48 89 5C 24 20 48 89 4C 24 08 55 57 41 54 41 55 41 56 48 8D AC 24 10 E0 FF FF B8 F0 20 00 00", kind = "raw", stale = true },
	["OnGlowTypeChanged"] = { module = "client.dll", rva = 0xBA64A0, pattern = "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B 05 ? ? ? ? 48 8B D9 F3 0F 10 41 4C", kind = "raw" },
	["CInputPtrGlobal"] = { module = "client.dll", rva = 0x2079860, pattern = "4C 8B 05 ? ? ? ? 41 8B 80 50 0B 00 00 85 C0", kind = "riprel", ambiguous = true },
	["ClearHUDWeaponIcon"] = { module = "client.dll", rva = 0xEAC740, pattern = "E8 ? ? ? ? 8B F8 C6 84 24 ? ? ? ? ?", kind = "rel32" },
	["Client_DispatchSpawn"] = { module = "client.dll", rva = 0x15ED270, pattern = "4C 8B DC 55 56 48 83 EC 78 49 8B 68 08 48 8B F1 48 85 ED 0F 84 72 01 00 00 49 89 5B 08 49 8D 4B", kind = "raw" },
	["ClientModeCSNormal_OnEvent"] = { module = "client.dll", rva = 0xCFD560, pattern = "40 53 57 48 81 EC 78 02 00 00 48 8B CA 48 8B FA", kind = "raw" },
	["OnPostDataUpdate"] = { module = "client.dll", rva = 0xA3E910, pattern = "48 89 5C 24 08 48 89 74 24 18 55 57 41 56 48 8B EC 48 83 EC 50 45 8B F1 48 8B FA 48 8B F1 45 85", kind = "raw" },
	["ComputeRandomSeed"] = { module = "client.dll", rva = 0xD20E30, pattern = "48 89 5C 24 ? 57 48 81 EC ? ? ? ? ? ? ? ? 48 8D 8C 24", kind = "raw" },
	["ConCommand_firstperson"] = { module = "client.dll", rva = 0xB5E850, pattern = "48 83 EC 28 48 8B 0D ? ? ? ? 48 8D 54 24 ? 48 8B 01 FF 90 10 03 00 00 83 7C 24 ? 00 75 ? 48 8B 05 ? ? ? ? C6 80 29 02 00 00 00 C7 80 A8 06 00 00 00", kind = "raw" },
	["ConCommand_thirdperson"] = { module = "client.dll", rva = 0xB5E930, pattern = "48 83 EC 38 48 8B 0D ? ? ? ? 48 8D 54 24 ? 48 8B 01 FF 90 10 03 00 00 83 7C 24 ? 00 0F 85 ? ? ? ? 4C 8B 05 ? ? ? ? 41 8B 80 50 0B 00 00", kind = "raw" },
	["ConvarGet"] = { module = "client.dll", rva = 0x8C1FF2, pattern = "8B D0 48 8D 0D ? ? ? ? E8 ? ? ? ? 0F 10 45 ? 83 F0 74", kind = "raw", stale = true },
	["Constructor"] = { module = "client.dll", rva = 0xE24EF0, pattern = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC 30 48 8B F1 48 8B FA B9 ? ? ? ? E8 ? ? ? ? 48 8B D8 48 85 C0 74", kind = "raw", ambiguous = true },
	["StartDefuse"] = { module = "client.dll", rva = 0x7B22D0, pattern = "40 55 53 56 48 8D AC 24 C0 FE FF FF 48 81 EC 40 02 00 00 48 8B DA 48 8B F1 BA FF FF FF FF", kind = "raw", stale = true },
	["Update"] = { module = "client.dll", rva = 0xB514D0, pattern = "48 8B C4 89 50 ? 48 89 48 ? 55 53 57", kind = "raw", stale = true },
	["CreateBaseTypeCache"] = { module = "client.dll", rva = 0x1628340, pattern = "40 57 48 83 EC ? 4C 8B 49 ? 44 8B D2", kind = "raw" },
	["CreateEconItem"] = { module = "client.dll", rva = 0x10DE420, pattern = "48 83 EC 28 B9 48 00 00 00 E8 ? ? ? ? 48 85", kind = "raw" },
	["CreateEntityByClassName"] = { module = "client.dll", rva = 0x17833D6, pattern = "4C 8D 05 ? ? ? ? 4C 8B CF BA 03 00 00 00 FF 15 ? ? ? ? EB ? 0F B7 C8 48", kind = "raw" },
	["CreateInterface"] = { module = "client.dll", rva = 0x19CE200, pattern = "4C 8B 0D ? ? ? ? 4C 8B D2 4C 8B D9 4D 85 C9 74 ? 49 8B 41 08", kind = "raw" },
	["CreateMove"] = { module = "client.dll", rva = 0xC621E0, pattern = "48 8B C4 4C 89 40 18 48 89 48 08 55 53 41 54 41 55", kind = "raw", stale = true },
	["CreateNewSubtickMoveStep"] = { module = "client.dll", rva = 0x4F8D00, pattern = "E8 ? ? ? ? 48 8B D0 48 8B CE E8 ? ? ? ? 48 8B C8", kind = "rel32" },
	["CreateParticleEffect"] = { module = "client.dll", rva = 0xA116A0, pattern = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? F3 0F 10 1D ? ? ? ? 41 8B F8 8B DA 4C 8D 05", kind = "raw" },
	["CreateSOSubclassEconItem"] = { module = "client.dll", rva = 0x10DE420, pattern = "48 83 EC 28 B9 48 00 00 00 E8 ? ? ? ? 48 85", kind = "raw" },
	["CreateSubtickMoveStep"] = { module = "client.dll", rva = 0x4F8D00, pattern = "E8 ? ? ? ? 48 8B D0 49 8D 4E ? E8 ? ? ? ? 4C 8B C8 4C 8D 43 ? 49 8B D1 48 8B CE E8 ? ? ? ? 48 8B D8 48 85 C0 0F 84 ? ? ? ? 48 3B 06 0F 83 ? ? ? ? 0F B7 00 66 C7 45 ? ? ? 66 3B 45 ? 74 ? E9 ? ? ? ? 40 80 FF ? 0F 85 ? ? ? ? 41 83 4E", kind = "rel32" },
	["CreateTrace"] = { module = "client.dll", rva = 0x883380, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 41 56 41 57 48 83 EC ? ? ? ? ? 4D 8D 71", kind = "raw" },
	["BuildTemplateMaterialFromFile"] = { module = "client.dll", rva = 0x13CF710, pattern = "48 89 54 24 10 55 53 41 55 41 57 48 8D AC 24 18 F9 FF FF 48 81 EC E8 07 00 00 4C 8B FA 48 85 D2", kind = "raw", stale = true },
	["CSBaseGunFireData"] = { module = "client.dll", rva = 0x15FFB40, pattern = "48 8B C4 55 53 56 57 41 54 41 55 41 56 41 57 48 8D 68 A8 48 81 EC ? ? ? ? 4C 8B 69", kind = "raw" },
	["GetTransformsForHitboxList"] = { module = "client.dll", rva = 0xA1D490, pattern = "48 89 5C 24 18 55 56 57 41 55 41 57 48 81 EC A0 00 00 00 49 63 28 4D 8B F8 48 8B FA 48 8B D9 85", kind = "raw", stale = true },
	["OnBodyGroupChoiceChanged"] = { module = "client.dll", rva = 0xA280E0, pattern = "48 89 5C 24 08 57 48 83 EC 20 49 63 D8 49 8B F9 45 85 C0 78 20 3B 99 18 02 00 00 7D 18", kind = "raw", stale = true },
	["OnSkeletonModelChanged"] = { module = "client.dll", rva = 0xAB5790, pattern = "49 8B 00 48 89 81 B8 00 00 00 C6 81 B0 00 00 00 01 C3", kind = "raw" },
	["PostDataUpdate"] = { module = "client.dll", rva = 0xAB6850, pattern = "48 8B C4 4C 89 40 18 89 50 10 55 57 48 8D A8 68 FE FF FF 48 81 EC 88 02 00 00 48 89 70 E0 48 8B", kind = "raw" },
	["SetMaterialGroup"] = { module = "client.dll", rva = 0xA2F600, pattern = "3B 91 C4 03 00 00 74 24 89 91 C4 03 00 00 48 8B 81 28 02 00 00 48 85 C0 74 12", kind = "raw", stale = true },
	["Shutdown"] = { module = "client.dll", rva = 0xAE8C60, pattern = "48 89 5C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 81 EC 40 02 00 00 8B 0D ? ? ? ? BA 02 00 00", kind = "raw", stale = true },
	["ParseSubtickDuration"] = { module = "client.dll", rva = 0xAF350, pattern = "40 55 48 8D AC 24 70 FD FF FF 48 81 EC 90 03 00 00 F2 0F 10 05 ? ? ? ? 48 8D 05", kind = "raw" },
	["ParseSubtickFraction"] = { module = "client.dll", rva = 0xAF690, pattern = "40 55 48 8D AC 24 40 FE FF FF 48 81 EC C0 02 00 00 F2 0F 10 05 ? ? ? ? 48 8D 05", kind = "raw" },
	["CompositeMaterialInput_AddToTail"] = { module = "client.dll", rva = 0x7FED62, pattern = "41 B9 88 02 00 00 8B 57 14 81 E2 FF FF FF 3F 8D 71 01 44 8B C6 FF 15", kind = "raw" },
	["DamageFeedbackEmitter"] = { module = "client.dll", rva = 0x822540, pattern = "48 89 4C 24 08 55 53 41 54 41 55 41 57 48 8D AC 24 E0 FE FF FF 48 81 EC 20 02 00 00 48 83 79 38", kind = "raw", stale = true },
	["DestroyParticle"] = { module = "client.dll", rva = 0x9D5930, pattern = "83 FA ? 0F 84 ? ? ? ? 41 54", kind = "raw" },
	["DispatchEffect"] = { module = "client.dll", rva = 0x35AAC0, pattern = "48 89 5C 24 ? 57 48 83 EC ? 48 8B F9 48 8B DA 48 8D 4C 24", kind = "raw", ambiguous = true },
	["DispatchSpawn_caller"] = { module = "client.dll", rva = 0x15ED270, pattern = "4C 8B DC 55 56 48 83 EC 78 49 8B 68 08 48 8B F1 48 85 ED 0F 84 72 01 00 00", kind = "raw" },
	["DispatchUpdateOnRemove"] = { module = "client.dll", rva = 0x15EAD10, pattern = "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 41 56 41 57 48 8B EC 48 83 EC 60 48 8D B9 80 00 00 00 45 33 FF 4D 8B F0", kind = "raw" },
	["DrawCrosshair"] = { module = "client.dll", rva = 0x829D30, pattern = "48 89 5C 24 08 57 48 83 EC 20 48 8B D9 E8 ? ? ? ? 48 85", kind = "raw" },
	["DrawLegs"] = { module = "client.dll", rva = 0x1102F00, pattern = "40 55 53 56 41 56 41 57 48 8D AC 24 ? ? ? ? 48 81 EC ? ? ? ? F2 0F 10 42", kind = "raw", stale = true },
	["DrawOverHead"] = { module = "client.dll", rva = 0xAFB860, pattern = "40 53 48 83 EC ? 48 8B D9 83 FA ? 75 ? 48 8B 0D ? ? ? ? 48 8D 54 24 ? 48 8B 01 FF 90 ? ? ? ? 8B 10", kind = "raw" },
	["DrawScopeOverlay"] = { module = "client.dll", rva = 0x8E1960, pattern = "48 8B C4 53 57 48 83 EC ? 48 8B FA", kind = "raw" },
	["DrawSmokeArray"] = { module = "client.dll", rva = 0xC7EE40, pattern = "40 55 41 54 41 55 48 8D AC 24 ? ? ? ? 48 81 EC ? ? ? ? 4C 8B E2", kind = "raw", stale = true },
	["DrawSmokeVertex"] = { module = "client.dll", rva = 0xD1DB20, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 41 56 41 57 48 83 EC ? 48 8B 9C 24 ? ? ? ? 4D 8B F8", kind = "raw" },
	["DrawTeamIntro"] = { module = "client.dll", rva = 0x76A470, pattern = "48 83 EC ? ? ? ? ? 44 38 89", kind = "raw" },
	["DrawViewPunch2"] = { module = "client.dll", rva = 0x882CA0, pattern = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 40 49 8B E9 49 8B F8", kind = "raw" },
	["EmitPanoramaSound"] = { module = "client.dll", rva = 0xC04640, pattern = "40 53 48 81 EC ? ? ? ? ? ? ? 48 8B 05", kind = "raw" },
	["EmitSoundByHandle"] = { module = "client.dll", rva = 0xC043F0, pattern = "40 53 48 83 EC 30 4C 89 4C 24 20 48 8B D9 45 8B C8 4C 8B C2 48 8B D1 48 8D 0D ?? ?? ?? ?? E8", kind = "raw" },
	["FindHudElement"] = { module = "client.dll", rva = 0xE7F219, pattern = "48 8D 15 ? ? ? ? 45 33 C0 B9 ? ? ? ? FF 15 ? ? ? ? EB ? 48 8B 15", kind = "raw" },
	["FindSOCache"] = { module = "client.dll", rva = 0x19BB2C0, pattern = "48 89 5C 24 08 57 48 83 EC 30 4C 8B 52 08 48 8B D9 8B 0A", kind = "raw" },
	["FirstPersonLegs"] = { module = "client.dll", rva = 0x1102F00, pattern = "40 55 53 56 41 56 41 57 48 8D AC 24 ? ? ? ? 48 81 EC ? ? ? ? F2 0F 10 42", kind = "raw", stale = true },
	["FlashOverlay"] = { module = "client.dll", rva = 0x11DCF90, pattern = "85 D2 0F 88 ? ? ? ? 48 89 4C 24 08 55 56", kind = "raw" },
	["ForceButtonsDown"] = { module = "client.dll", rva = 0x9D2F60, pattern = "40 53 57 41 56 48 81 EC ? ? ? ? 48 83 79", kind = "raw", stale = true },
	["FrameStageNotify"] = { module = "client.dll", rva = 0xAD5720, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 57 48 83 EC ? 48 8B F9 33 ED", kind = "raw", ambiguous = true },
	["FX_FireBullets"] = { module = "client.dll", rva = 0xC81E40, pattern = "48 8B C4 4C 89 48 20 48 89 50 10 55 53 57 41 54 41 55 48 8D A8 58 FB FF FF 48 81 EC A0 05 00 00", kind = "raw", stale = true },
	["GameEventManager_AddListener"] = { module = "client.dll", rva = 0x93C8D0, pattern = "48 89 5C 24 10 48 89 6C 24 18 56 57 41 56 48 83 EC 50 41 0F B6 E9 48 8D 99 E0 00 00 00 49 8B F0", kind = "raw", stale = true },
	["GameEventManager_UnserializeEvent"] = { module = "client.dll", rva = 0xA1DC90, pattern = "48 8B C4 48 89 50 10 55 41 54 41 55 41 56 48 8D 68 D8 48 81 EC 08 01 00 00 48 89 58 D8 4C 8D B1", kind = "raw" },
	["GameTraceLine"] = { module = "client.dll", rva = 0x708920, pattern = "4C 8B DC 49 89 5B 08 49 89 6B 10 49 89 73 18 57 41 56 41 57 48 81 EC B0 00 00 00 0F 57 C0 4C 8B F9 66 0F 7F 44 24 70", kind = "raw", stale = true },
	-- GetAbsOrigin/GetBombsiteACenter: короткие 9-байтные обрывки, rva не сходится ни как
	-- код, ни как глобал (проверено 18.11.2026 по "cs2 file") - помечены stale, чтобы
	-- resolve_* вернул nil, а не случайный адрес. Нужен ре-реверс.
	["GetAbsOrigin"] = { module = "client.dll", rva = 0x671D3, pattern = "F8 ? 75 ? E8 ? ? ? ? F3", kind = "riprel", stale = true },
	["GetAttributeDefByName"] = { module = "client.dll", rva = 0x1130910, pattern = "48 89 5C 24 10 48 89 6C 24 18 57 41 56 41 57 48 83 EC 60 48 8D 05", kind = "raw" },
	["GetBaseEntity"] = { module = "client.dll", rva = 0x9F6210, pattern = "4C 8D 49 ? 81 FA", kind = "raw" },
	["GetBombsiteACenter"] = { module = "client.dll", rva = 0x8CD0B0, pattern = "54 24 ? E8 ? ? ? ? EB 0A", kind = "riprel", stale = true },
	["GetBombsiteBCenter"] = { module = "client.dll", rva = 0x84FDD0, pattern = "EB 0A 48 8D 54 24 ? E8 ? ? ? ? F2", kind = "riprel", stale = true },
	["GetBonePositionByName"] = { module = "client.dll", rva = 0x952BE0, pattern = "40 53 48 83 EC ? 48 8B 89 ? ? ? ? 48 8B DA 48 8B 01 FF 50 ? 48 8B C8", kind = "raw" },
	["GetChatObject"] = { module = "client.dll", rva = 0x11A9D70, pattern = "E8 ? ? ? ? 48 8B E8 48 85 C0 0F 84 ? ? ? ? 4C 8D 05", kind = "rel32" },
	["GetClientSystem"] = { module = "client.dll", rva = 0x1048470, pattern = "E8 ? ? ? ? 48 8B C8 E8 ? ? ? ? 8B D8 85 C0 74 33", kind = "rel32", stale = true },
	["GetControllerCmd"] = { module = "client.dll", rva = 0x9447B0, pattern = "40 53 48 83 EC 20 8B DA E8 ? ? ? ? 4C", kind = "raw" },
	["GetEconItemSystem"] = { module = "client.dll", rva = 0x10BCF60, pattern = "48 83 EC 28 48 8B 05 ? ? ? ? 48 85 C0 0F 85 ? ? ? ? 48 89 5C 24 ? B9 10 00 00 00 48 89 7C 24 ? E8 ? ? ? ? 33 FF 48 8B D8 48 85 C0 74 ? 48 8D 05 ? ? ? ? 48 89 7B ? B9 A0 09 00 00 48 89 03 E8 ? ? ? ? 48 85 C0 74 ? 48 8B C8 E8 ? ? ? ? 48 8B F8 48 8D 05 ? ? ? ? 48 89 7B ? 48 89 03 48 8B C7", kind = "raw", stale = true },
	["GetEntityByIndex"] = { module = "client.dll", rva = 0x9F6210, pattern = "4C 8D 49 ? 81 FA", kind = "raw" },
	["GetEntityHandle"] = { module = "client.dll", rva = 0x9DCF60, pattern = "48 85 C9 74 32 48 8B 49 10 48 85 C9 74 29 44 8B 41 10 BA", kind = "raw" },
	["GetGameModeName"] = { module = "client.dll", rva = 0xFA04D0, pattern = "48 83 EC ? 48 8B 0D ? ? ? ? ? ? ? FF 90 ? ? ? ? 48 85 C0 74 ? 48 8B 0D ? ? ? ? ? ? ? 4C 8B 42", kind = "raw" },
	["GetGlowColor"] = { module = "client.dll", rva = 0xBA3E10, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8B F2 48 8B F9 48 8B 54 24", kind = "raw" },
	["GetHitGroup"] = { module = "client.dll", rva = 0xAA7A70, pattern = "40 53 48 83 EC 20 48 83 79 10 00 48 8B D9 74 16 E8 ?? ?? ?? ?? 84 C0 75 0D 48 8B 43 10 8B 40 38", kind = "raw" },
	["GetInventoryManager"] = { module = "client.dll", rva = 0x7C8180, pattern = "E8 ? ? ? ? 48 8B D3 48 8B C8 4C 8B 00 41 FF 90 00 02", kind = "rel32", stale = true },
	["GetItemViewByID"] = { module = "client.dll", rva = 0x1133AA0, pattern = "48 89 54 24 ? 53 48 83 EC ? 48 8B D9 48 85 D2 75 ? 33 C0 48 83 C4 ? 5B C3 48 83 C1 38 48 8D", kind = "raw" },
	["GetLocalControllerById"] = { module = "client.dll", rva = 0x96AC20, pattern = "48 83 EC 28 83 F9 FF 75 ? 48 8B 0D ? ? ? ? 48 8D 54 24 ? 48 8B 01 FF 90 ? ? ? ? 8B 08 48 63 C1 4C 8D 05", kind = "raw" },
	["GetLocalPawn"] = { module = "client.dll", rva = 0x96AC20, pattern = "48 83 EC ? 83 F9 ? 75 ? 48 8B 0D ? ? ? ? 48 8D 54 24 ? ? ? ? FF 90 ? ? ? ? ? ? 48 63 C1 4C 8D 05", kind = "raw" },
	["GetMapName"] = { module = "client.dll", rva = 0xFAB4D0, pattern = "48 83 EC ? 48 8B 0D ? ? ? ? ? ? ? FF 90 ? ? ? ? 48 8B C8 48 83 C4", kind = "raw" },
	["GetMatrixForView"] = { module = "client.dll", rva = 0x160F90, pattern = "40 53 48 83 EC 60 0F 29 74 24 50 0F 57 DB F3 0F 10 ? ? ? ? ? 49 8B D8", kind = "raw" },
	["GetPlayerInterp"] = { module = "client.dll", rva = 0x93FAA0, pattern = "40 53 48 83 EC ? 48 8B D9 48 8B 0D ? ? ? ? 48 83 C1", kind = "raw" },
	["GetPlayerTeamName"] = { module = "client.dll", rva = 0xFB4F40, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8B CA 48 8B EA", kind = "raw" },
	["GetRemovedAimpunch"] = { module = "client.dll", rva = 0x112DD7, pattern = "F2 0F 10 44 24 ? F2 0F 11 84 24 ? ? ? ? FF 15", kind = "raw", ambiguous = true },
	["GetRemovedAimPunch_E8"] = { module = "client.dll", rva = 0x8CCEB0, pattern = "E8 ? ? ? ? 4C 8B C0 48 8D 55 ? 48 8B CB E8 ? ? ? ? 48 8D 0D", kind = "rel32" },
	["GetServerName"] = { module = "client.dll", rva = 0xFBA210, pattern = "40 53 48 83 EC ? 48 8B D9 48 8B 0D ? ? ? ? 48 85 C9 74 ? E8 ? ? ? ? 48 85 C0", kind = "raw" },
	["GetSurfaceData"] = { module = "client.dll", rva = 0x9E2EC0, pattern = "E8 ? ? ? ? 80 78 18 00", kind = "rel32" },
	["GetTickBase"] = { module = "client.dll", rva = 0x944510, pattern = "E8 ? ? ? ? EB ? 48 8B 05 ? ? ? ? 8B 40", kind = "rel32" },
	["GetUserCmdManager"] = { module = "client.dll", rva = 0x944840, pattern = "41 56 41 57 48 83 EC ? 48 8D 54 24", kind = "raw" },
	["GetViewAngles"] = { module = "client.dll", rva = 0xB6BA40, pattern = "4C 8B C1 85 D2 74 08 48 8D 05 ? ? ? ? C3", kind = "raw" },
	["GetViewModelOffsets"] = { module = "client.dll", rva = 0x8CEFF0, pattern = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 49 8B E8 48 8B F2 48 8B F9 E8", kind = "raw" },
	["GetWeaponInAccuracyRecoveryTime"] = { module = "client.dll", rva = 0x7981D0, pattern = "E8 ? ? ? ? F3 0F 10 B7 ? ? ? ? F3 0F 5E F8", kind = "rel32", stale = true },
	["GetWorldFovResolver"] = { module = "client.dll", rva = 0x88A8D0, pattern = "40 53 48 83 EC 50 48 8B D9 E8 ? ? ? ? 48 85 C0 74 ? 48 8B C8 48 83 C4 50 5B E9", kind = "raw" },
	["GlobalLightUpdateState"] = { module = "client.dll", rva = 0xA8E380, pattern = "40 57 48 81 EC C0 00 00 00 48 8B F9 BA FF FF FF FF 48 8D 0D ? ? ? ? E8", kind = "raw", stale = true },
	["GloveApply_PerTick"] = { module = "client.dll", rva = 0xBC4D60, pattern = "40 55 56 57 48 8D AC 24 ? ? ? ? 48 81 EC ? ? ? ? 48 8B B9 A0 00 00 00", kind = "raw", stale = true },
	["GlowObjectManager_GetInstance"] = { module = "client.dll", rva = 0xBA3F20, pattern = "48 8B 05 ? ? ? ? C3 CC CC CC CC CC CC CC CC 8B 41 38 C3", kind = "raw" },
	["HandleEntityList"] = { module = "client.dll", rva = 0x1C3C50, pattern = "E8 ? ? ? ? 84 C0 74 ? 48 63 03", kind = "rel32", stale = true },
	["HandleTeamIntro"] = { module = "client.dll", rva = 0x76A470, pattern = "48 83 EC ? ? ? ? ? 44 38 89", kind = "raw" },
	["HudChatPrintf"] = { module = "client.dll", rva = 0x11A77D0, pattern = "E8 ? ? ? ? 49 8B 4E 20 BA ? ? ? ?", kind = "rel32" },
	["InfoForResourceTypeCCompositeMaterial_TypeManager"] = { module = "client.dll", rva = 0x14EA040, pattern = "40 55 41 56 48 83 EC 68 48 8B EA 83 F9 06 0F 87 B4 02 00 00", kind = "raw" },
	["InitFilter"] = { module = "client.dll", rva = 0x353620, pattern = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 0F B6 41 ? 33 FF 24 C9 C7 41 ?", kind = "raw" },
	["InitPlayerMovementTraceFilter"] = { module = "client.dll", rva = 0x8BDAC0, pattern = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 0F B6 41 ? 33 FF C7 41 ?", kind = "raw" },
	["InsecureEmitter"] = { module = "client.dll", rva = 0xCEDD10, pattern = "48 89 5C 24 20 56 48 83 EC 20 48 8B D9 48 89 6C 24 30 48 8B E9 48 8B 0D ? ? ? ? 48 8B 01", kind = "raw" },
	["IsDemoOrHltv"] = { module = "client.dll", rva = 0xFD29A0, pattern = "48 83 EC ? 48 8B 0D ? ? ? ? ? ? ? FF 90 ? ? ? ? 84 C0 75 ? 38 05", kind = "raw" },
	["IsLocalPlayerWatchingOwnDemo"] = { module = "client.dll", rva = 0xFD3D50, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 56 57 41 56 48 83 EC ? 48 8B CA", kind = "raw" },
	["IsOverwatch"] = { module = "client.dll", rva = 0xF07840, pattern = "48 83 EC ? E8 ? ? ? ? 0F B6 40 ? 48 83 C4 ? C3", kind = "raw", ambiguous = true },
	["KillFeedbackEmitter"] = { module = "client.dll", rva = 0x8C8D10, pattern = "48 89 5C 24 08 48 89 74 24 18 48 89 7C 24 20 55 41 56 41 57 48 8B EC 48 81 EC 80 00 00 00 44 8B", kind = "raw" },
	["LevelInit"] = { module = "client.dll", rva = 0x959BF0, pattern = "40 55 56 41 56 48 8D 6C 24 ? 48 81 EC ? ? ? ? 48", kind = "raw" },
	["LevelShutdown"] = { module = "client.dll", rva = 0xAC04E0, pattern = "48 83 EC ? 48 8B 0D ? ? ? ? 48 8D 15", kind = "raw", ambiguous = true },
	["LookupBone"] = { module = "client.dll", rva = 0x952BE0, pattern = "E8 ? ? ? ? 48 8B 8D ? ? ? ? B3", kind = "rel32" },
	["ManageGlowSceneObject"] = { module = "client.dll", rva = 0xB72AD0, pattern = "E8 ? ? ? ? 48 8B 4F ? 0F 28 7C", kind = "riprel" },
	["MarkInterpLatchFlagsDirty"] = { module = "client.dll", rva = 0x2251A0, pattern = "40 53 56 57 48 83 EC ? 80 3D ? ? ? ? 00", kind = "raw" },
	["MatchFoundHandler"] = { module = "client.dll", rva = 0xCFE130, pattern = "48 85 D2 0F 84 ? ? ? ? 48 8B C4 55 53 56 57 48 8D A8", kind = "raw" },
	["ModernSubtickJumpCheck"] = { module = "client.dll", rva = 0x8C36E0, pattern = "48 89 5C 24 08 48 89 6C 24 10 57 48 83 EC 30 48 8B EA 48 8B D9 48 8B 49 08 BA 02 00 00 00 E8 ? ? ? ? 48 8B 7B 08 48 83 7F 38 00", kind = "raw" },
	["ModulationUpdate"] = { module = "client.dll", rva = 0xA713D0, pattern = "48 89 5C 24 08 57 48 83 EC 20 8B FA 48 8B D9 E8 ? ? ? ? 84 C0 0F 84", kind = "raw" },
	["NoClipOnChange"] = { module = "client.dll", rva = 0x167150, pattern = "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 48 8B EC 48 83 EC 30 48 8D 05", kind = "raw", ambiguous = true },
	["OnAddEntity"] = { module = "client.dll", rva = 0x9F73C0, pattern = "48 89 74 24 ? 57 48 83 EC ? 41 B9 ? ? ? ? 41 8B C0 41 23 C1 48 8B F2 41 83 F8 ? 48 8B F9 44 0F 45 C8 41 81 F9 ? ? ? ? 73 ? FF 81", kind = "raw" },
	["OnRemoveEntity"] = { module = "client.dll", rva = 0x9F7E40, pattern = "48 89 74 24 ? 57 48 83 EC ? 41 B9 ? ? ? ? 41 8B C0 41 23 C1 48 8B F2 41 83 F8 ? 48 8B F9 44 0F 45 C8 41 81 F9 ? ? ? ? 73 ? FF 89", kind = "raw" },
	["PanoramaEvent"] = { module = "client.dll", rva = 0xD57A40, pattern = "40 56 57 41 57 48 83 EC ? 48 8B 3D ? ? ? ? 4D 85 C0", kind = "raw" },
	["ParticleCollection"] = { module = "client.dll", rva = 0x1F52E0, pattern = "48 89 5C 24 ? 57 48 83 EC ? 0F 28 05", kind = "raw", ambiguous = true },
	["pClientMode"] = { module = "client.dll", rva = 0x25722C0, pattern = "48 8D 0D ? ? ? ? 48 69 C0 ? ? ? ? 48 03 C1 C3 CC CC", kind = "riprel" },
	["pCSGOInput"] = { module = "client.dll", rva = 0x2237210, pattern = "48 8B 0D ? ? ? ? 4C 8B C6 8B 10 E8", kind = "riprel" },
	["pCvar"] = { module = "client.dll", rva = 0x2558308, pattern = "48 83 EC ? ? 8B ? ? ? ? ? 48 8D 54 ? ? 4C", kind = "riprel", stale = true },
	["pEntityList"] = { module = "client.dll", rva = 0x27145B0, pattern = "48 89 0D ? ? ? ? E9 ? ? ? ? CC", kind = "riprel" },
	["pEntitySystem"] = { module = "client.dll", rva = 0x2544CE0, pattern = "48 89 ? ? ? ? ? 4C 63 ? ? ? ? ? 44 3B ? ? ? ? ? 0F", kind = "riprel" },
	["pGameEntitySystem"] = { module = "client.dll", rva = 0x27145B0, pattern = "48 8B 1D ? ? ? ? 48 89 1D ? ? ? ?", kind = "riprel" },
	["pGameRules"] = { module = "client.dll", rva = 0x255E3F8, pattern = "48 8B 1D ? ? ? ? 48 8D 54 24 ? 0F 28 D0 48 8D 4C 24 ?", kind = "riprel" },
	["pGameTraceManager"] = { module = "client.dll", rva = 0x2221B10, pattern = "48 8B 0D ? ? ? ? 48 8B D0 C7 44 24 ? 04 00 00 00 48 C7 44 24 ? 01 30 1C 00", kind = "riprel" },
	["pGetBBox"] = { module = "client.dll", rva = 0x255E3F8, pattern = "48 8B 0D ? ? ? ? 48 85 C9 74 ? ? ? ? 48 FF A0 ? ? ? ? 48 8D 05", kind = "riprel" },
	["pGetRenderFov"] = { module = "client.dll", rva = 0x88A8D0, pattern = "E8 ? ? ? ? F3 0F 11 06 48 8B 5C 24 58", kind = "rel32" },
	["pGlobalVariables"] = { module = "client.dll", rva = 0x222AAD0, pattern = "48 89 15 ? ? ? ? 48 89 42", kind = "riprel" },
	["pGlowManager"] = { module = "client.dll", rva = 0x255B110, pattern = "48 8B 05 ? ? ? ? C3 CC CC CC CC CC CC CC CC 8B 41", kind = "riprel" },
	["pHudPanel"] = { module = "client.dll", rva = 0x25CF6C8, pattern = "48 89 35 ? ? ? ? E8 ? ? ? ? 48 85", kind = "riprel" },
	["PhysicsRunThink_Ctrl"] = { module = "client.dll", rva = 0x960E90, pattern = "48 89 5C 24 ? 57 48 81 EC ? ? ? ? ? ? ? 48 8B F9 FF 90", kind = "raw" },
	["PhysicsRunThink_Pawn"] = { module = "client.dll", rva = 0xB12380, pattern = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 8B 81 ? ? ? ? 48 8B F9", kind = "raw", ambiguous = true },
	["PlayParticleEffect"] = { module = "client.dll", rva = 0xA3CB40, pattern = "48 89 5C 24 ? 48 89 7C 24 ? 55 41 56 41 57 48 8D 6C 24 ? 48 81 EC ? ? ? ? 48 8B D9", kind = "raw" },
	["PlayVSound_client"] = { module = "client.dll", rva = 0x16261A0, pattern = "48 89 5C 24 ? 48 89 74 24 ? 48 89 7C 24 ? 55 48 8D 6C 24 ? 48 81 EC ? ? ? ? 33 FF", kind = "raw" },
	["pLocalPlayerController"] = { module = "client.dll", rva = 0x2536300, pattern = "48 8B 05 ? ? ? ? 41 89 BE", kind = "riprel" },
	["pMainMenuPanel"] = { module = "client.dll", rva = 0x23A3698, pattern = "EC ? 48 8B 05 ? ? ? ? 48 8D 15 ? ? ? ? 48", kind = "riprel", ambiguous = true },
	["PostProcessQuery"] = { module = "client.dll", rva = 0x16A9E0, pattern = "48 89 5C 24 08 66 41 0F 6E C8 48 8D 1D ? ? ? ? 66 0F 70 C9 00 4C 8B DA 4C 8B D1 0F 1F 40 00 45 33 C0 49 8B C2", kind = "raw", ambiguous = true },
	["pParticleManager"] = { module = "client.dll", rva = 0x2221EF8, pattern = "48 8B 0D ? ? ? ? 41 B8 ? ? ? ? F3 0F 11 74 24 ? 48 C7 44 24 ? ? ? ? ?", kind = "riprel" },
	["pPlantedC4s"] = { module = "client.dll", rva = 0x24C4F68, pattern = "0F ? ? ? ? ? 39 ? ? ? ? ? 7E ? 48 8B 0D", kind = "riprel", stale = true },
	["pPrediction"] = { module = "client.dll", rva = 0x255E9C0, pattern = "48 8D 05 ? ? ? ? C3 CC CC CC CC CC CC CC CC 40 53 56 41 54", kind = "riprel" },
	["ProcessImpacts"] = { module = "client.dll", rva = 0xA65DA0, pattern = "48 8B C4 53 56 41 55", kind = "raw" },
	["ProcessMovement"] = { module = "client.dll", rva = 0xA70AA0, pattern = "E8 ? ? ? ? 48 8B 06 48 8B CE FF 90 ? ? ? ? 48 85 DB", kind = "rel32" },
	["ProcessSubTickInput"] = { module = "client.dll", rva = 0xB5AE80, pattern = "89 54 24 10 48 89 4C 24 08 53 56 57 48 83 EC 70", kind = "raw" },
	["pSensitivity"] = { module = "client.dll", rva = 0x255BBC8, pattern = "48 8D 0D ? ? ? ? 66 0F 6E CD", kind = "riprel", stale = true },
	["pUiEngine"] = { module = "client.dll", rva = 0x24FEAF0, pattern = "48 89 78 ? 48 89 0D ? ? ? ?", kind = "riprel", stale = true },
	["pViewMatrix"] = { module = "client.dll", rva = 0x25643D0, pattern = "48 8D 0D ? ? ? ? 48 C1 E0 06", kind = "riprel" },
	["pViewRender"] = { module = "client.dll", rva = 0x2564D98, pattern = "48 89 05 ? ? ? ? 48 8B C8 48 85 C0", kind = "riprel" },
	["pViewToProjectionMatrix"] = { module = "client.dll", rva = 0x25643D0, pattern = "48 89 4C 24 ? 4C 8D 0D ? ? ? ? 48 8B 0D", kind = "riprel", stale = true },
	["pVPhys2World"] = { module = "client.dll", rva = 0x20459A0, pattern = "4C 8B 25 ? ? ? ? 24", kind = "riprel", ambiguous = true },
	["pWeaponC4"] = { module = "client.dll", rva = 0x24C2C00, pattern = "48 8B 15 ? ? ? ? 48 8B 5C 24 ? FF C0 89 05 ? ? ? ? 48 8B C6 48 89 34 EA 80 BE", kind = "riprel" },
	["pWorldToProjectionMatrix"] = { module = "client.dll", rva = 0x25643D0, pattern = "48 8D 0D ? ? ? ? 48 C1 E0 06", kind = "riprel" },
	["RegenerateWeaponSkin"] = { module = "client.dll", rva = 0x78DE00, pattern = "40 55 53 41 57 48 8D AC 24 ? ? ? ? 48 81 EC ? ? ? ? 44 0F B6 FA 48 8B D9 BA ? ? ? ? 48 8D 0D ? ? ? ? E8 ? ? ? ?", kind = "raw", stale = true },
	["RegenerateWeaponSkin_v2"] = { module = "client.dll", rva = 0x78DE00, pattern = "40 55 53 41 57 48 8D AC 24 ? ? ? ? 48 81 EC ? ? ? ? 44 0F B6 FA 48 8B D9 BA ? ? ? ? 48 8D 0D ? ? ? ? E8", kind = "raw", stale = true },
	["RegenerateWeaponSkins"] = { module = "client.dll", rva = 0x829E50, pattern = "48 83 EC ? E8 ? ? ? ? 48 85 C0 0F 84 ? ? ? ? 48 8B 10", kind = "raw" },
	["RemoveLegs"] = { module = "client.dll", rva = 0x1102F00, pattern = "40 55 53 56 41 56 41 57 48 8D AC 24 ? ? ? ? 48 81 EC ? ? ? ? F2 0F 10 42", kind = "raw", stale = true },
	["RenderDecals"] = { module = "client.dll", rva = 0x10FF540, pattern = "44 88 4C 24 ? 55 53 57 41 54 41 55 48 8D 6C 24 ? 48 81 EC ? ? ? ?", kind = "raw", stale = true },
	["RepeatedPtrField_AddAllocatedForParse"] = { module = "client.dll", rva = 0x12345E0, pattern = "48 89 5C 24 ? 57 48 83 EC ? 48 8B D9 48 8B FA 48 8B 49 ? 48 85 C9 74 ? 8B 01", kind = "raw" },
	["ReportHit"] = { module = "client.dll", rva = 0x679F30, pattern = "E8 ? ? ? ? 48 8B AC 24 D8 00 00 00 48 81 C4", kind = "rel32" },
	["SendChatMessage"] = { module = "client.dll", rva = 0x11A77D0, pattern = "E8 ? ? ? ? 49 8B 4E 20 BA ? ? ? ?", kind = "rel32" },
	["SerializeUserCmd"] = { module = "client.dll", rva = 0x961020, pattern = "40 55 56 41 57 48 83 EC 60 8B 4A 20 45 33 FF 44 8B 42 30", kind = "raw" },
	["SetAbsOrigin_Pawn"] = { module = "client.dll", rva = 0x22B150, pattern = "48 89 5C 24 ? 57 48 83 EC ? ? ? ? 48 8B FA 48 8B D9 FF 90 ? ? ? ? 84 C0 0F 85", kind = "raw" },
	["SetBodyGroup_inv"] = { module = "client.dll", rva = 0x1629A40, pattern = "85 D2 0F 88 ? ? ? ? 53 55", kind = "raw" },
	["SetCollisionBounds"] = { module = "client.dll", rva = 0x8824D0, pattern = "48 83 EC ? F2 0F 10 02 8B 42 08", kind = "raw" },
	["SetDynamicAttributeValue"] = { module = "client.dll", rva = 0x1016900, pattern = "48 89 6C 24 ? 57 41 56 41 57 48 81 EC ? ? ? ? 48 8B FA C7 44 24 ? ? ? ? ? 4D 8B F8", kind = "raw", ambiguous = true },
	["SetDynamicAttributeValue_raw"] = { module = "client.dll", rva = 0x1016900, pattern = "48 89 6C 24 ? 57 41 56 41 57 48 81 EC ? ? ? ? 48 8B FA C7 44 24", kind = "raw", ambiguous = true },
	["SetItemItemIdFunction"] = { module = "client.dll", rva = 0xDA62D0, pattern = "CF 48 8B D0 48 8B 5C 24 ? 48 83 C4 ? 5F E9 ? ? ? ?", kind = "riprel", stale = true },
	-- SetMeshGroupMask: два старых варианта паттерна были перекрыты этим (Lua оставляла последний);
	-- они не находились/не разрешались - удалены, ниже рабочий вариант.
	["SetMeshGroupMask"] = { module = "client.dll", rva = 0xABDBF0, pattern = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8D 99 ? ? ? ? 48 8B 71", kind = "raw" },
	["SetModel"] = { module = "client.dll", rva = 0x964650, pattern = "40 53 48 83 EC ? 48 8B D9 4C 8B C2 48 8B 0D ? ? ? ? 48 8D 54 24", kind = "raw" },
	["SetPlayerReady"] = { module = "client.dll", rva = 0xFF63F0, pattern = "40 53 48 83 EC 20 48 8B DA 48 8D 15 ? ? ? ? 48 8B CB FF 15 ? ? ? ? 85 C0 75 14 BA", kind = "raw" },
	["SetSceneObjectAttributeFloat4"] = { module = "client.dll", rva = 0x174260, pattern = "E8 ? ? ? ? FF C6 48 83 C3 ? 49 3B", kind = "riprel", stale = true },
	["SetTraceData"] = { module = "client.dll", rva = 0x7D6930, pattern = "E8 ? ? ? ? 8B 85 ? ? ? ? 48 8D 54 24 ? F2 0F 10 45", kind = "rel32", stale = true },
	["SetTraceInit"] = { module = "client.dll", rva = 0xAFB750, pattern = "E8 ? ? ? ? F2 0F 10 ? 4C 8D ?", kind = "rel32", ambiguous = true },
	["SetTypeKV3"] = { module = "client.dll", rva = 0x182D140, pattern = "40 53 48 83 EC 30 4C 8B 11 41 B9 ? ? ? ? 49 83 CA 01 0F B6 C2 80 FA 06 48 8B D9 44 0F 45 C8", kind = "raw", stale = true },
	["SetupCmd"] = { module = "client.dll", rva = 0x941A00, pattern = "48 83 EC 28 E8 ? ? ? ? 8B 80", kind = "raw" },
	["SetupMapInfo"] = { module = "client.dll", rva = 0xD2E260, pattern = "48 8B C4 48 89 58 ? 48 89 68 ? 48 89 70 ? 57 48 81 EC ? ? ? ? 0F 29 70 ? 48 8B EA 0F 29 78 ? 45 33 C0", kind = "raw" },
	["SetupMove"] = { module = "client.dll", rva = 0xDD0610, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 56 57 41 56 48 83 EC ? 48 8B EA 4C 8B F1 E8 ? ? ? ? 48 8D 15", kind = "raw" },
	["SetupMovementMoves"] = { module = "client.dll", rva = 0x125C11F, pattern = "48 8B ? E8 ? ? ? ? 48 8B 5C 24 ? 48 8B 6C 24 ? 48 83 C4 30", kind = "raw" },
	["SetViewAngle"] = { module = "client.dll", rva = 0xB7B990, pattern = "85 D2 75 3D 48 63 81 ? ? ? ?", kind = "raw" },
	["SetViewAngles"] = { module = "client.dll", rva = 0xB7B990, pattern = "85 D2 75 ? 48 63 81", kind = "raw" },
	["SharedRandomFloat"] = { module = "client.dll", rva = 0xABF310, pattern = "4C 8B DC 49 89 5B 08 49 89 73 10 57 48 81 EC 00 01 00 00 8B 05 ? ? ? ? 48 8D 54 24 40", kind = "raw" },
	["ShouldShowHudElements"] = { module = "client.dll", rva = 0xF27C00, pattern = "48 83 EC ? BA ? ? ? ? 48 8D 0D ? ? ? ? E8 ? ? ? ? 48 85 C0 75 ? 48 8B 05 ? ? ? ? 48 8B 40 ? ? ? 00 74 ? BA", kind = "raw", stale = true },
	["ShowMessageBox"] = { module = "client.dll", rva = 0xD53E30, pattern = "44 88 4C 24 ? 53 41 56", kind = "raw" },
	["SOCreated"] = { module = "client.dll", rva = 0x387780, pattern = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8B FA 48 8B F1", kind = "raw", ambiguous = true },
	["SomeTimingFromPawn"] = { module = "client.dll", rva = 0xAEBE20, pattern = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 49 63 D8 48 8B F1", kind = "raw" },
	["Spawner_PerTickOrchestrator"] = { module = "client.dll", rva = 0xC633F0, pattern = "48 8B C4 55 53 48 8D A8 ? ? ? ? 48 81 EC ? ? ? ? 80 B9 C5 14 00 00 00", kind = "raw" },
	["SpectatorInput"] = { module = "client.dll", rva = 0x8544C0, pattern = "48 89 5C 24 10 55 56 57 41 56 41 57 48 8B EC 48 83 EC 60 48 8B 01 41 8B F8 48 8B DA 48 8B F1 FF", kind = "raw" },
	["SpreadSeedGen"] = { module = "client.dll", rva = 0xD20E30, pattern = "48 89 5C 24 08 57 48 81 EC F0 00 00 00 F3 0F 10 0A 48 8D 8C 24 10 01 00 00 41 8B D8 48 8B FA E8", kind = "raw" },
	["SubmitCommendation"] = { module = "client.dll", rva = 0xFFCCB0, pattern = "48 89 74 24 ? 55 57 41 56 48 8D 6C 24 ? 48 81 EC ? ? ? ? 48 8B CA", kind = "raw" },
	["SubmitPlayerReport"] = { module = "client.dll", rva = 0xFFD0F0, pattern = "48 89 5C 24 ? 56 48 83 EC ? 48 8B CA", kind = "raw" },
	["TestSurfaces"] = { module = "client.dll", rva = 0x8859B0, pattern = "40 53 57 41 56 48 83 EC 50 8B", kind = "raw" },
	["ThirdPersonOffHandler"] = { module = "client.dll", rva = 0xB5E850, pattern = "48 83 EC 28 48 8B 0D ? ? ? ? 48 8D 54 24 ? 48 8B 01 FF 90 10 03 00 00 83 7C 24 ? 00 75 ? 48 8B 05 ? ? ? ? C6 80 29 02 00 00 00 C7 80 A8 06 00 00 00", kind = "raw" },
	["ThirdPersonOnHandler"] = { module = "client.dll", rva = 0xB5E930, pattern = "48 83 EC 38 48 8B 0D ? ? ? ? 48 8D 54 24 ? 48 8B 01 FF 90 10 03 00 00 83 7C 24 ? 00 0F 85 ? ? ? ? 4C 8B 05 ? ? ? ? 41 8B 80 50 0B 00 00", kind = "raw" },
	["TraceCreate"] = { module = "client.dll", rva = 0x883380, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 41 56 41 57 48 83 EC 40 F2 0F 10 02", kind = "raw" },
	["TraceGetInfo"] = { module = "client.dll", rva = 0x809B00, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 83 EC 60 48 8B E9 0F 29 74 24", kind = "raw", stale = true },
	["TraceHandleBulletPen"] = { module = "client.dll", rva = 0x8A1B80, pattern = "48 8B C4 44 89 48 20 48 89 50 10 48 89 48 08 55 57 41 57", kind = "raw" },
	["TraceInitData"] = { module = "client.dll", rva = 0x87F0A0, pattern = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC 20 48 8D 79 ? 33 F6 C7 47", kind = "raw" },
	["TraceInitFilter"] = { module = "client.dll", rva = 0x353620, pattern = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 0F B6 41 ? 33 FF 24", kind = "raw" },
	["TraceInitInfo"] = { module = "client.dll", rva = 0x177A710, pattern = "40 55 41 55 41 57 48 83 EC 30", kind = "raw" },
	["TracePlayerBBox"] = { module = "client.dll", rva = 0xB74790, pattern = "48 89 5C 24 ? 55 57 41 54 41 55 41 56", kind = "raw", stale = true },
	["TraceShape"] = { module = "client.dll", rva = 0x9913B0, pattern = "48 89 5C 24 ? 48 89 4C 24 ? 55 57", kind = "raw", stale = true },
	["TraceToExit"] = { module = "client.dll", rva = 0x8074D0, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 41 56 41 57 48 83 EC ? F2 0F 10 02", kind = "raw", ambiguous = true },
	["TransformScale3dVMT"] = { module = "client.dll", rva = 0x1CBDC38, pattern = "48 8D 0D ? ? ? ? F3 0F 10 4B ? F3 0F 10 43", kind = "riprel" },
	["TransformTranslate3dVMT"] = { module = "client.dll", rva = 0x1B03918, pattern = "00 00 80 00 48 8D 05 ? ? ? ? 48 C7 42 ? 00", kind = "riprel", stale = true },
	["UnknownParticleFunction"] = { module = "client.dll", rva = 0xA11B30, pattern = "40 56 48 83 EC ? 41 8B F0", kind = "raw" },
	["UnlockInventory"] = { module = "client.dll", rva = 0x768770, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8B E9 48 8B 0D ? ? ? ? ? ? ? FF 50", kind = "raw" },
	["UntrustedFlagSetter"] = { module = "client.dll", rva = 0x150355, pattern = "74 26 C6 05 ? ? ? ? 01 33 C0 83 F8 01", kind = "raw" },
	["UpdateGlobalVars"] = { module = "client.dll", rva = 0xB7B240, pattern = "48 8B 0D ? ? ? ? 4C 8D 05 ? ? ? ? 48 85 D2", kind = "raw" },
	["UpdateOnRemove"] = { module = "client.dll", rva = 0x15E1F90, pattern = "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 40 48 8B D9 C6 05 ? ? ? ? 01 48 8B 49", kind = "raw" },
	["UpdatePostProcessing"] = { module = "client.dll", rva = 0xF2ADA0, pattern = "48 85 D2 0F 84 ? ? ? ? 48 89 5C 24 08 57 48 83 EC 60 80", kind = "raw", stale = true },
	["UpdateSkybox"] = { module = "client.dll", rva = 0x271150, pattern = "48 89 5C 24 ? 57 48 83 EC ? 48 8B F9 E8 ? ? ? ? 48 8B 47", kind = "raw" },
	["UpdateSubClass"] = { module = "client.dll", rva = 0x2089A0, pattern = "4C 8B DC 53 48 81 EC ? ? ? ? 48 8B 41 10 48 8B D9 8B 50 30 C1 EA 04", kind = "raw" },
	["UpdateTurningInAccuracy"] = { module = "client.dll", rva = 0x7B1AF0, pattern = "E8 ? ? ? ? F3 0F 10 87 ? ? ? ? 44 0F 2F C8", kind = "rel32", stale = true },
	["ViewModelHideZoomed"] = { module = "client.dll", rva = 0x7A20A0, pattern = "48 89 5C 24 20 55 56 57 41 54 41 56 48 8B EC 48 83 EC 50 48 8D 05", kind = "raw", stale = true },
	["WriteSubtickFromEntry"] = { module = "client.dll", rva = 0xCF7CF0, pattern = "48 89 5C 24 ? 55 57 41 56 48 8D 6C 24 ? 48 81 EC B0 00 00 00 8B 01 48 8B F9 81 4A 10 00 02", kind = "raw" },
	["OverrideView"] = { module = "client.dll", rva = 0xC63230, pattern = "40 57 48 83 EC ? 48 8B FA E8 ? ? ? ? BA", kind = "raw", stale = true },
	["InitTraceInfo"] = { module = "client.dll", rva = 0x177A710, pattern = "40 55 41 55 41 57 48 83 EC", kind = "raw" },
	["GetTraceInfo_v2"] = { module = "client.dll", rva = 0x809B00, pattern = "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8B E9 0F 29 74 24", kind = "raw", stale = true },
	["HandleBulletPenetration_v2"] = { module = "client.dll", rva = 0x8A1B80, pattern = "48 8B C4 44 89 48 ? 48 89 50 ? 48 89 48 ? 55 57", kind = "raw" },
	["GetMapBspName"] = { module = "client.dll", rva = 0xFA8D00, pattern = "48 8B 0D ? ? ? ? ? ? ? 48 FF A0 ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? 48 89 5C 24 ? 57", kind = "raw" },
	["GetPlayerModel"] = { module = "client.dll", rva = 0xEEAD70, pattern = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8B CA FF 15 ? ? ? ? 48 8B 1D ? ? ? ? 48 8B F0 8B 5B ? 85 DB 74 ? 33 FF 0F 1F 44 00 ? 8B CF E8 ? ? ? ? 48 85 C0 74 ? 8B 88 ? ? ? ? C1 E9 ? F6 C1 ? 74 ? 48 63 C7 EB ? 48 8B C8 E8 ? ? ? ? 48 3B C6 74 ? FF C7 3B FB 75 ? BF ? ? ? ? 8B CF E8 ? ? ? ? 48 8B D8 48 85 C0 74 ? 48 8B C8 E8 ? ? ? ? 48 85 C0 48 0F 45 D8 48 8B CB E8 ? ? ? ? 0F B7 D8 E8 ? ? ? ? 8B D3 45 33 C0 48 8B C8 E8 ? ? ? ? 48 8B D8", kind = "raw", stale = true },
	["IsLatched"] = { module = "client.dll", rva = 0xFD3260, pattern = "0F B6 81 ? ? ? ? C3 ? ? ? ? ? ? ? ? 48 83 EC ? 33 C9", kind = "raw" },
	["SetAttribute"] = { module = "client.dll", rva = 0x174040, pattern = "48 89 6C 24 ? 48 89 74 24 ? 57 48 83 EC ? 66 0F 6E CA 49 8B F0 66 0F 70 C9 00 8B EA 48 8B F9 45 33 C9 48 8B C1", kind = "raw", ambiguous = true },
	["HasOngoingMatch"] = { module = "client.dll", rva = 0xFC0710, pattern = "0F B6 05 ? ? ? ? 24", kind = "raw", ambiguous = true },
	["ActionReconnectToOngoingMatch"] = { module = "client.dll", rva = 0xF811A0, pattern = "48 83 EC ? F6 05 ? ? ? ? ? 74 ? 48 8B 0D", kind = "raw" },
	["ActionAbandonOngoingMatch"] = { module = "client.dll", rva = 0xF802C0, pattern = "40 57 48 83 EC ? 33 FF", kind = "raw" },
	["ActionMatchmaking"] = { module = "client.dll", rva = 0xF80760, pattern = "48 89 5C 24 ? 55 57 41 56 48 81 EC ? ? ? ? 48 8B 0D", kind = "raw" },
	["GetCooldownSecondsRemaining"] = { module = "client.dll", rva = 0xF9A7D0, pattern = "48 83 EC ? 8B 05 ? ? ? ? C1 E8 ? A8 ? 74 ? 48 8D 4C 24", kind = "raw" },
	["GetCooldownType"] = { module = "client.dll", rva = 0xF9A840, pattern = "8B 15 ? ? ? ? 8D 42 ? 83 F8", kind = "raw" },
	["CooldownIsPermanent"] = { module = "client.dll", rva = 0xF8B360, pattern = "8B 0D ? ? ? ? 8D 41 ? A9", kind = "raw" },
	["GetCooldownReason"] = { module = "client.dll", rva = 0xF9A660, pattern = "8B 05 ? ? ? ? 48 8D 15 ? ? ? ? FF C8", kind = "raw" },
	["ActionAcknowledgePenalty"] = { module = "client.dll", rva = 0xF803F0, pattern = "E9 ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? 48 89 5C 24 ? 48 89 74 24 ? 57 48 81 EC ? ? ? ? 41 8B D9", kind = "raw" },
	["ShowFairPlayGuidelinesForCooldown"] = { module = "client.dll", rva = 0xFF75F0, pattern = "8B 05 ? ? ? ? 32 D2", kind = "raw" },
	["GetTournamentTeamCount"] = { module = "client.dll", rva = 0xFBE9B0, pattern = "40 53 48 83 EC ? 8B 05 ? ? ? ? 33 DB C1 E8 ? A8 ? 74 ? 48 8B 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 85 C0 48 0F 45 C8 8B 41 ? ? ? A8 ? 74 ? 48 8B 49 ? 48 83 E1 ? 48 83 79 ? ? 76 ? ? ? ? ? ? 74 ? FF 15 ? ? ? ? 85 C0 0F 44 1D ? ? ? ? 8B C3 48 83 C4 ? 5B C3 48 89 5C 24", kind = "raw" },
	["GetTournamentTeamNameByIndex"] = { module = "client.dll", rva = 0xFBEC70, pattern = "40 53 48 83 EC ? 8B 05 ? ? ? ? C1 E8 ? 49 63 D8 A8 ? 74 ? 48 8B 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 85 C0 48 0F 45 C8 8B 41 ? ? ? A8 ? 74 ? 48 8B 49 ? 48 83 E1 ? 48 83 79 ? ? 76 ? ? ? ? ? ? 00 74 ? FF 15 ? ? ? ? 85 C0 75 ? 85 DB 78 ? 3B 1D ? ? ? ? 7D ? 48 8B 05 ? ? ? ? 48 8B 54 D8 ? 8B 42 ? C1 E8 ? A8 ? 74 ? 48 8B 42 ? 48 83 E0 ? 48 83 78 ? ? 76 ? ? ? ? 48 83 C4 ? 5B C3 48 8D 05 ? ? ? ? 48 83 C4 ? 5B C3 ? ? ? ? 48 89 5C 24", kind = "raw" },
	["GetTournamentTeamTagByIndex"] = { module = "client.dll", rva = 0xFBEDE0, pattern = "40 53 48 83 EC ? 8B 05 ? ? ? ? C1 E8 ? 49 63 D8 A8 ? 74 ? 48 8B 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 85 C0 48 0F 45 C8 8B 41 ? ? ? A8 ? 74 ? 48 8B 49 ? 48 83 E1 ? 48 83 79 ? ? 76 ? ? ? ? ? ? 00 74 ? FF 15 ? ? ? ? 85 C0 75 ? 85 DB 78 ? 3B 1D ? ? ? ? 7D ? 48 8B 05 ? ? ? ? 48 8B 44 D8", kind = "raw" },
	["GetTournamentTeamFlagByIndex"] = { module = "client.dll", rva = 0xFBEAF0, pattern = "40 53 48 83 EC ? 8B 05 ? ? ? ? C1 E8 ? 49 63 D8 A8 ? 74 ? 48 8B 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 85 C0 48 0F 45 C8 8B 41 ? ? ? A8 ? 74 ? 48 8B 49 ? 48 83 E1 ? 48 83 79 ? ? 76 ? ? ? ? ? ? 00 74 ? FF 15 ? ? ? ? 85 C0 75 ? 85 DB 78 ? 3B 1D ? ? ? ? 7D ? 48 8B 05 ? ? ? ? 48 8B 54 D8 ? 8B 42 ? ? ? A8", kind = "raw" },
	["GetTournamentTeamNameByID"] = { module = "client.dll", rva = 0xFBEB90, pattern = "48 89 5C 24 ? 57 48 83 EC ? 8B 05 ? ? ? ? 33 DB C1 E8 ? 41 8B F8 A8 ? 0F 84 ? ? ? ? 48 8B 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 85 C0 48 0F 45 C8 8B 41 ? ? ? A8 ? 74 ? 48 8B 49 ? 48 83 E1 ? 48 83 79 ? ? 76 ? ? ? ? ? ? 74 ? FF 15 ? ? ? ? 85 C0 75 ? 48 63 05 ? ? ? ? 85 C0 7E ? 4C 8B 15 ? ? ? ? 4C 8B C8 48 8B CB 49 8D 52 ? 66 0F 1F 44 00 ? ? ? ? 41 8B 40 ? C1 E8", kind = "raw" },
	["GetTournamentTeamTagByID"] = { module = "client.dll", rva = 0xFBED10, pattern = "48 89 5C 24 ? 57 48 83 EC ? 8B 05 ? ? ? ? 33 DB C1 E8 ? 41 8B F8 A8 ? 74", kind = "raw" },
	["GetTournamentTeamFlagByID"] = { module = "client.dll", rva = 0xFBEA10, pattern = "48 89 5C 24 ? 57 48 83 EC ? 8B 05 ? ? ? ? 33 DB C1 E8 ? 41 8B F8 A8 ? 0F 84 ? ? ? ? 48 8B 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 85 C0 48 0F 45 C8 8B 41 ? ? ? A8 ? 74 ? 48 8B 49 ? 48 83 E1 ? 48 83 79 ? ? 76 ? ? ? ? ? ? 74 ? FF 15 ? ? ? ? 85 C0 75 ? 48 63 05 ? ? ? ? 85 C0 7E ? 4C 8B 15 ? ? ? ? 4C 8B C8 48 8B CB 49 8D 52 ? 66 0F 1F 44 00 ? ? ? ? 41 8B 40 ? ? ? A8", kind = "raw" },
	["GetTournamentStageCount"] = { module = "client.dll", rva = 0xFBE8B0, pattern = "40 53 48 83 EC ? 8B 05 ? ? ? ? 33 DB C1 E8 ? A8 ? 74 ? 48 8B 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 85 C0 48 0F 45 C8 8B 41 ? ? ? A8 ? 74 ? 48 8B 49 ? 48 83 E1 ? 48 83 79 ? ? 76 ? ? ? ? ? ? 74 ? FF 15 ? ? ? ? 85 C0 0F 44 1D ? ? ? ? 8B C3 48 83 C4 ? 5B C3 40 53", kind = "raw" },
	["GetTournamentStageNameByIndex"] = { module = "client.dll", rva = 0xFBE910, pattern = "40 53 48 83 EC ? 8B 05 ? ? ? ? C1 E8 ? 49 63 D8 A8 ? 74 ? 48 8B 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 85 C0 48 0F 45 C8 8B 41 ? ? ? A8 ? 74 ? 48 8B 49 ? 48 83 E1 ? 48 83 79 ? ? 76 ? ? ? ? ? ? 00 74 ? FF 15 ? ? ? ? 85 C0 75 ? 85 DB 78 ? 3B 1D ? ? ? ? 7D ? 48 8B 05 ? ? ? ? 48 8B 54 D8 ? 8B 42 ? C1 E8 ? A8 ? 74 ? 48 8B 42 ? 48 83 E0 ? 48 83 78 ? ? 76 ? ? ? ? 48 83 C4 ? 5B C3 48 8D 05 ? ? ? ? 48 83 C4 ? 5B C3 ? ? ? ? 40 53", kind = "raw" },
	["GetDirectChallengeCode"] = { module = "client.dll", rva = 0xF9CC70, pattern = "48 83 EC ? F7 05", kind = "raw" },
	["GetDirectChallengeCodeForClan"] = { module = "client.dll", rva = 0xF9CCC0, pattern = "48 81 EC ? ? ? ? 85 D2", kind = "raw" },
	["GenerateDirectChallengeCode"] = { module = "client.dll", rva = 0xF95F50, pattern = "48 83 EC ? E8 ? ? ? ? 48 8B 05", kind = "raw" },
	["ValidateDirectChallengeCode"] = { module = "client.dll", rva = 0xF32660, pattern = "40 53 41 56 48 83 EC ? 4D 8B F0", kind = "raw", stale = true },
	["GetRotatingOfficialMapGroupCurrentState"] = { module = "client.dll", rva = 0xFB9170, pattern = "48 81 EC ? ? ? ? 48 8B CA 48 8D 15", kind = "raw" },
}

function SIG.get(name)
	return SIG.DB[name]
end

-- Безопасный низкоуровневый поиск (никогда не кидает ошибку).
-- ВАЖНО: паттерны в этой базе используют одиночный "?" (формат IDA), а
-- mem.FindPattern в Aimware ожидает двойной "??" для байта-маски (см. пример
-- в доках: mem.FindPattern("client.dll", "C3 ?? CC")). Нормализуем тут один
-- раз (по токенам через пробел), чтобы не переписывать все 298 паттернов вручную.
local function normalize_pattern(pattern)
	local parts = {}
	for token in pattern:gmatch("%S+") do
		if token == "?" then
			parts[#parts + 1] = "??"
		else
			parts[#parts + 1] = token
		end
	end
	return table.concat(parts, " ")
end

function SIG.find(module_name, pattern)
	local ok, addr = pcall(function() return mem.FindPattern(module_name, normalize_pattern(pattern)) end)
	if not ok or not addr or addr == 0 then return nil end
	return tonumber(addr)
end

local function r_i32(ffi_lib, a)
	local ok, v = pcall(function() return ffi_lib.cast("int32_t*", a)[0] end)
	return ok and v or nil
end

-- kind="raw": возвращает адрес функции напрямую (nil, err при неудаче)
function SIG.resolve_raw(name)
	local e = SIG.DB[name]
	if not e then return nil, "not found in db: " .. tostring(name) end
	if e.stale then return nil, "signature is stale (паттерн устарел, см. SIGNATURES.md): " .. name end
	if e.kind ~= "raw" then return nil, "entry is not kind=raw: " .. name end
	local addr = SIG.find(e.module, e.pattern)
	if not addr then return nil, "pattern not found (outdated?): " .. name end
	return addr, e
end

-- kind="rel32"/"riprel": паттерн указывает на call/lea/mov с относительным
-- адресом; call_off - смещение байта opcode (E8/48 8B 05 и т.п.) ВНУТРИ
-- найденного совпадения (обычно 0, если паттерн начинается прямо с него).
-- instr_len - полная длина инструкции с rel32 (обычно 5 для E8 xx xx xx xx,
-- 7 для нескольких REX+opcode+modrm+rel32 вариантов - сверяйся с дизасмом).
function SIG.resolve_rel32(name, call_off, instr_len)
	local ffi_lib = rawget(_G, "ffi")
	if type(ffi_lib) ~= "table" then return nil, "ffi not available" end
	local e = SIG.DB[name]
	if not e then return nil, "not found in db: " .. tostring(name) end
	if e.stale then return nil, "signature is stale (паттерн устарел, см. SIGNATURES.md): " .. name end
	if e.kind ~= "rel32" and e.kind ~= "riprel" then
		return nil, "entry is not kind=rel32/riprel: " .. name
	end
	local found = SIG.find(e.module, e.pattern)
	if not found then return nil, "pattern not found (outdated?): " .. name end
	call_off = call_off or 0
	instr_len = instr_len or 5
	local rel = r_i32(ffi_lib, found + call_off + (instr_len - 4))
	if not rel then return nil, "could not read rel32 for: " .. name end
	local target = found + call_off + instr_len + rel
	return target, e, found
end

-- ============================================================
-- ГЛОБАЛЬНЫЕ ОФФСЕТЫ из a2x/cs2-dumper output/offsets.json.
-- Это готовый дамп адресов глобалов (dwEntityList, dwViewMatrix, ...), он
-- обновляется дампером под каждый патч игры, поэтому для глобалов паттерн -
-- только запасной вариант. Если интернета нет / дампер недоступен - работаем
-- по паттерну (SIG.resolve_rel32).
-- ============================================================
SIG.GLOBAL_MAP = {
	pEntityList              = "client.dll.dwEntityList",
	pGameEntitySystem        = "client.dll.dwGameEntitySystem",
	pGameRules               = "client.dll.dwGameRules",
	pGlobalVariables         = "client.dll.dwGlobalVars",
	pGlowManager             = "client.dll.dwGlowManager",
	pLocalPlayerController   = "client.dll.dwLocalPlayerController",
	pPrediction              = "client.dll.dwPrediction",
	pViewMatrix              = "client.dll.dwViewMatrix",
	pViewToProjectionMatrix  = "client.dll.dwViewMatrix",
	pWorldToProjectionMatrix = "client.dll.dwViewMatrix",
	pViewRender              = "client.dll.dwViewRender",
	pWeaponC4                = "client.dll.dwWeaponC4",
	pPlantedC4s              = "client.dll.dwPlantedC4",
	pSensitivity             = "client.dll.dwSensitivity",
	pCSGOInput               = "client.dll.dwCSGOInput",
}

local OFFSETS_URL = "https://raw.githubusercontent.com/a2x/cs2-dumper/main/output/offsets.json"
local offsets_cache = nil

function SIG.dumper_offsets()
	if offsets_cache then return offsets_cache end
	local ok, j = pcall(function() return http.Get(OFFSETS_URL) end)
	if ok and type(j) == "string" and #j > 0 then offsets_cache = j end
	return offsets_cache
end

-- RVA глобала из offsets.json. name - имя из этой базы (pViewMatrix) либо
-- прямой ключ "client.dll.dwViewMatrix". nil, если дампер недоступен/нет поля.
function SIG.global(name)
	local key = SIG.GLOBAL_MAP[name] or name
	local module_name, field = tostring(key):match("^(.-)%.([%w_]+)$")
	if not module_name then return nil end
	local blob = SIG.dumper_offsets()
	if not blob then return nil end
	local init = blob:find('"' .. module_name .. '"%s*:%s*{')
	local value = blob:match('"' .. field .. '"%s*:%s*(%d+)', init or 1)
	return value and tonumber(value) or nil
end

-- Глобал: сначала offsets.json (свежий всегда), потом паттерн (kind=riprel/rel32).
-- Возвращает rva (смещение от базы модуля), запись базы и источник: "dumper"/"pattern".
function SIG.resolve_global(name)
	local e = SIG.DB[name]
	local rva = SIG.global(name)
	if rva then return rva, e, "dumper" end
	if not e then return nil, nil, nil end
	local target, err = SIG.resolve_rel32(name)
	if not target then return nil, e, nil, err end
	-- resolve_rel32 отдаёт абсолютный адрес; переводим в rva модуля
	local base = SIG.module_base(e.module)
	if not base then return nil, e, nil, "module base unavailable" end
	return target - base, e, "pattern"
end

-- База модуля (для перевода абсолютный адрес -> rva).
function SIG.module_base(module_name)
	local ok, base = pcall(function() return mem.GetModuleBase(module_name) end)
	if ok and base and tonumber(base) ~= 0 then return tonumber(base) end
	return nil
end

-- Универсальный резолв по kind. Возвращает адрес/RVA и запись базы.
function SIG.resolve(name)
	local e = SIG.DB[name]
	if not e then return nil, "not found in db: " .. tostring(name) end
	if e.kind == "raw" then
		return SIG.resolve_raw(name)
	elseif e.kind == "rel32" then
		return SIG.resolve_rel32(name)
	elseif e.kind == "riprel" then
		local rva, _, source = SIG.resolve_global(name)
		if rva then
			local base = SIG.module_base(e.module)
			if base then return base + rva, e end
			return rva, e
		end
		return SIG.resolve_rel32(name)
	end
	return nil, "unknown kind: " .. tostring(e.kind)
end

-- ============================================================
-- Оффсеты netvar-полей - НЕ хардкодятся тут, тянутся динамически с
-- a2x/cs2-dumper, как это уже сделано в остальных скриптах. Обёртка
-- ниже даётся только для единообразия (чтобы все скрипты брали оффсеты
-- одним и тем же способом через этот файл, вместо копипасты http.Get
-- в каждом скрипте).
-- ============================================================
local DUMPER_URL = "https://raw.githubusercontent.com/a2x/cs2-dumper/main/output/client_dll.json"
local dumper_cache = nil

-- Возвращает офсет по имени поля (и опционально имени класса-контекста,
-- см. поведение как в osnova_skin.lua pull_offset: after-имя ограничивает
-- поиск конкретным классом, если одноимённое поле встречается в нескольких).
function SIG.dumper_offset(field_name, after_class)
	if not dumper_cache then
		local ok, j = pcall(function() return http.Get(DUMPER_URL) end)
		if ok and type(j) == "string" then dumper_cache = j end
	end
	if not dumper_cache then return nil end
	local init = 1
	if after_class then
		local p = dumper_cache:find('"' .. after_class .. '"%s*:%s*{')
		if p then init = p end
	end
	local v = dumper_cache:match('"' .. field_name .. '"%s*:%s*(%d+)', init)
	return v and tonumber(v) or nil
end

-- ============================================================
-- Структуры (не netvar, а C++ layout из присланных SDK-заголовков).
-- Эти оффсеты статичны относительно layout класса и не публикуются
-- cs2-dumper'ом (он работает только с schema/netvar системой игры).
-- ============================================================
SIG.STRUCT = {
	-- ConVarRef-объекты viewmodel_offset_x/y/z в .data client.dll (идут подряд, шаг 0x10).
	--   * +0x08 = ConVar*
	--   * ConVar + 0x58 = float m_fValue  (из ConVarRef::GetFloat:
	--     `mov rax,[rcx+8]; movss xmm0,[rax+0x58]; ret`)
	-- Адреса НЕ для mem.FindPattern (это .data, а он сканит только .text): их либо берут
	-- из тела GetViewModelOffsets (три `48 8D 0D` = lea rcx,[rip+ref]), либо хардкодят
	-- как fallback. Так делает osnova_aa.lua (блок VM).
	viewmodel_convar_refs = {
		x         = 0x252B9A0,
		y         = 0x252B9B0,
		z         = 0x252B9C0,
		value_off = 0x58,
		step      = 0x10,
	},
	-- c_view_setup - структура, которую OverrideView(thisptr, viewSetup)
	-- принимает вторым параметом (см. presented c_view_setup.hpp)
	c_view_setup = {
		m_fov           = 0x04D8,
		m_viewmodel_fov = 0x04DC,
		m_origin        = 0x04E0, -- vec3_t: x,y,z по 4 байта (float) каждая
		m_angles        = 0x04F8, -- vec3_t
		m_aspect_ratio  = 0x0518,
	},
}

return SIG

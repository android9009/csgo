-- KALOLOSE :: панель патчей (Lua)
--
-- Своя категория "Patch" в меню NL и все переключатели патчей — в Lua,
-- без взлома дерева меню. Скрипт сам правит байты (ffi + VirtualProtect),
-- как backtrack_window_020.lua, и перед каждой записью сверяет байты сайта:
-- на другой сборке NL ничего не пишется, а галочка возвращается назад.
--
-- Куда класть: nl_cloud/luas рядом с neverlose-server.exe (или рядом с csgo.exe).
-- Постбилд проекта кладёт скрипт в Release/nl_cloud/luas автоматически.
--
-- Адреса — смещения от фиксированной базы образа NL (0x412A0000). Значения
-- сняты с рабочей сборки; проверка байтов делает подмену безопасной.
--
-- Окружение — LuaJIT: битовые операции только через bit.*, никаких & и >>.

local ffi = require("ffi")
local bit = require("bit")

ffi.cdef[[
    int VirtualProtect(void* lpAddress, size_t dwSize, unsigned long flNewProtect, unsigned long* lpflOldProtect);
    int FlushInstructionCache(void* hProcess, const void* lpBaseAddress, size_t dwSize);
    void* GetCurrentProcess(void);
    void* VirtualAlloc(void* lpAddress, size_t dwSize, unsigned long flAllocationType, unsigned long flProtect);
]]

local PAGE_EXECUTE_READWRITE = 0x40
local MEM_COMMIT             = 0x1000
local MEM_RESERVE            = 0x2000

local NL_BASE = 0x412A0000

-- "любой байт" в шаблоне. Именно число, а не nil: nil пробивает дырки в
-- таблице и ломает #pattern.
local ANY = -1

local function abs(off)
    return NL_BASE + off
end

local function u32bytes(v)
    return {
        bit.band(v, 0xFF),
        bit.band(bit.rshift(v, 8), 0xFF),
        bit.band(bit.rshift(v, 16), 0xFF),
        bit.band(bit.rshift(v, 24), 0xFF),
    }
end

--------------------------------------------------------------------------------
-- память
--------------------------------------------------------------------------------

local old_protect = ffi.new("unsigned long[1]")

local function read_bytes(addr, size)
    local ok, out = pcall(function()
        local p = ffi.cast("uint8_t*", addr)
        local bytes = {}

        for i = 0, size - 1 do
            bytes[#bytes + 1] = tonumber(p[i])
        end

        return bytes
    end)

    return ok and out or nil
end

local function write_bytes(addr, bytes)
    if not bytes or #bytes == 0 then
        return false
    end

    if ffi.C.VirtualProtect(ffi.cast("void*", addr), #bytes, PAGE_EXECUTE_READWRITE, old_protect) == 0 then
        return false
    end

    local ok = pcall(function()
        local p = ffi.cast("uint8_t*", addr)

        for i = 1, #bytes do
            p[i - 1] = bytes[i]
        end
    end)

    ffi.C.VirtualProtect(ffi.cast("void*", addr), #bytes, old_protect[0], old_protect)

    pcall(function()
        ffi.C.FlushInstructionCache(ffi.C.GetCurrentProcess(), ffi.cast("const void*", addr), #bytes)
    end)

    return ok
end

-- Совпадает ли память с шаблоном (ANY = любой байт).
local function matches(addr, pattern)
    local bytes = read_bytes(addr, #pattern)

    if not bytes then
        return false
    end

    for i = 1, #pattern do
        if pattern[i] ~= ANY and bytes[i] ~= pattern[i] then
            return false
        end
    end

    return true
end

local function same(a, b)
    if not a or not b or #a ~= #b then
        return false
    end

    for i = 1, #a do
        if a[i] ~= b[i] then
            return false
        end
    end

    return true
end

--------------------------------------------------------------------------------
-- обычные байтовые сайты
--------------------------------------------------------------------------------
--
-- site(off, check, patch, at):
--   off   — смещение от базы NL,
--   check — что должно лежать по off (ANY = любой байт),
--   patch — что пишем,
--   at    — на сколько байт от off начинается патч.

local function site(off, check, patch, at)
    return { off = off, check = check, patch = patch, at = at or 0, orig = nil }
end

local NOP = 0x90

-- Lag record ---------------------------------------------------------------

-- test eax,0x808 / jne +0F / inc ebx  ->  условный переход в nop
local S_PRESERVE = site(0x1EF52E,
    { 0xA9, 0x08, 0x08, 0x00, 0x00, 0x75, 0x0F, 0x43 },
    { 0xA9, 0x08, 0x08, 0x00, 0x00, 0x90, 0x90, 0x43 })

-- call lagrecord_within_break_distance -> mov al,0; nop; nop; nop
local S_SKIP1 = site(0x1EF441,
    { 0x49, 0x21, 0xD9, 0x8B, 0x0C, 0x88, 0xE8, ANY, ANY, ANY, ANY, 0x84, 0xC0, 0x0F, 0x84 },
    { 0xB0, 0x00, 0x90, 0x90, 0x90 }, 6)

local S_SKIP2 = site(0x1EF7AB,
    { 0x48, 0x21, 0xD8, 0x8B, 0x0C, 0x81, 0xE8, ANY, ANY, ANY, ANY, 0x84, 0xC0, 0x74 },
    { 0xB0, 0x00, 0x90, 0x90, 0x90 }, 6)

-- Backtrack window ---------------------------------------------------------

local S_WIN1 = site(0x21430F,
    { 0xF3, 0x0F, 0x5C, 0xC8 },
    { NOP, NOP, NOP, NOP })

local S_WIN2 = site(0x2143B3,
    { 0xF3, 0x0F, 0x5C, 0x50, 0x20 },
    { NOP, NOP, NOP, NOP, NOP })

-- Defensive ----------------------------------------------------------------

-- dec edi перед сверкой с тиккаунтом  ->  nop (дефенсив на тик раньше)
local S_DEF_EARLY = site(0x1EEF1D,
    { 0x4F, 0x3B, 0x3D, ANY, ANY, ANY, ANY, 0x0F, 0x8F, ANY, ANY, ANY, ANY, 0x8B, 0x45 },
    { NOP })

--------------------------------------------------------------------------------
-- состояние и переключение обычных сайтов
--------------------------------------------------------------------------------

local function site_state(s)
    local cur = read_bytes(abs(s.off) + s.at, #s.patch)

    if not cur then
        return "unreadable"
    end

    if same(cur, s.patch) then
        return "patched"
    end

    if s.orig and same(cur, s.orig) then
        return "original"
    end

    if matches(abs(s.off), s.check) then
        return "original"
    end

    return "unknown"
end

local function group_state(sites)
    local any_original, any_patched = false, false

    for _, s in ipairs(sites) do
        local st = site_state(s)

        if st == "original" then
            any_original = true
        elseif st == "patched" then
            any_patched = true
        else
            return st
        end
    end

    if any_patched and not any_original then
        return "patched"
    end

    if any_original and not any_patched then
        return "original"
    end

    return "mixed"
end

-- Исходные байты, если скрипт перезапустили при уже стоящем патче:
-- у сайтов без wildcard'ов они совпадают с шаблоном проверки.
local function known_orig(s)
    if s.orig then
        return s.orig
    end

    if s.at == 0 and #s.check == #s.patch then
        for i = 1, #s.check do
            if s.check[i] == ANY then
                return nil
            end
        end

        return s.check
    end

    return nil
end

local function apply_site(s)
    if site_state(s) == "patched" then
        return true
    end

    if not matches(abs(s.off), s.check) then
        return false, string.format("байты сайта 0x%X не совпали", abs(s.off))
    end

    if not s.orig then
        s.orig = read_bytes(abs(s.off) + s.at, #s.patch)

        if not s.orig then
            return false, "сайт не читается"
        end
    end

    if not write_bytes(abs(s.off) + s.at, s.patch) then
        return false, "VirtualProtect/write"
    end

    return true
end

local function revert_site(s)
    if site_state(s) == "original" then
        return true
    end

    local orig = known_orig(s)

    if not orig then
        -- Например skip-break: патч заменил call rel32, а относительное
        -- смещение вызова знал только тот экземпляр скрипта, который его ставил.
        return false, "исходные байты неизвестны (патч поставлен до перезагрузки скрипта)"
    end

    s.orig = orig

    if not write_bytes(abs(s.off) + s.at, orig) then
        return false, "VirtualProtect/write"
    end

    return true
end

--------------------------------------------------------------------------------
-- defensive-bt: пещера, как в neverlose/defensive_fix.cpp
--
--   было:  0F 84 rel32                    je  <resume>
--   стало: E9 rel32 (на пещеру) 90
--   пещера: C6 46 1A 01                   mov byte [esi+1Ah], 1
--           FF 25 <адрес dword>           jmp dword [<resume>]
--------------------------------------------------------------------------------

local DEF_BT_OFF   = 0x1EEE5C
local DEF_BT_CHECK = { 0x0F, 0x84, ANY, ANY, ANY, ANY }

local def_bt = {
    cave = 0,
    patched = false,
    orig = nil,
}

local function def_bt_state()
    local cur = read_bytes(abs(DEF_BT_OFF), 6)

    if not cur then
        return "unreadable"
    end

    if cur[1] == 0xE9 then
        return "patched"
    end

    if cur[1] == 0x0F and cur[2] == 0x84 then
        return "original"
    end

    return "unknown"
end

local function alloc_cave(near_addr)
    -- rel32 в пределах +-2 ГБ: пробуем предсказуемые места
    local candidates = { 0x60000000, 0x61000000, 0x5F000000, 0x62000000, 0x59000000 }

    for i = 1, #candidates do
        local addr = candidates[i]
        local delta = addr - near_addr

        if delta > -0x70000000 and delta < 0x70000000 then
            local p = ffi.C.VirtualAlloc(ffi.cast("void*", addr), 0x1000,
                                         MEM_COMMIT + MEM_RESERVE, PAGE_EXECUTE_READWRITE)

            if p ~= nil then
                local got = tonumber(ffi.cast("uintptr_t", p))

                if got and got ~= 0 then
                    return got
                end
            end
        end
    end

    return 0
end

local function apply_def_bt()
    local st = def_bt_state()

    if st == "patched" then
        return true
    end

    if st ~= "original" then
        return false, string.format("байты сайта 0x%X не совпали", abs(DEF_BT_OFF))
    end

    local site_addr = abs(DEF_BT_OFF)

    if def_bt.cave == 0 then
        def_bt.cave = alloc_cave(site_addr)

        if def_bt.cave == 0 then
            return false, "не удалось выделить пещеру"
        end

        local resume = site_addr + 6
        local holder = u32bytes(def_bt.cave + 10)
        local back   = u32bytes(resume)

        local code = {
            0xC6, 0x46, 0x1A, 0x01,                     -- mov byte [esi+1Ah], 1
            0xFF, 0x25,                                 -- jmp dword ptr [abs]
            holder[1], holder[2], holder[3], holder[4],
            back[1], back[2], back[3], back[4],
        }

        if not write_bytes(def_bt.cave, code) then
            return false, "пещера не пишется"
        end
    end

    local rel = u32bytes(def_bt.cave - (site_addr + 5))

    local patch = { 0xE9, rel[1], rel[2], rel[3], rel[4], 0x90 }

    def_bt.orig = read_bytes(site_addr, 6)

    if not def_bt.orig then
        return false, "сайт не читается"
    end

    if not write_bytes(site_addr, patch) then
        return false, "VirtualProtect/write"
    end

    def_bt.patched = true
    return true
end

local function revert_def_bt()
    if not def_bt.patched or not def_bt.orig then
        return true
    end

    if not write_bytes(abs(DEF_BT_OFF), def_bt.orig) then
        return false, "VirtualProtect/write"
    end

    def_bt.patched = false
    return true
end

--------------------------------------------------------------------------------
-- меню
--------------------------------------------------------------------------------

local suppress = false

local function say(fmt, ...)
    local text

    pcall(function()
        text = string.format(fmt, ...)
    end)

    if text then
        pcall(print, "[kalolose] " .. text)
    end
end

local function sync_switch(sw, on)
    suppress = true
    pcall(function() sw:set(on) end)
    suppress = false
end

local function add_switch(group, label, tip, sites, special_apply, special_revert, special_state)
    local sw = group:switch(label)

    pcall(function() sw:tooltip(tip) end)

    local state_fn = special_state or function()
        return group_state(sites)
    end

    sw:set_callback(function(ref)
        if suppress then
            return
        end

        if ref:get() then
            local ok, err

            if special_apply then
                ok, err = special_apply()
            else
                for _, s in ipairs(sites) do
                    ok, err = apply_site(s)

                    if not ok then
                        break
                    end
                end
            end

            if not ok then
                say("%s: не включилось (%s)", label, tostring(err or "нет причины"))
                sync_switch(ref, false)
                return
            end

            say("%s: on", label)
        else
            local ok, err

            if special_revert then
                ok, err = special_revert()
            else
                for _, s in ipairs(sites) do
                    ok, err = revert_site(s)

                    if not ok then
                        break
                    end
                end
            end

            if not ok then
                say("%s: не выключилось (%s)", label, tostring(err or "нет причины"))
                sync_switch(ref, true)
            else
                say("%s: off", label)
            end
        end
    end, false)

    -- Подтянуть галочку под реальное состояние байтов: DLL мог что-то поставить
    -- при загрузке, или в конфиге NL сохранено прошлое значение.
    local st = state_fn()

    if st == "patched" then
        sync_switch(sw, true)
    elseif st ~= "original" and st ~= "mixed" then
        say("%s: байты не опознаны (%s) — переключатель не тронет код", label, tostring(st))
        sync_switch(sw, false)
    end

    return sw
end

--------------------------------------------------------------------------------
-- сборка UI
--------------------------------------------------------------------------------

local ACCENT = "\a"

pcall(function()
    ACCENT = "\a" .. ui.get_style("Link Active"):to_hex()
end)

-- ui.sidebar(name, icon_name) переименовывает сайдбар-таб этого скрипта
-- и ставит ему иконку FontAwesome (по имени, не по юникоду).
pcall(function()
    ui.sidebar(ACCENT .. "Patch" .. "\aDEFAULT", "gear")
end)

-- ui.create(group) создаёт группу в табе этого скрипта.
local grp_lag = ui.create("Lag record")
local grp_bt  = ui.create("Backtrack")
local grp_def = ui.create("Defensive")

add_switch(grp_lag, "Preserve valid",
    "NL перестаёт выбрасывать валидные записи из выбора:\n" ..
    "снимается условный переход после test eax,0x808.",
    { S_PRESERVE })

add_switch(grp_lag, "Skip break distance",
    "Убирает фильтр по дистанции в select_lagrecord\n" ..
    "(иначе свежие записи отбрасываются в лейте). Два сайта.",
    { S_SKIP1, S_SKIP2 })

add_switch(grp_bt, "Force 0.200s window",
    "NOP двух вычитаний тика перед сборкой окна бэктрака:\n" ..
    "окно остаётся 0.200000003 вместо 0.2 - interval_per_tick.",
    { S_WIN1, S_WIN2 })

add_switch(grp_def, "Early activate",
    "Дефенсив включается на тик раньше: dec edi -> nop\n" ..
    "перед сверкой с тиккаунтом.",
    { S_DEF_EARLY })

add_switch(grp_def, "On backtrack",
    "Дефенсив включается и при стрельбе по бэктраку:\n" ..
    "je уводится в пещеру, которая ставит флаг [esi+1Ah] и возвращается.",
    {}, apply_def_bt, revert_def_bt, def_bt_state)

events.shutdown(function()
    local plain = { S_PRESERVE, S_SKIP1, S_SKIP2, S_WIN1, S_WIN2, S_DEF_EARLY }

    for i = 1, #plain do
        pcall(revert_site, plain[i])
    end

    pcall(revert_def_bt)
end)

-- KALOLOSE :: панель патчей (Lua)
--
-- Это полноценный скрипт NL: свой таб в сайдбаре, внутри — группы с чекбоксами,
-- слайдерами, комбобоксом и кнопками (как у обычного скрипта вроде Persistence).
-- Байты правит сам, через ffi + VirtualProtect, и перед каждой записью сверяет
-- сайт: на несовпавшей сборке ничего не пишется, переключатель возвращается
-- назад, а в консоль NL уходит причина.
--
--   ui.sidebar(name, icon_name)  — имя и иконка таба этого скрипта (иконка по
--                                  имени FontAwesome, не юникод-символом).
--   ui.create(group)             — группа внутри таба этого скрипта.
--   group:switch / :slider / :combo / :button / :label
--   item:get / :set / :tooltip / :set_callback / :disabled
--
-- Куда класть: <nl_cloud>/scripts/kalolose_panel.lua (тип "Script", .lua) —
-- именно оттуда NL читает пользовательские скрипты. Панель уже едет внутри DLL
-- (neverlose/lua_panel.cpp) и выкладывается туда сама при старте лоадера.
--
-- Где искать меню: категория Scripts в сайдбаре -> скрипт kalolose_panel
-- (включить галочкой) -> его меню появляется табом с именем KALOLOSE.
--
-- Адреса — смещения от фиксированной базы образа NL (0x412A0000).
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

local function hex(addr, size)
    local bytes = read_bytes(addr, size)

    if not bytes then
        return "??"
    end

    local out = {}

    for i = 1, #bytes do
        out[i] = string.format("%02X", bytes[i])
    end

    return table.concat(out, " ")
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
    cave    = 0,
    patched = false,
    orig    = nil,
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
    if def_bt_state() == "original" then
        def_bt.patched = false
        return true
    end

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
-- список возможностей: одна запись = один переключатель в меню
--------------------------------------------------------------------------------

local FEATURES = {
    {
        key   = "preserve",
        label = "Preserve valid",
        tip   = "NL перестаёт выбрасывать валидные записи из выбора:\n" ..
                "снимается условный переход после test eax,0x808.",
        sites = { S_PRESERVE },
    },
    {
        key   = "skip",
        label = "Skip break distance",
        tip   = "Убирает фильтр по дистанции в select_lagrecord\n" ..
                "(иначе свежие записи отбрасываются в лейте). Два сайта.",
        sites = { S_SKIP1, S_SKIP2 },
    },
    {
        key   = "window",
        label = "Force 0.200 s window",
        tip   = "NOP двух вычитаний тика перед сборкой окна бэктрака:\n" ..
                "окно остаётся 0.200000003 вместо 0.2 - interval_per_tick.\n" ..
                "Два сайта. Не включай вместе с backtrack_window_020.lua.",
        sites = { S_WIN1, S_WIN2 },
    },
    {
        key   = "early",
        label = "Early activate",
        tip   = "Дефенсив включается на тик раньше: dec edi -> nop\n" ..
                "перед сверкой с тиккаунтом.",
        sites = { S_DEF_EARLY },
    },
    {
        key    = "def_bt",
        label  = "On backtrack",
        tip    = "Дефенсив включается и при стрельбе по бэктраку:\n" ..
                 "je уводится в пещеру, которая ставит флаг [esi+1Ah] и возвращается.",
        sites  = {},
        apply  = apply_def_bt,
        revert = revert_def_bt,
        state  = def_bt_state,
    },
}

local by_key = {}

for i = 1, #FEATURES do
    by_key[FEATURES[i].key] = FEATURES[i]
end

local function feature_state(f)
    if f.state then
        return f.state()
    end

    if #f.sites == 0 then
        return "unknown"
    end

    return group_state(f.sites)
end

local function feature_apply(f)
    if f.apply then
        return f.apply()
    end

    local ok, err = true, nil

    for _, s in ipairs(f.sites) do
        ok, err = apply_site(s)

        if not ok then
            return false, err
        end
    end

    return ok
end

local function feature_revert(f)
    if f.revert then
        return f.revert()
    end

    local ok, err = true, nil

    for _, s in ipairs(f.sites) do
        ok, err = revert_site(s)

        if not ok then
            return false, err
        end
    end

    return ok
end

--------------------------------------------------------------------------------
-- консоль / файл
--------------------------------------------------------------------------------

local log_to_file = false
local log_lines   = {}

local function stamp()
    local s = ""

    pcall(function()
        s = os.date("[%H:%M:%S] ")
    end)

    return s
end

local function say(fmt, ...)
    -- ВАЖНО: "..." нельзя использовать внутри вложенной функции (Lua 5.1/LuaJIT
    -- ругается "cannot use '...' outside a vararg function"), поэтому формат
    -- отдаём pcall'у вместе с аргументами, а не через замыкание.
    local ok, text = pcall(string.format, fmt, ...)

    if not ok or type(text) ~= "string" then
        return
    end

    pcall(print, "[kalolose] " .. text)

    if not log_to_file or type(files) ~= "table" then
        return
    end

    log_lines[#log_lines + 1] = stamp() .. text

    while #log_lines > 200 do
        table.remove(log_lines, 1)
    end

    pcall(function()
        files.write("kalolose_panel.log", table.concat(log_lines, "\n") .. "\n")
    end)
end

--------------------------------------------------------------------------------
-- меню
--------------------------------------------------------------------------------

local suppress = false
local menu_ready = false
local shutting_down = false

local item_set = function(item, value)
    if not item then
        return
    end

    suppress = true
    pcall(function() item:set(value) end)
    suppress = false
end

local function set_feature(f, want, quiet)
    if want then
        local ok, err = feature_apply(f)

        if not ok then
            item_set(f.item, false)

            if not quiet then
                say("%s: не включилось (%s)", f.label, tostring(err or "нет причины"))
            end

            return false
        end

        item_set(f.item, true)

        if not quiet then
            say("%s: on", f.label)
        end

        return true
    end

    local ok, err = feature_revert(f)

    if not ok then
        item_set(f.item, true)

        if not quiet then
            say("%s: не выключилось (%s)", f.label, tostring(err or "нет причины"))
        end

        return false
    end

    item_set(f.item, false)

    if not quiet then
        say("%s: off", f.label)
    end

    return true
end

-- Привести байты к тому, что стоит в меню (после загрузки конфига, после
-- задержки старта и в периодической проверке).
local function reconcile(verbose)
    if shutting_down then
        return
    end

    for i = 1, #FEATURES do
        local f = FEATURES[i]

        if f.item then
            local want = false

            pcall(function()
                want = f.item:get() and true or false
            end)

            local st = feature_state(f)

            if want and st ~= "patched" then
                local ok, err = feature_apply(f)

                if ok then
                    if verbose then
                        say("%s: байты были не на месте — переставил", f.label)
                    end
                else
                    item_set(f.item, false)
                    say("%s: не включилось (%s)", f.label, tostring(err or "нет причины"))
                end
            elseif (not want) and st == "patched" then
                local ok, err = feature_revert(f)

                if ok then
                    if verbose then
                        say("%s: байты стояли без галочки — снял", f.label)
                    end
                else
                    say("%s: не снялось (%s)", f.label, tostring(err or "нет причины"))
                end
            end
        end
    end
end

local function dump_state()
    for i = 1, #FEATURES do
        local f = FEATURES[i]

        say("%s: %s", f.label, tostring(feature_state(f)))

        if #f.sites > 0 then
            for _, s in ipairs(f.sites) do
                say("   0x%08X: %s", abs(s.off) + s.at, hex(abs(s.off) + s.at, #s.patch))
            end
        else
            say("   0x%08X: %s", abs(DEF_BT_OFF), hex(abs(DEF_BT_OFF), 6))
        end
    end

    say("база NL 0x%08X, пещера %s", abs(0), def_bt.cave ~= 0 and string.format("0x%08X", def_bt.cave) or "нет")
end

-- Группы таба. ui.create(group) создаёт группу в табе этого скрипта.
local grp_main = ui.create("Control")
local grp_lag  = ui.create("Lag record")
local grp_bt   = ui.create("Backtrack")
local grp_def  = ui.create("Defensive")
local grp_info = ui.create("Diagnostics")

-- Виджеты, которых нет в этой сборке NL, не должны ронять весь скрипт:
-- создаём через pcall и просто не показываем то, что не создалось.
local function widget(factory, what)
    local ok, item = pcall(factory)

    if ok and item ~= nil then
        return item
    end

    say("виджет %s в этой сборке NL недоступен — пропускаю", tostring(what))
    return nil
end

-- Имя и иконка таба (FontAwesome, по имени). Если стиль недоступен — без цвета.
local ACCENT = ""

pcall(function()
    ACCENT = "\a" .. ui.get_style("Link Active"):to_hex()
end)

local function tab_name()
    if ACCENT ~= "" then
        return ACCENT .. "KALOLOSE" .. "\aDEFAULT"
    end

    return "KALOLOSE"
end

local named = pcall(function()
    ui.sidebar(tab_name(), "wrench")
end)

if not named then
    pcall(function()
        ui.sidebar("KALOLOSE", "gear")
    end)
end

--------------------------------------------------------------------------------
-- слайдеры и комбобокс
--------------------------------------------------------------------------------

local delay_item = widget(function()
    return grp_main:slider("Apply delay", 0, 3000, 400, 1, " ms")
end, "slider")
local period_item = widget(function()
    return grp_main:slider("Byte check", 250, 5000, 1000, 1, " ms")
end, "slider")

pcall(function()
    delay_item:tooltip("Сколько подождать после загрузки, прежде чем ставить байты.\n" ..
                       "400 мс хватает, чтобы NL успел инициализировать модули.")
end)

pcall(function()
    period_item:tooltip("Как часто сверять байты с галочками. Если что-то снаружи\n" ..
                        "вернуло оригинал (перезагрузка скриптов, конфиг) — панель переставит.")
end)

local profile_item = widget(function()
    return grp_main:combo("Profile", { "Custom", "Soft", "Full" })
end, "combo")

pcall(function()
    profile_item:tooltip("Свой — ничего не трогает, галочки вручную.\n" ..
                         "Мягкий — только Preserve valid.\n" ..
                         "Полный — все патчи сразу.")
end)

local log_item = widget(function()
    return grp_main:switch("Log to file", false)
end, "switch")

pcall(function()
    log_item:tooltip("Писать строки [kalolose] в kalolose_panel.log рядом со скриптом.")
end)

pcall(function()
    log_item:set_callback(function(ref)
        if suppress then
            return
        end

        log_to_file = ref:get() and true or false
        say("лог в файл: %s", log_to_file and "on" or "off")
    end, false)
end)

-- Галочка "лог в файл" могла остаться включённой с прошлой сессии NL.
pcall(function()
    if log_item ~= nil then
        log_to_file = log_item:get() and true or false
    end
end)

local function apply_preset(name)
    local map = nil

    if name == "Soft" then
        map = { preserve = true }
    elseif name == "Full" then
        map = { preserve = true, skip = true, window = true, early = true, def_bt = true }
    end

    if not map then
        return
    end

    local applied = 0

    for i = 1, #FEATURES do
        local f = FEATURES[i]

        if set_feature(f, map[f.key] == true, true) then
            applied = applied + 1
        end
    end

    say("профиль «%s»: включено %d из %d", name, applied, #FEATURES)
end

pcall(function()
    profile_item:set_callback(function(ref)
        if suppress then
            return
        end

        local value = ""

        pcall(function()
            value = tostring(ref:get())
        end)

        apply_preset(value)
    end, false)
end)

--------------------------------------------------------------------------------
-- переключатели
--------------------------------------------------------------------------------

local function make_switch(group, f)
    local created, sw = pcall(function()
        return group:switch(f.label)
    end)

    if not created or sw == nil then
        say("%s: не удалось создать переключатель — патч остался недоступен", f.label)
        return nil
    end

    pcall(function()
        sw:tooltip(f.tip)
    end)

    f.item = sw

    local hooked = pcall(function()
        sw:set_callback(function(ref)
            if suppress or not menu_ready then
                return
            end

            set_feature(f, ref:get() and true or false)
        end, false)
    end)

    if not hooked then
        say("%s: не удалось повесить обработчик — переключатель не тронет код", f.label)
        pcall(function() sw:disabled(true) end)
    end

    -- Подтянуть галочку под реальное состояние байтов: патч мог остаться от
    -- прошлой загрузки скрипта, или в конфиге NL сохранено старое значение.
    local st = feature_state(f)

    if st == "patched" then
        item_set(sw, true)
    elseif st == "mixed" then
        local ok = feature_revert(f)
        item_set(sw, false)
        say("%s: сайты в разном состоянии, привёл к выключенному (%s)",
            f.label, ok and "ок" or "частично")
    elseif st ~= "original" then
        item_set(sw, false)
        pcall(function() sw:disabled(true) end)
        say("%s: байты не опознаны (%s) — переключатель выключен, код не трогаю",
            f.label, tostring(st))
    end

    return sw
end

make_switch(grp_lag, by_key.preserve)
make_switch(grp_lag, by_key.skip)
make_switch(grp_bt, by_key.window)
make_switch(grp_def, by_key.early)
make_switch(grp_def, by_key.def_bt)

-- Окно бэктрака — фиксированные 0.200 c, поэтому вместо слайдера подпись:
-- оба сайта NOP'ятся целиком, промежуточных значений в коде нет.
local win_note = widget(function()
    return grp_bt:label("Window: 0.200000003 s (2 sites)")
end, "label")

pcall(function()
    win_note:tooltip("Хочешь другое значение — это уже не байтовый патч, а правка\n" ..
                     "самой логики NL: таких констант по этим адресам нет.")
end)

--------------------------------------------------------------------------------
-- кнопки и подписи
--------------------------------------------------------------------------------

widget(function()
    return grp_main:button("Apply enabled", function()
        reconcile(true)
        say("проверка по кнопке: готово")
    end)
end, "button")

widget(function()
    return grp_main:button("Revert all", function()
        for i = #FEATURES, 1, -1 do
            local f = FEATURES[i]
            local ok, err = feature_revert(f)

            if ok then
                item_set(f.item, false)
            else
                say("%s: не снялось (%s)", f.label, tostring(err or "нет причины"))
            end
        end

        item_set(profile_item, "Custom")
        say("все патчи сняты")
    end)
end, "button")

widget(function()
    return grp_info:button("Show state", function()
        dump_state()
    end)
end, "button")

local info_label = widget(function()
    return grp_info:label("Byte check: on, log to console")
end, "label")

pcall(function()
    info_label:tooltip("На чужой сборке NL ни одна запись не пройдёт: сайт не совпадёт\n" ..
                       "по байтам, в консоль уйдёт причина, галочка вернётся назад.")
end)

menu_ready = true

--------------------------------------------------------------------------------
-- отложенный старт и периодическая сверка
--------------------------------------------------------------------------------

local since_load = 0
local since_check = 0
local started = false

local function seconds(item, fallback)
    local ms = fallback

    pcall(function()
        ms = tonumber(item:get()) or fallback
    end)

    if ms < 0 then
        ms = 0
    end

    return ms / 1000
end

local function tick()
    if shutting_down then
        return
    end

    local dt = 0

    pcall(function()
        dt = tonumber(globals.frametime) or 0
    end)

    if dt < 0 or dt > 1 then
        dt = 0.016
    end

    since_load = since_load + dt

    if not started then
        if since_load >= seconds(delay_item, 400) then
            started = true
            since_check = 0
            reconcile(false)
            say("панель готова: таб KALOLOSE, %d переключателей", #FEATURES)
        end

        return
    end

    since_check = since_check + dt

    if since_check >= seconds(period_item, 1000) then
        since_check = 0
        reconcile(true)
    end
end

pcall(function()
    events.render(function()
        pcall(tick)
    end)
end)

-- После загрузки конфига значения пунктов меню меняются — приводим к ним байты.
pcall(function()
    events.config_state(function(state)
        if shutting_down then
            return
        end

        if state == "post_load" then
            pcall(function() reconcile(false) end)
        end
    end)
end)

--------------------------------------------------------------------------------
-- выгрузка скрипта: вернуть оригинальные байты
--------------------------------------------------------------------------------

local function unload()
    if shutting_down then
        return
    end

    shutting_down = true

    for i = 1, #FEATURES do
        pcall(feature_revert, FEATURES[i])
    end
end

pcall(function()
    events.shutdown(function()
        unload()
    end)
end)

-- Ручной откат из консоли NL: lua_run kalolose_revert()
pcall(function()
    kalolose_revert = unload
end)

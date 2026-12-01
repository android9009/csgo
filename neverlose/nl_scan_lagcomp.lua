--[[
    nl_scan_lagcomp.lua — Neverlose

    Разведка лагрекорда: находит в загруженном модуле чита все места, где
    используется константа 200 мс (0.2f / 0.2 double / целое 200), и выгружает
    вокруг них байты в текстовый файл. Файл маленький (десятки килобайт), его
    можно прислать целиком — по нему уже видно, где считается окно
    лагкомпенсации и где отбраковывается запись.

    Почему так, а не «взять nl.bin и грепнуть»: nl.bin — образ без PE-заголовка
    (первые 0x1000 байт нули, дальше страницы кода), причём примерно с 0x1400000
    и до 0x2400000 лежит область с энтропией 7.97-7.99, то есть упакованный или
    виртуализированный код. Строк «backtrack»/«multipoint»/«resolver» в файле
    нет вообще — они шифруются при упаковке. Поэтому искать надо по константам,
    а сверять — по реальным адресам в памяти, где модуль уже распакован.

    Что делает скрипт:
      1. находит базу модуля (по имени из поля «Модуль»);
      2. собирает все вхождения 0.2f (CD CC 4C 3E), 0.2 double (9A 99 99 99 99
         99 C9 3F) и целого 200 (C8 00 00 00) в непустых регионах;
      3. для 0.2f ищет ссылки из кода (D9 05 / D8 0D / F3 0F 10 05 / 68 / B8..BF)
         — это и есть кандидаты «окно лагкомпенсации»;
      4. пишет nl_lagcomp_scan.txt: база, размер и по каждому кандидату адрес
         константы, адрес ссылки и 96 байт кода вокруг ссылки в hex.

    Ничего не патчит — только читает и сохраняет.
]]

local ffi = require("ffi")
local bit = require("bit")

ffi.cdef[[
    void* GetModuleHandleA(const char* name);
    unsigned long VirtualQuery(const void* addr, void* mbi, unsigned long size);
]]

local MBI_SIZE = 28
local MAX_CONST_HITS = 400
local MAX_XREF_PER_CONST = 8
local WINDOW = 96

local menu = ui.create("nl scan lagcomp")

local module_field = menu:input("Модуль", "neverlose.dll")
local whole_module = menu:switch("Сканировать весь модуль", true)
local status = menu:label("нажми кнопку — файл появится в папке nl")

local function module_range(name)
    local handle = ffi.C.GetModuleHandleA(name)
    if handle == nil then
        return nil
    end
    local base = ffi.cast("uint8_t*", handle)
    local mbi = ffi.new("uint8_t[28]")
    if ffi.C.VirtualQuery(ffi.cast("const void*", base), mbi, MBI_SIZE) == 0 then
        return nil
    end
    local region = tonumber(ffi.cast("unsigned long*", mbi + 12)[0])
    -- Размер образа берём из PE-заголовка: точнее, чем регион VirtualQuery.
    local lfanew = tonumber(ffi.cast("uint32_t*", ffi.cast("uint8_t*", base) + 0x3C)[0])
    local size = region
    if lfanew and lfanew > 0 and lfanew < 0x1000 then
        local p = ffi.cast("uint8_t*", base)
        if p[lfanew] == 0x50 and p[lfanew + 1] == 0x45 then
            size = tonumber(ffi.cast("uint32_t*", p + lfanew + 0x50)[0])
        end
    end
    return base, size, region
end

local function find_all(base, size, bytes)
    local hits = {}
    local p = ffi.cast("uint8_t*", base)
    local len = #bytes
    for i = 0, size - len do
        local ok = true
        for j = 1, len do
            if p[i + j - 1] ~= bytes[j] then
                ok = false
                break
            end
        end
        if ok then
            hits[#hits + 1] = ffi.cast("uint8_t*", p + i)
            if #hits >= MAX_CONST_HITS then
                break
            end
        end
    end
    return hits
end

local function code_refs(base, size, target)
    -- Ссылки на абсолютный адрес: fld/fstp dword [addr], movss xmm, [addr],
    -- push imm32, mov reg, imm32.
    local out = {}
    local p = ffi.cast("uint8_t*", base)
    local value = tonumber(ffi.cast("uintptr_t", target))
    local bytes = {
        bit.band(value, 0xFF),
        bit.band(bit.rshift(value, 8), 0xFF),
        bit.band(bit.rshift(value, 16), 0xFF),
        bit.band(bit.rshift(value, 24), 0xFF),
    }
    for i = 0, size - 7 do
        -- D9 05 / D8 0D / F3 0F 10 05 / F3 0F 11 05 / 68 / B8..BF
        local b0, b1, b2, b3 = p[i], p[i + 1], p[i + 2], p[i + 3]
        local where = nil
        if (b0 == 0xD9 and b1 == 0x05) or (b0 == 0xD8 and (b1 == 0x05 or b1 == 0x0D)) then
            if p[i + 2] == bytes[1] and p[i + 3] == bytes[2] and
               p[i + 4] == bytes[3] and p[i + 5] == bytes[4] then
                where = 2
            end
        elseif b0 == 0xF3 and b1 == 0x0F and (b2 == 0x10 or b2 == 0x11) and b3 == 0x05 then
            if p[i + 4] == bytes[1] and p[i + 5] == bytes[2] and
               p[i + 6] == bytes[3] and p[i + 7] == bytes[4] then
                where = 4
            end
        elseif b0 == 0x68 then
            if b1 == bytes[1] and b2 == bytes[2] and b3 == bytes[3] and p[i + 4] == bytes[4] then
                where = 1
            end
        elseif b0 >= 0xB8 and b0 <= 0xBF then
            if b1 == bytes[1] and b2 == bytes[2] and b3 == bytes[3] and p[i + 4] == bytes[4] then
                where = 1
            end
        end
        if where then
            out[#out + 1] = ffi.cast("uint8_t*", p + i)
            if #out >= MAX_XREF_PER_CONST then
                break
            end
        end
    end
    return out
end

local function hex_of(addr, count)
    local p = ffi.cast("uint8_t*", addr)
    local parts = {}
    for i = 0, count - 1 do
        parts[#parts + 1] = string.format("%02X", p[i])
    end
    return table.concat(parts, " ")
end

menu:button("Сканировать", function()
    local name = module_field:get() or "neverlose.dll"
    local base, size, region = module_range(name)
    if not base then
        print_error(string.format("[nl scan] модуль «%s» не загружен", name))
        return
    end

    local base_ptr = tonumber(ffi.cast("uintptr_t", base))
    local lines = {}
    lines[#lines + 1] = string.format("# module=%s base=%08X size=%X region=%X",
        name, base_ptr, size, region)

    local constants = {
        { name = "float 0.2f", bytes = { 0xCD, 0xCC, 0x4C, 0x3E } },
        { name = "double 0.2", bytes = { 0x9A, 0x99, 0x99, 0x99, 0x99, 0x99, 0xC9, 0x3F } },
        { name = "int 200", bytes = { 0xC8, 0x00, 0x00, 0x00 } },
    }

    local total = 0
    for _, constant in ipairs(constants) do
        local hits = find_all(base, size, constant.bytes)
        lines[#lines + 1] = string.format("## %s: %d вхождений", constant.name, #hits)
        for _, hit in ipairs(hits) do
            local hit_addr = tonumber(ffi.cast("uintptr_t", hit))
            lines[#lines + 1] = string.format("const %08X  %s", hit_addr, constant.name)
            -- Ссылки ищем только для float/double: целых 200 в коде слишком много.
            if constant.name ~= "int 200" then
                local refs = code_refs(base, size, hit)
                for _, ref in ipairs(refs) do
                    local ref_addr = tonumber(ffi.cast("uintptr_t", ref))
                    local start = ffi.cast("uint8_t*", ref) - math.floor(WINDOW / 2)
                    lines[#lines + 1] = string.format("code  %08X  (модуль+%X)  %s",
                        ref_addr, ref_addr - base_ptr, hex_of(start, WINDOW))
                    total = total + 1
                end
            end
        end
    end

    lines[#lines + 1] = string.format("# кандидатов в коде: %d", total)
    local text = table.concat(lines, "\n")
    if files.write("nl_lagcomp_scan.txt", text) then
        print(string.format("[nl scan] готово: nl_lagcomp_scan.txt, %d строк, %d кандидатов",
            #lines, total))
        status:set(string.format("готово, кандидатов %d", total))
    else
        print_error("[nl scan] не смог записать nl_lagcomp_scan.txt")
    end
end)

print("[nl scan] загружен: разведка лагрекорда по константам, ничего не патчит")

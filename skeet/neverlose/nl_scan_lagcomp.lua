--[[
    nl_scan_lagcomp.lua — Neverlose

    Разведка лагрекорда по ЖИВОЙ памяти. Имя модуля не нужно.

    Почему имя не нужно: FemboyLose грузит чит вручную (PEB_SPOOF.h, HookFn,
    VEH), поэтому модуля может не быть в списке загрузчика вообще — Windows о
    нём не знает. Мануально замапленный образ живёт в приватных исполняемых
    регионах (MEM_PRIVATE + PAGE_EXECUTE_*), и искать надо именно там. Скрипт
    перебирает регионы через VirtualQuery, а список модулей печатает только для
    справки.

    Почему нельзя по nl.bin: в файле нет ни одной строки игровой логики —
    hitbox/hitchance/damage/desync/m_fl дают 0 вхождений, а 16 МБ
    (0x1400000-0x2400000) имеют энтропию 7.99, то есть это шифрованный блок.
    Плейн-часть — LuaJIT, TLS и заглушки лоадера. Код чита в рабочем виде
    существует только в памяти, куда его расшифровал лоадер.

    Что делает:
      1. печатает приватные исполняемые регионы (база, размер, права);
      2. в каждом сканит константы окна лагкомпенсации: 0.2f (CD CC 4C 3E),
         0.2 double, целое 200 (C8 00 00 00);
      3. для 0.2f/0.2 ищет ссылки из кода (D9 05, D8 05/0D, F3 0F 10/11 05,
         68, B8..BF) и выгружает 96 байт вокруг каждой;
      4. пишет nl_lagcomp_scan.txt — его можно прислать целиком, он небольшой.

    Ничего не патчит: только чтение и запись отчёта.
]]

local ffi = require("ffi")
local bit = require("bit")

ffi.cdef[[
    unsigned long VirtualQuery(const void* addr, void* mbi, unsigned long size);
    void* GetModuleHandleA(const char* name);
]]

local MBI_SIZE = 28
local MEM_COMMIT = 0x1000
local MEM_PRIVATE = 0x20000
local PAGE_EXECUTE = 0x10
local PAGE_EXECUTE_READ = 0x20
local PAGE_EXECUTE_READWRITE = 0x40
local PAGE_EXECUTE_WRITECOPY = 0x80

local MAX_CONST_HITS = 600
local MAX_XREF_PER_CONST = 8
local WINDOW = 96
local MIN_REGION = 0x10000 -- мелочь не интересна

local menu = ui.create("nl scan lagcomp")

local scan_private = menu:switch("Сканировать приватную исполняемую память", true)
local scan_modules = menu:switch("Сканировать и модули (справочно)", true)
local status = menu:label("нажми «Сканировать» — отчёт появится в папке nl")

local function region_info(address)
    local mbi = ffi.new("uint8_t[28]")
    if ffi.C.VirtualQuery(ffi.cast("const void*", address), mbi, MBI_SIZE) == 0 then
        return nil
    end
    return {
        base = tonumber(ffi.cast("uintptr_t", ffi.cast("uint8_t*", mbi)[0])),
        size = tonumber(ffi.cast("unsigned long*", mbi + 12)[0]),
        state = tonumber(ffi.cast("unsigned long*", mbi + 16)[0]),
        protect = tonumber(ffi.cast("unsigned long*", mbi + 20)[0]),
        type = tonumber(ffi.cast("unsigned long*", mbi + 24)[0]),
    }
end

local function executable(protect)
    return protect == PAGE_EXECUTE or protect == PAGE_EXECUTE_READ or
        protect == PAGE_EXECUTE_READWRITE or protect == PAGE_EXECUTE_WRITECOPY
end

local function collect_regions()
    local out = {}
    local address = 0x10000
    while address < 0x7FFF0000 do
        local info = region_info(address)
        if not info or info.size == 0 then
            address = address + 0x10000
        else
            if info.state == MEM_COMMIT and executable(info.protect) and info.size >= MIN_REGION then
                out[#out + 1] = info
            end
            address = info.base + info.size
        end
    end
    return out
end

local function find_all(base, size, bytes, limit)
    local hits = {}
    local p = ffi.cast("uint8_t*", base)
    local len = #bytes
    if size < len then
        return hits
    end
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
            if #hits >= limit then
                break
            end
        end
    end
    return hits
end

local function code_refs(base, size, target)
    local out = {}
    local p = ffi.cast("uint8_t*", base)
    local value = tonumber(ffi.cast("uintptr_t", target))
    local b1 = bit.band(value, 0xFF)
    local b2 = bit.band(bit.rshift(value, 8), 0xFF)
    local b3 = bit.band(bit.rshift(value, 16), 0xFF)
    local b4 = bit.band(bit.rshift(value, 24), 0xFF)
    for i = 0, size - 8 do
        local op, m1, m2 = p[i], p[i + 1], p[i + 2]
        local where = nil
        if (op == 0xD9 and m1 == 0x05) or (op == 0xD8 and (m1 == 0x05 or m1 == 0x0D)) then
            if p[i + 2] == b1 and p[i + 3] == b2 and p[i + 4] == b3 and p[i + 5] == b4 then
                where = 2
            end
        elseif op == 0xF3 and m1 == 0x0F and (m2 == 0x10 or m2 == 0x11) and p[i + 3] == 0x05 then
            if p[i + 4] == b1 and p[i + 5] == b2 and p[i + 6] == b3 and p[i + 7] == b4 then
                where = 4
            end
        elseif op == 0x68 and m1 == b1 and m2 == b2 and p[i + 3] == b3 and p[i + 4] == b4 then
            where = 1
        elseif op >= 0xB8 and op <= 0xBF and m1 == b1 and m2 == b2 and
               p[i + 3] == b3 and p[i + 4] == b4 then
            where = 1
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

local CONSTANTS = {
    { name = "float 0.2f", bytes = { 0xCD, 0xCC, 0x4C, 0x3E }, follow = true },
    { name = "double 0.2", bytes = { 0x9A, 0x99, 0x99, 0x99, 0x99, 0x99, 0xC9, 0x3F }, follow = true },
    { name = "int 200", bytes = { 0xC8, 0x00, 0x00, 0x00 }, follow = false },
}

local function scan_region(lines, base_ptr, size, label, counter)
    local base = ffi.cast("uint8_t*", base_ptr)
    for _, constant in ipairs(CONSTANTS) do
        local hits = find_all(base, size, constant.bytes, MAX_CONST_HITS)
        if #hits > 0 then
            lines[#lines + 1] = string.format("## %s: %d вхождений", constant.name, #hits)
        end
        for _, hit in ipairs(hits) do
            local hit_addr = tonumber(ffi.cast("uintptr_t", hit))
            lines[#lines + 1] = string.format("const %08X  %s  [%s]", hit_addr, constant.name, label)
            if constant.follow then
                for _, ref in ipairs(code_refs(base, size, hit)) do
                    local ref_addr = tonumber(ffi.cast("uintptr_t", ref))
                    local start = ffi.cast("uint8_t*", ref) - math.floor(WINDOW / 2)
                    lines[#lines + 1] = string.format("code  %08X  (регион+%X)  %s",
                        ref_addr, ref_addr - base_ptr, hex_of(start, WINDOW))
                    counter.total = counter.total + 1
                end
            end
        end
    end
end

menu:button("Сканировать", function()
    local lines = {}
    local counter = { total = 0 }

    lines[#lines + 1] = "# nl lagcomp scan"

    if scan_private:get() then
        local regions = collect_regions()
        lines[#lines + 1] = string.format("## приватных исполняемых регионов: %d", #regions)
        for _, info in ipairs(regions) do
            local label = string.format("%08X+%X", info.base, info.size)
            lines[#lines + 1] = string.format("region %08X  size %X  protect %X  type %X",
                info.base, info.size, info.protect, info.type)
            -- Сканируем только приватные: чит мапается вручную, файла за ним нет.
            if info.type == MEM_PRIVATE then
                scan_region(lines, info.base, info.size, label, counter)
            end
        end
    end

    if scan_modules:get() then
        local candidates = { "neverlose.dll", "nl.dll", "neverlose32.dll", "nl_core.dll" }
        for _, name in ipairs(candidates) do
            local handle = ffi.C.GetModuleHandleA(name)
            if handle ~= nil then
                local base = ffi.cast("uint8_t*", handle)
                local info = region_info(tonumber(ffi.cast("uintptr_t", base)))
                local size = info and info.size or 0
                lines[#lines + 1] = string.format("module %s at %08X size %X", name,
                    tonumber(ffi.cast("uintptr_t", base)), size)
                if size > 0 then
                    scan_region(lines, tonumber(ffi.cast("uintptr_t", base)), size, name, counter)
                end
            end
        end
    end

    lines[#lines + 1] = string.format("# кандидатов в коде: %d", counter.total)
    local text = table.concat(lines, "\n")
    if files.write("nl_lagcomp_scan.txt", text) then
        print(string.format("[nl scan] готово: nl_lagcomp_scan.txt, строк %d, кандидатов %d",
            #lines, counter.total))
        status:set(string.format("готово: строк %d, кандидатов %d", #lines, counter.total))
    else
        print_error("[nl scan] не смог записать nl_lagcomp_scan.txt")
    end
end)

print("[nl scan] загружен: ищет лагрекорд по константам в приватной исполняемой памяти")

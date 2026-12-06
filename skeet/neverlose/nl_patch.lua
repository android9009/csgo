--[[
    nl_patch.lua — Neverlose

    Патчер и дампер модуля чита в стиле viera utils: FFI, VirtualQuery по
    регионам, сигнатурный скан, VirtualProtect + запись байт, восстановление.

    Зачем дампер: патчить вслепую нельзя. Сигнатура зависит от конкретной
    сборки Neverlose, а её DLL у меня нет — есть только твоя машина. Поэтому
    скрипт сначала выгружает образ модуля из памяти (он там уже распакован,
    в отличие от файла на диске), ты присылаешь файл, я по нему нахожу
    лагрекорд-менеджер и мультипойнт-генератор и отдаю готовые сигнатуры.

    Рабочий процесс:
      1. кнопка «Список модулей» — в консоль уйдёт имя/база/размер загруженных
         модулей, чтобы точно знать, как называется NL в этой сборке;
      2. кнопка «Дамп модуля» — пишет nl_dump.partNN.bin рядом с конфигами;
      3. дальше по сигнатурам: «Найти сигнатуру» проверяет, что байты совпали
         (и печатает адреса), «Применить патч» пишет байты, «Вернуть байты»
         откатывает — оригинал сохраняется до записи.

    Ничего не патчится само: любая запись в память — только по нажатию кнопки
    с явно указанными байтами.
]]

local ffi = require("ffi")
local bit = require("bit")

ffi.cdef[[
    void* GetModuleHandleA(const char* name);
    void* GetCurrentProcess(void);
    int   VirtualProtect(void* addr, unsigned long size, unsigned long prot, unsigned long* old);
    unsigned long VirtualQuery(const void* addr, void* mbi, unsigned long size);
    int   FlushInstructionCache(void* process, const void* base, unsigned long size);
    void* VirtualAlloc(void* addr, unsigned long size, unsigned long type, unsigned long prot);
    int   VirtualFree(void* addr, unsigned long size, unsigned long type);
    int   EnumProcessModules(void* process, void** modules, unsigned long bytes, unsigned long* needed);
]]

local PAGE_EXECUTE_READWRITE = 0x40
local PAGE_EXECUTE_READ = 0x20
local MBI_SIZE = 28 -- sizeof(MEMORY_BASIC_INFORMATION) в x86

local ffi_ok = pcall(function()
    return ffi.C.GetModuleHandleA
end)

-- ============================================================== утилиты ====

local function hexdump_bytes(text)
    -- "48 8B 05 ?? ?? ?? ??" -> { [1] = 0x48, [2] = 0x8B, [3] = 0x05, ... }
    -- nil в таблице означает wildcard.
    local out = {}
    for token in text:gmatch("%S+") do
        if token == "?" or token == "??" or token == "**" then
            out[#out + 1] = nil
            out[#out + 1] = false -- маркер дырки: false != nil, чтобы длина не рвалась
        else
            local byte = tonumber(token, 16)
            if not byte then
                return nil, "не байт: " .. token
            end
            out[#out + 1] = byte
        end
    end
    return out
end

local function region_size(base)
    local mbi = ffi.new("uint8_t[28]")
    if ffi.C.VirtualQuery(ffi.cast("const void*", base), mbi, MBI_SIZE) == 0 then
        return 0
    end
    -- RegionSize лежит по смещению 12 в x86 MEMORY_BASIC_INFORMATION.
    return tonumber(ffi.cast("unsigned long*", mbi + 12)[0])
end

local function image_size(base)
    -- PE: [0x3C] -> e_lfanew; +0x50 -> SizeOfImage (x86 IMAGE_OPTIONAL_HEADER32)
    local p = ffi.cast("uint8_t*", base)
    local lfanew = tonumber(ffi.cast("uint32_t*", p + 0x3C)[0])
    if not lfanew or lfanew <= 0 or lfanew > 0x1000 then
        return 0
    end
    if p[lfanew] ~= 0x50 or p[lfanew + 1] ~= 0x45 then
        return 0
    end
    return tonumber(ffi.cast("uint32_t*", p + lfanew + 0x50)[0])
end

local function scan(base, size, pattern)
    -- Прямой побайтовый скан с wildcard'ами; возвращает список адресов.
    local results = {}
    local p = ffi.cast("uint8_t*", base)
    local len = #pattern
    if len == 0 or size < len then
        return results
    end
    for i = 0, size - len do
        local ok = true
        for j = 1, len do
            local byte = pattern[j]
            if byte and byte ~= false then
                if p[i + j - 1] ~= byte then
                    ok = false
                    break
                end
            end
        end
        if ok then
            results[#results + 1] = ffi.cast("uint8_t*", p + i)
            if #results >= 64 then
                break
            end
        end
    end
    return results
end

local function write_bytes(addr, bytes)
    local old = ffi.new("unsigned long[1]")
    if ffi.C.VirtualProtect(addr, #bytes, PAGE_EXECUTE_READWRITE, old) == 0 then
        return false, "VirtualProtect не дал писать"
    end
    local p = ffi.cast("uint8_t*", addr)
    for i = 1, #bytes do
        p[i - 1] = bytes[i]
    end
    ffi.C.VirtualProtect(addr, #bytes, old[0], old)
    ffi.C.FlushInstructionCache(ffi.C.GetCurrentProcess(), addr, #bytes)
    return true
end

local function read_bytes(addr, count)
    local p = ffi.cast("uint8_t*", addr)
    local t = {}
    for i = 0, count - 1 do
        t[i + 1] = p[i]
    end
    return t
end

local function module_base(name)
    local handle = ffi.C.GetModuleHandleA(name)
    if handle == nil then
        return nil
    end
    return ffi.cast("uint8_t*", handle)
end

-- ================================================================== меню ===

local menu = ui.create("nl patch")

local module_name = menu:input("Модуль", "neverlose.dll")
local signature = menu:input("Сигнатура", "48 8B 05 ?? ?? ?? ??")
local offset = menu:input("Смещение", "0")
local patch_hex = menu:input("Байты патча", "EB 00")

local dump_base = 0
local dump_addresses = {}
local saved = {}

local function to_number(text, default)
    local n = tonumber(text)
    if not n then
        return default
    end
    return math.floor(n)
end

local function current_module()
    local name = module_name:get() or "neverlose.dll"
    local base = module_base(name)
    if not base then
        print_error(string.format("[nl patch] модуль «%s» не загружен", name))
        return nil
    end
    local size = image_size(base)
    if size == 0 then
        size = region_size(base)
    end
    if size == 0 then
        print_error("[nl patch] не смог определить размер модуля")
        return nil
    end
    return base, size, name
end

menu:button("Список модулей", function()
    if not ffi_ok then
        print_error("[nl patch] FFI недоступен")
        return
    end
    local list = ffi.new("void*[512]")
    local needed = ffi.new("unsigned long[1]")
    if ffi.C.EnumProcessModules(ffi.C.GetCurrentProcess(), list, 512 * ffi.sizeof("void*"), needed) == 0 then
        print_error("[nl patch] EnumProcessModules не сработал")
        return
    end
    local count = tonumber(needed[0]) / ffi.sizeof("void*")
    for i = 0, count - 1 do
        local base = ffi.cast("uint8_t*", list[i])
        local size = image_size(base)
        local ptr = ffi.cast("uintptr_t", base)
        print(string.format("[nl patch] %08X  %8d  #%d", tonumber(ptr), size, i + 1))
    end
end)

menu:button("Дамп модуля", function()
    local base, size, name = current_module()
    if not base then
        return
    end
    dump_base = tonumber(ffi.cast("uintptr_t", base))
    local chunk = 0x400000 -- 4 МБ на часть: строки больше не нужны
    local part = 0
    local written = 0
    while written < size do
        local take = math.min(chunk, size - written)
        local text = ffi.string(ffi.cast("const char*", ffi.cast("uint8_t*", base) + written), take)
        local path = string.format("nl_dump_%d.part%02d.bin", dump_base, part)
        if not files.write(path, text, true) then
            print_error("[nl patch] не смог записать " .. path)
            return
        end
        print(string.format("[nl patch] %s — %d байт", path, take))
        written = written + take
        part = part + 1
    end
    print(string.format("[nl patch] готово: %s, %d байт, %d частей — пришли файлы",
        name, size, part))
end)

menu:button("Найти сигнатуру", function()
    local base, size = current_module()
    if not base then
        return
    end
    local pattern, err = hexdump_bytes(signature:get() or "")
    if not pattern then
        print_error("[nl patch] " .. tostring(err))
        return
    end
    local found = scan(base, size, pattern)
    dump_addresses = found
    local base_ptr = tonumber(ffi.cast("uintptr_t", base))
    print(string.format("[nl patch] найдено %d совпадений (база модуля %08X)",
        #found, base_ptr))
    for i, addr in ipairs(found) do
        local absolute = tonumber(ffi.cast("uintptr_t", addr))
        print(string.format("[nl patch]   #%d  %08X  (модуль+%X)", i, absolute, absolute - base_ptr))
    end
end)

menu:button("Применить патч", function()
    local base, size = current_module()
    if not base then
        return
    end
    local target = nil
    local shift = to_number(offset:get() or "0", 0)
    if #dump_addresses > 0 then
        target = ffi.cast("uint8_t*", dump_addresses[1]) + shift
    else
        print_error("[nl patch] сначала найди сигнатуру")
        return
    end
    local bytes, err = hexdump_bytes(patch_hex:get() or "")
    if not bytes then
        print_error("[nl patch] " .. tostring(err))
        return
    end
    local compact = {}
    for _, byte in ipairs(bytes) do
        if byte and byte ~= false then
            compact[#compact + 1] = byte
        end
    end
    if #compact == 0 then
        print_error("[nl patch] пустые байты патча")
        return
    end
    local key = tonumber(ffi.cast("uintptr_t", target))
    if not saved[key] then
        saved[key] = read_bytes(target, #compact)
    end
    local ok, why = write_bytes(target, compact)
    if not ok then
        print_error("[nl patch] " .. tostring(why))
        return
    end
    print(string.format("[nl patch] записано %d байт по %08X", #compact, key))
end)

menu:button("Вернуть байты", function()
    local restored = 0
    for address, bytes in pairs(saved) do
        local target = ffi.cast("uint8_t*", address)
        local ok = write_bytes(target, bytes)
        if ok then
            restored = restored + 1
        end
    end
    saved = {}
    print(string.format("[nl patch] восстановлено участков: %d", restored))
end)

events.shutdown:set(function()
    local restored = 0
    for address, bytes in pairs(saved) do
        if write_bytes(ffi.cast("uint8_t*", address), bytes) then
            restored = restored + 1
        end
    end
    print(string.format("[nl patch] выгружен, восстановлено участков: %d", restored))
end)

print("[nl patch] загружен: дамп и патч по сигнатурам, без самодеятельности")
